#include "telemetry_service.hpp"
#include "process_ops.hpp"
#include "win_compat.hpp"
#include "../theme/i18n.hpp"

#include <sddl.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

namespace ht::core {
namespace {

constexpr wchar_t kSvcName[] = L"HyperTaskTelemetry";
constexpr wchar_t kSvcDisplayName[] = L"HyperTask Kernel Telemetry Helper";
constexpr wchar_t kShmName[] = L"Global\\HyperTaskTelemetryV1";
constexpr wchar_t kPingEventName[] = L"Global\\HyperTaskGuiPing";

SERVICE_STATUS_HANDLE g_svc_status_handle = nullptr;
HANDLE g_svc_stop_event = nullptr;
std::atomic<bool> g_client_reset_req{false};

// Win7-11 native SDDL security attributes with Low Mandatory Integrity SACL so non-admin
// (Medium Integrity) GUIs can always read shared memory and signal the wake event cleanly.
struct ScopedSddl {
    SECURITY_ATTRIBUTES sa{};
    PSECURITY_DESCRIPTOR sd = nullptr;
    bool ok = false;

    explicit ScopedSddl(const wchar_t* sddl) {
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr) && sd) {
            sa.nLength = sizeof(sa);
            sa.lpSecurityDescriptor = sd;
            sa.bInheritHandle = FALSE;
            ok = true;
        }
    }

    ~ScopedSddl() {
        if (sd) LocalFree(sd);
    }
};

void report_svc_state(DWORD state, DWORD exit_code = NO_ERROR, DWORD wait_hint = 0) noexcept {
    if (!g_svc_status_handle) return;
    SERVICE_STATUS st{};
    st.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    st.dwCurrentState = state;
    st.dwWin32ExitCode = exit_code;
    st.dwWaitHint = wait_hint;
    if (state == SERVICE_RUNNING) {
        st.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    }
    SetServiceStatus(g_svc_status_handle, &st);
}

void WINAPI svc_ctrl_handler(DWORD ctrl) {
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        report_svc_state(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        if (g_svc_stop_event) SetEvent(g_svc_stop_event);
    }
}

