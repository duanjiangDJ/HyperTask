#include "telemetry_service.hpp"
#include "app_version.hpp"
#include "process_ops.hpp"
#include "win_compat.hpp"
#include "../theme/i18n.hpp"

#include <aclapi.h>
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
constexpr wchar_t kPermMutexName[] = L"Global\\HyperTaskPermSwitchLock";

SERVICE_STATUS_HANDLE g_svc_status_handle = nullptr;
HANDLE g_svc_stop_event = nullptr;
SRWLOCK g_client_lock = SRWLOCK_INIT;
HANDLE g_client_map = nullptr;
const TelemetryShmBlock* g_client_view = nullptr;
HANDLE g_client_ping = nullptr;
uint64_t g_client_last_probe_ms = 0;
uint64_t g_client_last_good_ms = 0;
std::atomic<uint8_t> g_last_client_etw_state{static_cast<uint8_t>(TelemetryEtwState::Idle)};

bool is_kernel_obj_owned_by_system(HANDLE h) noexcept {
    if (!h) return false;
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    const DWORD rc = GetSecurityInfo(h, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION,
                                     &owner, nullptr, nullptr, nullptr, &sd);
    bool ok = false;
    if (rc == ERROR_SUCCESS && owner) {
        ok = (IsWellKnownSid(owner, WinLocalSystemSid) != FALSE);
    }
    if (sd) LocalFree(sd);
    return ok;
}

std::wstring query_service_exe_path_w() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return {};
    SC_HANDLE svc = OpenServiceW(scm, kSvcName, SERVICE_QUERY_CONFIG);
    std::wstring path;
    if (svc) {
        DWORD need = 0;
        QueryServiceConfigW(svc, nullptr, 0, &need);
        if (need > 0) {
            std::vector<BYTE> buf(need);
            auto* cfg = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf.data());
            if (QueryServiceConfigW(svc, cfg, need, &need) && cfg->lpBinaryPathName && cfg->lpBinaryPathName[0]) {
                const wchar_t* s = cfg->lpBinaryPathName;
                if (*s == L'"') {
                    ++s;
                    const wchar_t* q = wcschr(s, L'"');
                    if (q) path.assign(s, q);
                } else {
                    const wchar_t* sp = wcschr(s, L' ');
                    path = sp ? std::wstring(s, sp) : std::wstring(s);
                }
            }
        }
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return path;
}

constexpr uint32_t current_app_ver_tag() noexcept {
    uint32_t h = 2166136261u;
    for (const char* p = kAppVersion; *p; ++p) {
        h ^= static_cast<uint8_t>(*p);
        h *= 16777619u;
    }
    return h ? h : 1u;
}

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
        report_svc_state(SERVICE_STOP_PENDING, NO_ERROR, 4000);
        if (g_svc_stop_event) SetEvent(g_svc_stop_event);
    }
}