void WINAPI svc_main(DWORD, LPWSTR*) {
    g_svc_status_handle = RegisterServiceCtrlHandlerW(kSvcName, &svc_ctrl_handler);
    if (!g_svc_status_handle) return;
    report_svc_state(SERVICE_START_PENDING, NO_ERROR, 3000);

    g_svc_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // SY: full access; AU: read-only on SHM, SYNCHRONIZE|EVENT_MODIFY_STATE (0x00100002) on wake event;
    // Low Mandatory Integrity (LW) allows Medium-Integrity non-admin GUIs to signal the wake event cleanly.
    ScopedSddl shm_dacl(L"D:(A;;GA;;;SY)(A;;GR;;;AU)S:(ML;;NW;;;LW)");
    ScopedSddl evt_dacl(L"D:(A;;GA;;;SY)(A;;0x00100002;;;AU)S:(ML;;NW;;;LW)");
    if (!g_svc_stop_event || !shm_dacl.ok || !evt_dacl.ok) {
        if (g_svc_stop_event) { CloseHandle(g_svc_stop_event); g_svc_stop_event = nullptr; }
        report_svc_state(SERVICE_STOPPED, GetLastError());
        return;
    }

    HANDLE h_map = CreateFileMappingW(INVALID_HANDLE_VALUE, &shm_dacl.sa, PAGE_READWRITE,
                                      0, static_cast<DWORD>(sizeof(TelemetryShmBlock)), kShmName);
    auto* blk = h_map ? static_cast<TelemetryShmBlock*>(
                            MapViewOfFile(h_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(TelemetryShmBlock)))
                      : nullptr;
    HANDLE h_ping = CreateEventW(&evt_dacl.sa, FALSE, FALSE, kPingEventName);

    if (!h_map || !blk || !h_ping) {
        if (blk) UnmapViewOfFile(blk);
        if (h_map) CloseHandle(h_map);
        if (h_ping) CloseHandle(h_ping);
        CloseHandle(g_svc_stop_event);
        g_svc_stop_event = nullptr;
        report_svc_state(SERVICE_STOPPED, GetLastError());
        return;
    }

    blk->magic = kTelemetryShmMagic;
    blk->version = kTelemetryShmVersion;
    blk->seq.store(0, std::memory_order_relaxed);
    blk->count = 0;
    blk->tick_ms = 0;
    for (auto& e : blk->entries) e = {};

    report_svc_state(SERVICE_RUNNING);
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));

    std::unordered_map<uint32_t, uint64_t> net_map;
    std::unordered_map<uint32_t, uint64_t> disk_map;
    bool etw_running = false;
    uint64_t last_gui_ping_ms = 0;
    uint64_t last_poll_ms = 0;

    HANDLE wait_handles[2] = {g_svc_stop_event, h_ping};
    for (;;) {
        if (!etw_running) {
            // Pure 0.000% idle CPU sleep while no HyperTask GUI is open!
            const DWORD w = WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE);
            if (w == WAIT_OBJECT_0) break;
            if (w == WAIT_OBJECT_0 + 1) {
                last_gui_ping_ms = GetTickCount64();
                last_poll_ms = last_gui_ping_ms;
                if (start_shared_etw_monitor()) {
                    etw_running = true;
                    poll_shared_etw_monitor(net_map, disk_map);
                    write_telemetry_shm_block(*blk, net_map, disk_map, last_gui_ping_ms);
                }
            }
            continue;
        }

        const DWORD w = WaitForMultipleObjects(2, wait_handles, FALSE, 500);
        if (w == WAIT_OBJECT_0) break;
        const uint64_t now_ms = GetTickCount64();
        if (w == WAIT_OBJECT_0 + 1) {
            last_gui_ping_ms = now_ms;
            if (now_ms >= last_poll_ms && (now_ms - last_poll_ms) < 400ULL) {
                continue;
            }
        }

        if (now_ms > last_gui_ping_ms && (now_ms - last_gui_ping_ms) > 4500ULL) {
            // GUI closed or no longer on Processes tab -> stop ETW and return to 0% idle sleep!
            stop_shared_etw_monitor();
            etw_running = false;
            net_map.clear();
            disk_map.clear();
            write_telemetry_shm_block(*blk, net_map, disk_map, 0);
            SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
            continue;
        }

        last_poll_ms = now_ms;
        // Flush kernel ETW buffers immediately so light traffic never drops to 0 between 1s FlushTimer ticks!
        flush_shared_etw_monitor();
        if (WaitForSingleObject(g_svc_stop_event, 15) == WAIT_OBJECT_0) break;
        poll_shared_etw_monitor(net_map, disk_map);
        write_telemetry_shm_block(*blk, net_map, disk_map, GetTickCount64());
    }

    if (etw_running) {
        stop_shared_etw_monitor();
    }
    UnmapViewOfFile(blk);
    CloseHandle(h_map);
    CloseHandle(h_ping);
    CloseHandle(g_svc_stop_event);
    g_svc_stop_event = nullptr;
    report_svc_state(SERVICE_STOPPED);
}

std::wstring get_self_exe_path_svc() {
    wchar_t buf[MAX_PATH * 4]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return (n > 0 && n < std::size(buf)) ? std::wstring(buf, n) : std::wstring();
}

} // namespace

void write_telemetry_shm_block(TelemetryShmBlock& blk,
                               const std::unordered_map<uint32_t, uint64_t>& net_bps,
                               const std::unordered_map<uint32_t, uint64_t>& disk_bps,
                               uint64_t now_ms) noexcept {
    // Merge unique PIDs into compact fixed array (at most kTelemetryShmMaxEntries)
    TelemetryShmEntry staging[kTelemetryShmMaxEntries]{};
    uint32_t n = 0;

    auto upsert = [&](uint32_t pid, uint64_t net, uint64_t disk) noexcept {
        for (uint32_t i = 0; i < n; ++i) {
            if (staging[i].pid == pid) {
                if (net > 0) staging[i].net_bps = net;
                if (disk > 0) staging[i].disk_bps = disk;
                return;
            }
        }
        if (n < kTelemetryShmMaxEntries) {
            staging[n++] = TelemetryShmEntry{pid, 0, net, disk};
        }
    };
    for (const auto& [pid, v] : net_bps) if (v > 0) upsert(pid, v, 0);
    for (const auto& [pid, v] : disk_bps) if (v > 0) upsert(pid, 0, v);

    const uint32_t s0 = blk.seq.load(std::memory_order_relaxed);
    blk.seq.store((s0 + 1u) | 1u, std::memory_order_release); // odd = writing
    blk.magic = kTelemetryShmMagic;
    blk.version = kTelemetryShmVersion;
    blk.count = n;
    blk.tick_ms = now_ms;
    if (n > 0) {
        std::memcpy(blk.entries, staging, n * sizeof(TelemetryShmEntry));
    }
    blk.seq.store(((s0 + 1u) | 1u) + 1u, std::memory_order_release); // even = stable
}

bool read_telemetry_shm_block(const TelemetryShmBlock& blk,
                              std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                              std::unordered_map<uint32_t, uint64_t>& out_disk_bps,
                              uint64_t now_ms,
                              uint64_t max_stale_ms) {
    if (blk.magic != kTelemetryShmMagic || blk.version != kTelemetryShmVersion) return false;
    TelemetryShmEntry local[kTelemetryShmMaxEntries]{};
    uint32_t count = 0;
    uint64_t tick = 0;

    bool consistent = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t s1 = blk.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) continue;
        count = std::min<uint32_t>(blk.count, kTelemetryShmMaxEntries);
        tick = blk.tick_ms;
        if (count > 0) {
            std::memcpy(local, blk.entries, count * sizeof(TelemetryShmEntry));
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t s2 = blk.seq.load(std::memory_order_relaxed);
        if (s1 == s2) {
            consistent = true;
            break;
        }
    }
    if (!consistent || tick == 0) return false;
    if (now_ms > tick && (now_ms - tick) > max_stale_ms) return false;

    out_net_bps.clear();
    out_disk_bps.clear();
    for (uint32_t i = 0; i < count; ++i) {
        if (local[i].net_bps > 0) out_net_bps[local[i].pid] = local[i].net_bps;
        if (local[i].disk_bps > 0) out_disk_bps[local[i].pid] = local[i].disk_bps;
    }
    return true;
}

int run_telemetry_service_main() {
    SERVICE_TABLE_ENTRYW tbl[2]{};
    tbl[0].lpServiceName = const_cast<LPWSTR>(kSvcName);
    tbl[0].lpServiceProc = &svc_main;
    return StartServiceCtrlDispatcherW(tbl) ? 0 : 1;
}

void reset_telemetry_service_client() noexcept {
    g_client_reset_req.store(true, std::memory_order_release);
}