void WINAPI svc_main(DWORD, LPWSTR*) {
    g_svc_status_handle = RegisterServiceCtrlHandlerW(kSvcName, &svc_ctrl_handler);
    if (!g_svc_status_handle) return;
    report_svc_state(SERVICE_START_PENDING, NO_ERROR, 3000);

    if (!ht::win::is_win8_or_later()) {
        report_svc_state(SERVICE_STOPPED, ERROR_NOT_SUPPORTED);
        return;
    }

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

    SetLastError(ERROR_SUCCESS);
    HANDLE h_map = CreateFileMappingW(INVALID_HANDLE_VALUE, &shm_dacl.sa, PAGE_READWRITE,
                                      0, static_cast<DWORD>(sizeof(TelemetryShmBlock)), kShmName);
    const DWORD map_err = GetLastError();
    SetLastError(ERROR_SUCCESS);
    HANDLE h_ping = CreateEventW(&evt_dacl.sa, FALSE, FALSE, kPingEventName);
    const DWORD evt_err = GetLastError();

    // Refuse pre-existing squatted named objects owned by any non-SYSTEM principal;
    // safely reuse if already owned by LocalSystem (e.g., a legitimate GUI still holding an open read handle).
    const bool squatted =
        (map_err == ERROR_ALREADY_EXISTS && !is_kernel_obj_owned_by_system(h_map)) ||
        (evt_err == ERROR_ALREADY_EXISTS && !is_kernel_obj_owned_by_system(h_ping));
    auto* blk = (h_map && !squatted) ? static_cast<TelemetryShmBlock*>(
                                           MapViewOfFile(h_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(TelemetryShmBlock)))
                                     : nullptr;

    if (!h_map || !blk || !h_ping || squatted) {
        if (blk) UnmapViewOfFile(blk);
        if (h_map) CloseHandle(h_map);
        if (h_ping) CloseHandle(h_ping);
        CloseHandle(g_svc_stop_event);
        g_svc_stop_event = nullptr;
        report_svc_state(SERVICE_STOPPED, squatted ? ERROR_ACCESS_DENIED : GetLastError());
        return;
    }

    const uint32_t gen = static_cast<uint32_t>(GetTickCount64() ^ (GetCurrentProcessId() * 2654435761u)) | 1u;
    const uint32_t ver_tag = current_app_ver_tag();

    blk->magic = kTelemetryShmMagic;
    blk->version = kTelemetryShmVersion;
    blk->seq.store(0, std::memory_order_relaxed);
    blk->generation = gen;
    blk->exe_ver_tag = ver_tag;
    blk->count = 0;
    blk->tick_ms = 0;
    blk->etw_state = static_cast<uint8_t>(TelemetryEtwState::Idle);
    blk->truncated = 0;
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
            // Event-driven sleep with zero periodic polling while no HyperTask GUI is active
            const DWORD w = WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE);
            if (w == WAIT_OBJECT_0) break;
            if (w == WAIT_OBJECT_0 + 1) {
                last_gui_ping_ms = GetTickCount64();
                last_poll_ms = last_gui_ping_ms;
                if (start_shared_etw_monitor()) {
                    etw_running = true;
                    poll_shared_etw_monitor(net_map, disk_map);
                    write_telemetry_shm_block(*blk, net_map, disk_map, last_gui_ping_ms,
                                              TelemetryEtwState::Active, gen, ver_tag);
                } else {
                    net_map.clear();
                    disk_map.clear();
                    write_telemetry_shm_block(*blk, net_map, disk_map, last_gui_ping_ms,
                                              TelemetryEtwState::Failed, gen, ver_tag);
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
            // GUI closed or switched away -> stop ETW and return to event-driven sleep
            stop_shared_etw_monitor();
            etw_running = false;
            net_map.clear();
            disk_map.clear();
            write_telemetry_shm_block(*blk, net_map, disk_map, 0, TelemetryEtwState::Idle, gen, ver_tag);
            SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
            continue;
        }

        // Detect external session preemption / unexpected ProcessTrace thread exit and self-heal
        if (!is_shared_etw_monitor_alive()) {
            stop_shared_etw_monitor();
            if (!start_shared_etw_monitor()) {
                etw_running = false;
                net_map.clear();
                disk_map.clear();
                write_telemetry_shm_block(*blk, net_map, disk_map, now_ms, TelemetryEtwState::Failed, gen, ver_tag);
                continue;
            }
        }

        last_poll_ms = now_ms;
        // Flush kernel ETW buffers immediately so light traffic never drops to 0 between 1s FlushTimer ticks
        flush_shared_etw_monitor();
        if (WaitForSingleObject(g_svc_stop_event, 15) == WAIT_OBJECT_0) break;
        poll_shared_etw_monitor(net_map, disk_map);
        write_telemetry_shm_block(*blk, net_map, disk_map, GetTickCount64(), TelemetryEtwState::Active, gen, ver_tag);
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

bool istarts_with_w(const std::wstring& s, const std::wstring& prefix) noexcept {
    if (prefix.empty() || s.size() < prefix.size()) return false;
    return _wcsnicmp(s.c_str(), prefix.c_str(), prefix.size()) == 0;
}

std::wstring get_protected_install_dir_w() {
    wchar_t pf[MAX_PATH * 2]{};
    const DWORD n = GetEnvironmentVariableW(L"ProgramFiles", pf, static_cast<DWORD>(std::size(pf)));
    if (n == 0 || n >= std::size(pf)) return {};
    std::wstring dir(pf, n);
    if (!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
    dir += L"HyperTask";
    return dir;
}

} // namespace

// Ensures permanent elevated targets (LocalSystem service / HighestAvailable task) run from a
// SYSTEM+Administrators-protected directory (%ProgramFiles%\HyperTask) rather than a user-writable folder!
bool stage_protected_permanent_exe(std::wstring& out_path) {
    const std::wstring self = get_self_exe_path_svc();
    if (self.empty()) return false;

    wchar_t pf[MAX_PATH * 2]{};
    const DWORD n = GetEnvironmentVariableW(L"ProgramFiles", pf, static_cast<DWORD>(std::size(pf)));
    if (n > 0 && n < std::size(pf)) {
        std::wstring pf_prefix(pf, n);
        if (!pf_prefix.empty() && pf_prefix.back() != L'\\') pf_prefix.push_back(L'\\');
        if (istarts_with_w(self, pf_prefix)) {
            out_path = self;
            return true;
        }
    }

    const std::wstring dir = get_protected_install_dir_w();
    if (dir.empty()) return false;
    if (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
    }
    const std::wstring dst = dir + L"\\HyperTask.exe";
    if (_wcsicmp(self.c_str(), dst.c_str()) == 0) {
        out_path = dst;
        return true;
    }
    if (!CopyFileW(self.c_str(), dst.c_str(), FALSE)) {
        // If an older copy is still locked momentarily, move it aside to .old and retry
        const std::wstring old_dst = dst + L".old";
        DeleteFileW(old_dst.c_str());
        MoveFileExW(dst.c_str(), old_dst.c_str(), MOVEFILE_REPLACE_EXISTING);
        if (!CopyFileW(self.c_str(), dst.c_str(), FALSE)) {
            return false;
        }
        MoveFileExW(old_dst.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    out_path = dst;
    return true;
}

void cleanup_protected_permanent_exe_if_unused() noexcept {
    if (is_telemetry_service_installed() ||
        query_silent_admin_task_state() == TaskQueryState::Ready ||
        is_native_taskmgr_task_installed()) {
        return;
    }
    const std::wstring dir = get_protected_install_dir_w();
    if (dir.empty()) return;
    const std::wstring dst = dir + L"\\HyperTask.exe";
    const std::wstring self = get_self_exe_path_svc();
    if (!self.empty() && _wcsicmp(self.c_str(), dst.c_str()) == 0) return; // never delete running self
    DeleteFileW((dst + L".old").c_str());
    DeleteFileW(dst.c_str());
    RemoveDirectoryW(dir.c_str());
}

void write_telemetry_shm_block(TelemetryShmBlock& blk,
                               const std::unordered_map<uint32_t, uint64_t>& net_bps,
                               const std::unordered_map<uint32_t, uint64_t>& disk_bps,
                               uint64_t now_ms,
                               TelemetryEtwState etw_state,
                               uint32_t generation,
                               uint32_t exe_ver_tag) noexcept {
    // Merge unique PIDs into compact fixed array (at most kTelemetryShmMaxEntries)
    TelemetryShmEntry staging[kTelemetryShmMaxEntries]{};
    uint32_t n = 0;
    bool trunc = false;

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
        } else {
            trunc = true;
        }
    };
    for (const auto& [pid, v] : net_bps) if (v > 0) upsert(pid, v, 0);
    for (const auto& [pid, v] : disk_bps) if (v > 0) upsert(pid, 0, v);

    const uint32_t s0 = blk.seq.load(std::memory_order_relaxed);
    const uint32_t s_odd = (s0 + 1u) | 1u;
    blk.seq.store(s_odd, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);

    blk.magic = kTelemetryShmMagic;
    blk.version = kTelemetryShmVersion;
    blk.generation = generation;
    blk.exe_ver_tag = exe_ver_tag;
    blk.count = n;
    blk.tick_ms = now_ms;
    blk.etw_state = static_cast<uint8_t>(etw_state);
    blk.truncated = trunc ? 1u : 0u;
    if (n > 0) {
        std::memcpy(blk.entries, staging, n * sizeof(TelemetryShmEntry));
    }

    std::atomic_thread_fence(std::memory_order_release);
    blk.seq.store(s_odd + 1u, std::memory_order_release);
}

bool read_telemetry_shm_block(const TelemetryShmBlock& blk,
                              std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                              std::unordered_map<uint32_t, uint64_t>& out_disk_bps,
                              uint64_t now_ms,
                              uint64_t max_stale_ms,
                              TelemetryReadMeta* out_meta) {
    TelemetryShmEntry local[kTelemetryShmMaxEntries]{};
    uint32_t magic = 0, ver = 0, gen = 0, ver_tag = 0, count = 0;
    uint64_t tick = 0;
    uint8_t etw_st = 0, trunc = 0;

    bool consistent = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t s1 = blk.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) continue;
        magic = blk.magic;
        ver = blk.version;
        gen = blk.generation;
        ver_tag = blk.exe_ver_tag;
        count = std::min<uint32_t>(blk.count, kTelemetryShmMaxEntries);
        tick = blk.tick_ms;
        etw_st = blk.etw_state;
        trunc = blk.truncated;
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
    if (!consistent || magic != kTelemetryShmMagic || ver != kTelemetryShmVersion) return false;
    if (out_meta) {
        out_meta->etw_state = (etw_st <= 2) ? static_cast<TelemetryEtwState>(etw_st) : TelemetryEtwState::Failed;
        out_meta->exe_ver_tag = ver_tag;
        out_meta->generation = gen;
        out_meta->truncated = (trunc != 0);
    }
    if (etw_st != static_cast<uint8_t>(TelemetryEtwState::Active) || tick == 0) return false;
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

void close_telemetry_service_client_now() noexcept {
    AcquireSRWLockExclusive(&g_client_lock);
    if (g_client_view) { UnmapViewOfFile(g_client_view); g_client_view = nullptr; }
    if (g_client_map) { CloseHandle(g_client_map); g_client_map = nullptr; }
    if (g_client_ping) { CloseHandle(g_client_ping); g_client_ping = nullptr; }
    g_client_last_probe_ms = 0;
    g_client_last_good_ms = 0;
    g_last_client_etw_state.store(static_cast<uint8_t>(TelemetryEtwState::Idle), std::memory_order_relaxed);
    ReleaseSRWLockExclusive(&g_client_lock);
}

void reset_telemetry_service_client() noexcept {
    close_telemetry_service_client_now();
}

TelemetryEtwState query_telemetry_service_etw_state() noexcept {
    return static_cast<TelemetryEtwState>(g_last_client_etw_state.load(std::memory_order_relaxed));
}

bool poll_telemetry_service_client(std::unordered_map<uint32_t, uint64_t>& out_net_bps,
                                   std::unordered_map<uint32_t, uint64_t>& out_disk_bps,
                                   TelemetryReadMeta* out_meta) {
    AcquireSRWLockExclusive(&g_client_lock);
    struct UnlockGuard {
        SRWLOCK* lk;
        ~UnlockGuard() { ReleaseSRWLockExclusive(lk); }
    } guard{&g_client_lock};

    const uint64_t now_ms = GetTickCount64();
    if (!g_client_view || !g_client_ping) {
        if (g_client_last_probe_ms != 0 && now_ms >= g_client_last_probe_ms && (now_ms - g_client_last_probe_ms) < 2000ULL) {
            return false;
        }
        g_client_last_probe_ms = now_ms;
        if (!g_client_map) g_client_map = OpenFileMappingW(FILE_MAP_READ, FALSE, kShmName);
        if (g_client_map && !g_client_view) {
            g_client_view = static_cast<const TelemetryShmBlock*>(MapViewOfFile(g_client_map, FILE_MAP_READ, 0, 0, sizeof(TelemetryShmBlock)));
        }
        if (!g_client_ping) g_client_ping = OpenEventW(EVENT_MODIFY_STATE, FALSE, kPingEventName);
        if (!g_client_view || !g_client_ping) {
            if (g_client_view) { UnmapViewOfFile(g_client_view); g_client_view = nullptr; }
            if (g_client_map) { CloseHandle(g_client_map); g_client_map = nullptr; }
            if (g_client_ping) { CloseHandle(g_client_ping); g_client_ping = nullptr; }
            g_last_client_etw_state.store(static_cast<uint8_t>(TelemetryEtwState::Idle), std::memory_order_relaxed);
            return false;
        }
        g_client_last_good_ms = now_ms;
    }

    SetEvent(g_client_ping);

    TelemetryReadMeta meta{};
    if (read_telemetry_shm_block(*g_client_view, out_net_bps, out_disk_bps, now_ms, 4500ULL, &meta)) {
        g_client_last_good_ms = now_ms;
        g_last_client_etw_state.store(static_cast<uint8_t>(meta.etw_state), std::memory_order_relaxed);
        if (out_meta) *out_meta = meta;
        return true;
    }
    if (meta.etw_state == TelemetryEtwState::Failed) {
        g_last_client_etw_state.store(static_cast<uint8_t>(TelemetryEtwState::Failed), std::memory_order_relaxed);
    }
    // Release stale handles if the service stopped/restarted (tracked locally, never unsynchronized SHM read)
    if (g_client_last_good_ms > 0 && now_ms > g_client_last_good_ms && (now_ms - g_client_last_good_ms) > 6000ULL) {
        UnmapViewOfFile(g_client_view); g_client_view = nullptr;
        CloseHandle(g_client_map); g_client_map = nullptr;
        CloseHandle(g_client_ping); g_client_ping = nullptr;
        g_client_last_good_ms = 0;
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
            running = (ss.dwCurrentState == SERVICE_RUNNING);
        }
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return running;
}

ProcessActionResult set_telemetry_service_direct(bool enable, const wchar_t* target_exe) {
    if (enable && !ht::win::is_win8_or_later()) {
        return {false, ERROR_NOT_SUPPORTED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcWin8Required)};
    }
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_CONNECT);
    if (!scm) {
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcAdmin)};
    }

    if (enable) {
        const std::wstring exe = (target_exe && *target_exe) ? std::wstring(target_exe) : get_self_exe_path_svc();
        if (exe.empty()) {
            CloseServiceHandle(scm);
            return {false, ERROR_FILE_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSelfPathFail)};
        }
        const std::wstring bin_path = L"\"" + exe + L"\" --telemetry-service";
        SC_HANDLE svc = OpenServiceW(scm, kSvcName, SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE);
        bool created_new = false;
        if (!svc) {
            svc = CreateServiceW(scm, kSvcName, kSvcDisplayName,
                                 SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                 SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
                                 bin_path.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
            created_new = (svc != nullptr);
        } else {
            // Stop existing service before updating its binary path so the new version actually loads
            SERVICE_STATUS ss_stop{};
            if (QueryServiceStatus(svc, &ss_stop) && ss_stop.dwCurrentState != SERVICE_STOPPED) {
                ControlService(svc, SERVICE_CONTROL_STOP, &ss_stop);
                for (int i = 0; i < 30; ++i) {
                    if (!QueryServiceStatus(svc, &ss_stop) || ss_stop.dwCurrentState == SERVICE_STOPPED) break;
                    Sleep(100);
                }
            }
            if (!ChangeServiceConfigW(svc, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
                                      bin_path.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, kSvcDisplayName)) {
                const DWORD err = GetLastError();
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
            }
        }
        if (!svc) {
            const DWORD err = GetLastError();
            CloseServiceHandle(scm);
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
        }
        SERVICE_STATUS ss{};
        bool started = false;
        if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_RUNNING) {
            started = true;
        } else if (StartServiceW(svc, 0, nullptr) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING) {
            for (int i = 0; i < 25; ++i) {
                if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_RUNNING) {
                    started = true;
                    break;
                }
                if (ss.dwCurrentState == SERVICE_STOPPED && i >= 3) break;
                Sleep(100);
            }
        }
        const DWORD err = started ? 0 : GetLastError();
        if (!started && created_new) {
            DeleteService(svc); // never leave a half-created non-starting service behind
        }
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        if (!started) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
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
        bool stopped = (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_STOPPED);
        if (!stopped) {
            ControlService(svc, SERVICE_CONTROL_STOP, &ss);
            for (int i = 0; i < 35; ++i) {
                if (!QueryServiceStatus(svc, &ss) || ss.dwCurrentState == SERVICE_STOPPED) {
                    stopped = true;
                    break;
                }
                Sleep(100);
            }
        }
        const BOOL del_ok = DeleteService(svc);
        const DWORD err = del_ok ? 0 : GetLastError();
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        if (!del_ok) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
        }
        if (!stopped) {
            return {false, ERROR_SERVICE_MARKED_FOR_DELETE, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
        }
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastSvcHelperOff)};
    }
}