bool poll_telemetry_service_client(std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                                   std::unordered_map<uint32_t, uint64_t>& out_disk_bps) {
    static HANDLE s_map = nullptr;
    static const TelemetryShmBlock* s_view = nullptr;
    static HANDLE s_ping = nullptr;
    static uint64_t s_last_probe_ms = 0;

    if (g_client_reset_req.exchange(false, std::memory_order_acq_rel)) {
        if (s_view) { UnmapViewOfFile(s_view); s_view = nullptr; }
        if (s_map) { CloseHandle(s_map); s_map = nullptr; }
        if (s_ping) { CloseHandle(s_ping); s_ping = nullptr; }
        s_last_probe_ms = 0;
    }

    const uint64_t now_ms = GetTickCount64();
    if (!s_view || !s_ping) {
        // Rate-limit failed OpenFileMapping probes to once every 2s so uninstalled state costs ~0 CPU
        if (s_last_probe_ms != 0 && now_ms >= s_last_probe_ms && (now_ms - s_last_probe_ms) < 2000ULL) {
            return false;
        }
        s_last_probe_ms = now_ms;
        if (!s_map) s_map = OpenFileMappingW(FILE_MAP_READ, FALSE, kShmName);
        if (s_map && !s_view) {
            s_view = static_cast<const TelemetryShmBlock*>(MapViewOfFile(s_map, FILE_MAP_READ, 0, 0, sizeof(TelemetryShmBlock)));
        }
        if (!s_ping) s_ping = OpenEventW(EVENT_MODIFY_STATE, FALSE, kPingEventName);
        if (!s_view || !s_ping) {
            if (s_view) { UnmapViewOfFile(s_view); s_view = nullptr; }
            if (s_map) { CloseHandle(s_map); s_map = nullptr; }
            if (s_ping) { CloseHandle(s_ping); s_ping = nullptr; }
            return false;
        }
    }

    // Wake / keep the service ETW loop alive while Processes tab is open
    SetEvent(s_ping);

    if (read_telemetry_shm_block(*s_view, out_net_bps, out_disk_bps, now_ms)) {
        return true;
    }
    // If service stopped/restarted, release stale handles cleanly on >6s stall
    if (s_view->tick_ms > 0 && now_ms > s_view->tick_ms && (now_ms - s_view->tick_ms) > 6000ULL) {
        UnmapViewOfFile(s_view); s_view = nullptr;
        CloseHandle(s_map); s_map = nullptr;
        CloseHandle(s_ping); s_ping = nullptr;
    }
    return false;
}

bool is_telemetry_service_installed() noexcept {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return false;
    SC_HANDLE svc = OpenServiceW(scm, kSvcName, SERVICE_QUERY_STATUS);
    const bool exists = (svc != nullptr);
    if (svc) CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return exists;
}

bool is_telemetry_service_running() noexcept {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return false;
    SC_HANDLE svc = OpenServiceW(scm, kSvcName, SERVICE_QUERY_STATUS);
    bool running = false;
    if (svc) {
        SERVICE_STATUS ss{};
        if (QueryServiceStatus(svc, &ss)) {
            running = (ss.dwCurrentState == SERVICE_RUNNING || ss.dwCurrentState == SERVICE_START_PENDING);
        }
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return running;
}

ProcessActionResult set_telemetry_service_direct(bool enable) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_CONNECT);
    if (!scm) {
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcAdmin)};
    }

    if (enable) {
        const std::wstring self = get_self_exe_path_svc();
        if (self.empty()) {
            CloseServiceHandle(scm);
            return {false, ERROR_FILE_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSelfPathFail)};
        }
        const std::wstring bin_path = L"\"" + self + L"\" --telemetry-service";
        SC_HANDLE svc = OpenServiceW(scm, kSvcName, SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_QUERY_STATUS);
        if (!svc) {
            svc = CreateServiceW(scm, kSvcName, kSvcDisplayName,
                                 SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                 SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
                                 bin_path.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
        } else {
            ChangeServiceConfigW(svc, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
                                 bin_path.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, kSvcDisplayName);
        }
        if (!svc) {
            const DWORD err = GetLastError();
            CloseServiceHandle(scm);
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcAdmin)};
        }
        SERVICE_STATUS ss{};
        bool started = false;
        if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_RUNNING) {
            started = true;
        } else if (StartServiceW(svc, 0, nullptr) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING) {
            for (int i = 0; i < 20; ++i) {
                if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_RUNNING) {
                    started = true;
                    break;
                }
                Sleep(100);
            }
        }
        const DWORD err = started ? 0 : GetLastError();
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        if (!started) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgIfeoToggleFail)};
        }
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastSvcHelperOn)};
    } else {
        SC_HANDLE svc = OpenServiceW(scm, kSvcName, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE);
        if (!svc) {
            const DWORD err = GetLastError();
            CloseServiceHandle(scm);
            if (err == ERROR_SERVICE_DOES_NOT_EXIST) {
                return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastSvcHelperOff)};
            }
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcAdmin)};
        }
        SERVICE_STATUS ss{};
        ControlService(svc, SERVICE_CONTROL_STOP, &ss);
        for (int i = 0; i < 25; ++i) {
            if (!QueryServiceStatus(svc, &ss) || ss.dwCurrentState == SERVICE_STOPPED) break;
            Sleep(100);
        }
        const BOOL del_ok = DeleteService(svc);
        const DWORD err = del_ok ? 0 : GetLastError();
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        if (!del_ok && err != ERROR_SERVICE_MARKED_FOR_DELETE) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgIfeoToggleFail)};
        }
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastSvcHelperOff)};
    }
}

ProcessActionResult set_permanent_admin_mode_direct(PermanentAdminMode mode) {
    if (mode == PermanentAdminMode::Off) {
        auto r1 = set_telemetry_service_direct(false);
        auto r2 = set_silent_admin_task_direct(false);
        if (!r1.ok) return r1;
        if (!r2.ok) return r2;
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastPermAdminOff)};
    }
    if (mode == PermanentAdminMode::TelemetryService) {
        (void)set_silent_admin_task_direct(false);
        return set_telemetry_service_direct(true);
    }
    // PermanentAdminMode::SilentAdmin
    (void)set_telemetry_service_direct(false);
    return set_silent_admin_task_direct(true);
}

ProcessActionResult set_permanent_admin_mode(PermanentAdminMode mode, HWND owner) {
    if (is_current_process_elevated()) {
        return set_permanent_admin_mode_direct(mode);
    }
    const std::wstring self = get_self_exe_path_svc();
    if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgLocateExeFail)};

    using FnShellExecExW = BOOL(WINAPI*)(SHELLEXECUTEINFOW*);
    HMODULE sh = LoadLibraryW(L"shell32.dll");
    auto p_exec = sh ? reinterpret_cast<FnShellExecExW>(reinterpret_cast<void*>(GetProcAddress(sh, "ShellExecuteExW"))) : nullptr;
    if (!p_exec) {
        if (sh) FreeLibrary(sh);
        return {false, ERROR_MOD_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgUacFailed)};
    }

    const wchar_t* param = (mode == PermanentAdminMode::TelemetryService)
                               ? L"--set-perm-mode=1"
                               : (mode == PermanentAdminMode::SilentAdmin ? L"--set-perm-mode=2" : L"--set-perm-mode=0");
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = owner;
    sei.lpVerb = L"runas";
    sei.lpFile = self.c_str();
    sei.lpParameters = param;
    sei.nShow = SW_HIDE;
    const BOOL ok = p_exec(&sei);
    const DWORD err = ok ? 0 : GetLastError();
    FreeLibrary(sh);
    if (!ok) {
        return {false, err, ht::i18n::tr_active_utf8(err == ERROR_CANCELLED ? ht::i18n::S::MsgUacCancelled : ht::i18n::S::MsgUacFailed)};
    }
    DWORD exit_code = 1;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 15000);
        GetExitCodeProcess(sei.hProcess, &exit_code);
        CloseHandle(sei.hProcess);
    }
    if (exit_code == 0) {
        ht::i18n::save_pref_u32(L"SilentAdmin", mode == PermanentAdminMode::SilentAdmin ? 1u : 0u);
        const auto msg_id = (mode == PermanentAdminMode::TelemetryService)
                                ? ht::i18n::S::ToastSvcHelperOn
                                : (mode == PermanentAdminMode::SilentAdmin ? ht::i18n::S::ToastSilentAdminOn : ht::i18n::S::ToastPermAdminOff);
        return {true, 0, ht::i18n::tr_active_utf8(msg_id)};
    }
    return {false, exit_code, ht::i18n::tr_active_utf8(ht::i18n::S::MsgIfeoToggleFail)};
}

} // namespace ht::core