ProcessActionResult set_permanent_admin_mode_direct(PermanentAdminMode mode) {
    // Strictly require machine-wide mutex before mutating system services or scheduled tasks
    HANDLE h_mtx = CreateMutexW(nullptr, FALSE, kPermMutexName);
    if (!h_mtx) {
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
    }
    const DWORD mw = WaitForSingleObject(h_mtx, 10000);
    if (mw != WAIT_OBJECT_0 && mw != WAIT_ABANDONED) {
        CloseHandle(h_mtx);
        return {false, ERROR_TIMEOUT, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
    }
    struct MutexGuard {
        HANDLE h;
        ~MutexGuard() {
            if (h) { ReleaseMutex(h); CloseHandle(h); }
        }
    } mtx_guard{h_mtx};

    const bool was_svc = is_telemetry_service_installed();
    const std::wstring orig_svc_path = was_svc ? query_service_exe_path_w() : std::wstring();
    const bool was_task = (query_silent_admin_task_state() == TaskQueryState::Ready);

    if (mode == PermanentAdminMode::Off) {
        auto r1 = set_telemetry_service_direct(false);
        if (!r1.ok) return r1;
        auto r2 = set_silent_admin_task_direct(false);
        if (!r2.ok) {
            if (was_svc && !orig_svc_path.empty()) (void)set_telemetry_service_direct(true, orig_svc_path.c_str());
            return r2;
        }
        cleanup_protected_permanent_exe_if_unused();
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastPermAdminOff)};
    }

    if (mode == PermanentAdminMode::TelemetryService && !ht::win::is_win8_or_later()) {
        return {false, ERROR_NOT_SUPPORTED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSvcWin8Required)};
    }

    // Stop any running service BEFORE replacing %ProgramFiles%\HyperTask\HyperTask.exe
    if (was_svc) {
        auto r_stop = set_telemetry_service_direct(false);
        if (!r_stop.ok) return r_stop;
    }

    std::wstring protected_exe;
    if (!stage_protected_permanent_exe(protected_exe)) {
        // Rollback ONLY using the original verified protected path (never fall back to portable self!)
        if (was_svc && !orig_svc_path.empty()) (void)set_telemetry_service_direct(true, orig_svc_path.c_str());
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
    }

    if (mode == PermanentAdminMode::TelemetryService) {
        auto r_del_task = set_silent_admin_task_direct(false);
        if (!r_del_task.ok) {
            if (was_svc && !orig_svc_path.empty()) (void)set_telemetry_service_direct(true, orig_svc_path.c_str());
            return r_del_task;
        }
        auto r_svc = set_telemetry_service_direct(true, protected_exe.c_str());
        if (!r_svc.ok) {
            if (was_task) (void)set_silent_admin_task_direct(true, protected_exe.c_str());
            return r_svc;
        }
        return r_svc;
    }

    // PermanentAdminMode::SilentAdmin
    auto r_task = set_silent_admin_task_direct(true, protected_exe.c_str());
    if (!r_task.ok) {
        if (was_svc && !orig_svc_path.empty()) (void)set_telemetry_service_direct(true, orig_svc_path.c_str());
        return r_task;
    }
    return r_task;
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
        WaitForSingleObject(sei.hProcess, 20000);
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
    return {false, exit_code, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
}

} // namespace ht::core
