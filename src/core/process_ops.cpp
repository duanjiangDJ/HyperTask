#include "process_ops.hpp"
#include "telemetry_service.hpp"
#include "win_compat.hpp"
#include "../theme/i18n.hpp"

#include <windows.h>
#include <sddl.h>
#include <shellapi.h>
#include <winver.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace ht::core {
namespace {

using NTSTATUS = LONG;
using FnNtSuspendProcess = NTSTATUS(NTAPI*)(HANDLE);
using FnNtResumeProcess = NTSTATUS(NTAPI*)(HANDLE);

std::string wide_to_utf8(const wchar_t* src, int len = -1) {
    if (!src || len == 0) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, src, len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, src, len, out.data(), needed, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::wstring utf8_to_wide(const char* src) {
    if (!src || !src[0]) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, src, -1, nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, src, -1, out.data(), needed);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

std::string format_win32_error(ht::i18n::S prefix_id, DWORD err) {
    const char* prefix = ht::i18n::tr_active_utf8(prefix_id);
    char buf[256];
    if (err == ERROR_ACCESS_DENIED) {
        const char* fmt = ht::i18n::tr_active_utf8(ht::i18n::S::ErrAccessDeniedFmt);
        ht::win::fmt_a(buf, sizeof(buf), fmt, prefix);
    } else if (err == ERROR_INVALID_PARAMETER) {
        const char* fmt = ht::i18n::tr_active_utf8(ht::i18n::S::ErrProcessExitedFmt);
        ht::win::fmt_a(buf, sizeof(buf), fmt, prefix);
    } else {
        const char* fmt = ht::i18n::tr_active_utf8(ht::i18n::S::ErrCodeFmt);
        ht::win::fmt_a(buf, sizeof(buf), fmt, prefix, static_cast<unsigned long>(err));
    }
    return buf;
}

ProcessPriority win32_priority_to_enum(DWORD cls) noexcept {
    switch (cls) {
        case IDLE_PRIORITY_CLASS: return ProcessPriority::Idle;
        case BELOW_NORMAL_PRIORITY_CLASS: return ProcessPriority::BelowNormal;
        case NORMAL_PRIORITY_CLASS: return ProcessPriority::Normal;
        case ABOVE_NORMAL_PRIORITY_CLASS: return ProcessPriority::AboveNormal;
        case HIGH_PRIORITY_CLASS: return ProcessPriority::High;
        case REALTIME_PRIORITY_CLASS: return ProcessPriority::Realtime;
        default: return ProcessPriority::Unknown;
    }
}

DWORD enum_to_win32_priority(ProcessPriority p) noexcept {
    switch (p) {
        case ProcessPriority::Idle: return IDLE_PRIORITY_CLASS;
        case ProcessPriority::BelowNormal: return BELOW_NORMAL_PRIORITY_CLASS;
        case ProcessPriority::Normal: return NORMAL_PRIORITY_CLASS;
        case ProcessPriority::AboveNormal: return ABOVE_NORMAL_PRIORITY_CLASS;
        case ProcessPriority::High: return HIGH_PRIORITY_CLASS;
        case ProcessPriority::Realtime: return REALTIME_PRIORITY_CLASS;
        default: return NORMAL_PRIORITY_CLASS;
    }
}

void query_version_strings(const wchar_t* path, std::string& desc, std::string& company) {
    using FnGetVerSizeEx = DWORD(WINAPI*)(DWORD, LPCWSTR, LPDWORD);
    using FnGetVerInfoEx = BOOL(WINAPI*)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
    using FnGetVerSize = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
    using FnGetVerInfo = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
    using FnVerQuery = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
    static FnGetVerSizeEx p_size_ex = nullptr;
    static FnGetVerInfoEx p_info_ex = nullptr;
    static FnGetVerSize p_size = nullptr;
    static FnGetVerInfo p_info = nullptr;
    static FnVerQuery p_query = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE m = LoadLibraryW(L"version.dll")) {
            p_size_ex = reinterpret_cast<FnGetVerSizeEx>(reinterpret_cast<void*>(GetProcAddress(m, "GetFileVersionInfoSizeExW")));
            p_info_ex = reinterpret_cast<FnGetVerInfoEx>(reinterpret_cast<void*>(GetProcAddress(m, "GetFileVersionInfoExW")));
            p_size = reinterpret_cast<FnGetVerSize>(reinterpret_cast<void*>(GetProcAddress(m, "GetFileVersionInfoSizeW")));
            p_info = reinterpret_cast<FnGetVerInfo>(reinterpret_cast<void*>(GetProcAddress(m, "GetFileVersionInfoW")));
            p_query = reinterpret_cast<FnVerQuery>(reinterpret_cast<void*>(GetProcAddress(m, "VerQueryValueW")));
        }
    }
    if (!p_query) return;

    // Prefer FILE_VER_GET_LOCALISED (0x01) so Windows resolves System32\<locale>\*.exe.mui (e.g. dwm.exe -> 桌面窗口管理器)!
    constexpr DWORD kFileVerGetLocalised = 0x01;
    DWORD handle = 0;
    DWORD sz = 0;
    bool use_ex = (p_size_ex && p_info_ex);
    if (use_ex) {
        sz = p_size_ex(kFileVerGetLocalised, path, &handle);
        if (sz == 0) use_ex = false;
    }
    if (!use_ex) {
        if (!p_size || !p_info) return;
        sz = p_size(path, &handle);
    }
    if (sz == 0 || sz > 512 * 1024) return;

    std::vector<BYTE> buf(sz);
    const BOOL ok = use_ex ? p_info_ex(kFileVerGetLocalised, path, handle, sz, buf.data())
                           : p_info(path, handle, sz, buf.data());
    if (!ok) return;

    struct LangCp { WORD lang; WORD cp; };
    LangCp* trans = nullptr;
    UINT trans_len = 0;
    WORD lang = 0x0409, cp = 0x04B0;
    if (p_query(buf.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&trans), &trans_len) &&
        trans && trans_len >= sizeof(LangCp)) {
        const UINT count = trans_len / sizeof(LangCp);
        const LANGID ui_lang = GetUserDefaultUILanguage();
        lang = trans[0].lang;
        cp = trans[0].cp;
        for (UINT i = 0; i < count; ++i) {
            if (trans[i].lang == ui_lang) {
                lang = trans[i].lang;
                cp = trans[i].cp;
                break;
            }
            if (PRIMARYLANGID(trans[i].lang) == PRIMARYLANGID(ui_lang)) {
                lang = trans[i].lang;
                cp = trans[i].cp;
            }
        }
    }

    auto read_key = [&](const wchar_t* key, std::string& out) {
        wchar_t q[128];
        ht::win::fmt_w(q, 128, L"\\StringFileInfo\\%04x%04x\\%ls", lang, cp, key);
        wchar_t* val = nullptr;
        UINT vlen = 0;
        if (p_query(buf.data(), q, reinterpret_cast<LPVOID*>(&val), &vlen) && val && vlen > 0) {
            out = wide_to_utf8(val, static_cast<int>(vlen));
            while (!out.empty() && (out.back() == ' ' || out.back() == '\0' || out.back() == '\r' || out.back() == '\n')) {
                out.pop_back();
            }
            size_t a = 0;
            while (a < out.size() && out[a] == ' ') ++a;
            if (a > 0) out.erase(0, a);
        }
    };

    read_key(L"FileDescription", desc);
    read_key(L"CompanyName", company);
}

// Native modal Win32 dialog for "Set CPU Affinity" (zero .rc dependencies!)
struct AffinityDlgState {
    uint32_t pid = 0;
    uint32_t num_cpus = 1;
    uint64_t proc_mask = 0;
    uint64_t sys_mask = 0;
    bool accepted = false;
    std::wstring title;
    HWND hwnd = nullptr;
    HWND chk_all = nullptr;
    std::vector<HWND> chk_cpus;
};

LRESULT CALLBACK affinity_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<AffinityDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            st = static_cast<AffinityDlgState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->hwnd = hwnd;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CREATE: {
            HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
            auto set_font = [&](HWND c) { SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE); };

            HWND lbl = CreateWindowExW(0, L"STATIC",
                                       ht::i18n::tr_active(ht::i18n::S::DlgAffinityPrompt),
                                       WS_CHILD | WS_VISIBLE, 16, 12, 340, 20, hwnd, nullptr, nullptr, nullptr);
            set_font(lbl);

            st->chk_all = CreateWindowExW(0, L"BUTTON", ht::i18n::tr_active(ht::i18n::S::DlgAffinityAll),
                                          WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                          16, 38, 160, 22, hwnd, reinterpret_cast<HMENU>(1000), nullptr, nullptr);
            set_font(st->chk_all);
            SendMessageW(st->chk_all, BM_SETCHECK, (st->proc_mask == st->sys_mask) ? BST_CHECKED : BST_UNCHECKED, 0);

            const uint32_t shown = std::min<uint32_t>(st->num_cpus, 64);
            const uint32_t cols = (shown <= 8) ? 2 : 4;
            st->chk_cpus.resize(shown, nullptr);
            for (uint32_t i = 0; i < shown; ++i) {
                const uint32_t r = i / cols;
                const uint32_t c = i % cols;
                wchar_t cap[24];
                ht::win::fmt_w(cap, 24, L"CPU %u", i);
                HWND cb = CreateWindowExW(0, L"BUTTON", cap,
                                          WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                          16 + static_cast<int>(c) * 86,
                                          68 + static_cast<int>(r) * 26,
                                          80, 22, hwnd, reinterpret_cast<HMENU>(static_cast<uintptr_t>(2000 + i)), nullptr, nullptr);
                set_font(cb);
                const bool allowed = ((st->sys_mask >> i) & 1ULL) != 0;
                EnableWindow(cb, allowed ? TRUE : FALSE);
                SendMessageW(cb, BM_SETCHECK, ((st->proc_mask >> i) & 1ULL) ? BST_CHECKED : BST_UNCHECKED, 0);
                st->chk_cpus[i] = cb;
            }

            const uint32_t rows = (shown + cols - 1) / cols;
            const int btn_y = 78 + static_cast<int>(rows) * 26;
            HWND ok = CreateWindowExW(0, L"BUTTON", ht::i18n::tr_active(ht::i18n::S::DlgOk),
                                      WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                      190, btn_y, 80, 28, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
            HWND cancel = CreateWindowExW(0, L"BUTTON", ht::i18n::tr_active(ht::i18n::S::DlgCancel),
                                          WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                          278, btn_y, 80, 28, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
            set_font(ok);
            set_font(cancel);
            return 0;
        }
        case WM_COMMAND: {
            if (!st) break;
            const WORD id = LOWORD(wp);
            if (id == 1000) {
                const bool all_on = (SendMessageW(st->chk_all, BM_GETCHECK, 0, 0) == BST_CHECKED);
                for (size_t i = 0; i < st->chk_cpus.size(); ++i) {
                    if (IsWindowEnabled(st->chk_cpus[i])) {
                        SendMessageW(st->chk_cpus[i], BM_SETCHECK, all_on ? BST_CHECKED : BST_UNCHECKED, 0);
                    }
                }
                return 0;
            }
            if (id >= 2000 && id < 2064) {
                bool all_checked = true;
                for (size_t i = 0; i < st->chk_cpus.size(); ++i) {
                    if (IsWindowEnabled(st->chk_cpus[i]) && SendMessageW(st->chk_cpus[i], BM_GETCHECK, 0, 0) != BST_CHECKED) {
                        all_checked = false;
                        break;
                    }
                }
                SendMessageW(st->chk_all, BM_SETCHECK, all_checked ? BST_CHECKED : BST_UNCHECKED, 0);
                return 0;
            }
            if (id == IDOK) {
                uint64_t mask = 0;
                for (size_t i = 0; i < st->chk_cpus.size(); ++i) {
                    if (SendMessageW(st->chk_cpus[i], BM_GETCHECK, 0, 0) == BST_CHECKED) {
                        mask |= (1ULL << i);
                    }
                }
                if (mask == 0) {
                    MessageBoxW(hwnd, ht::i18n::tr_active(ht::i18n::S::DlgAffinityNeedOne),
                                ht::i18n::tr_active(ht::i18n::S::MenuSetAffinity), MB_ICONWARNING);
                    return 0;
                }
                st->proc_mask = mask;
                st->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

const char* priority_to_string(ProcessPriority p) noexcept {
    const ht::i18n::Lang lang = ht::i18n::active_lang();
    switch (p) {
        case ProcessPriority::Idle: return ht::i18n::priority_utf8(lang, 0);
        case ProcessPriority::BelowNormal: return ht::i18n::priority_utf8(lang, 1);
        case ProcessPriority::Normal: return ht::i18n::priority_utf8(lang, 2);
        case ProcessPriority::AboveNormal: return ht::i18n::priority_utf8(lang, 3);
        case ProcessPriority::High: return ht::i18n::priority_utf8(lang, 4);
        case ProcessPriority::Realtime: return ht::i18n::priority_utf8(lang, 5);
        default: return "—";
    }
}

const char* status_to_string(ProcessStatus s) noexcept {
    const ht::i18n::Lang lang = ht::i18n::active_lang();
    switch (s) {
        case ProcessStatus::Running: return ht::i18n::proc_status_utf8(lang, 0);
        case ProcessStatus::Suspended: return ht::i18n::proc_status_utf8(lang, 1);
        case ProcessStatus::HighUsage: return ht::i18n::proc_status_utf8(lang, 2);
        case ProcessStatus::System: return ht::i18n::proc_status_utf8(lang, 3);
        case ProcessStatus::Efficiency: return ht::i18n::proc_status_utf8(lang, 4);
        default: return ht::i18n::proc_status_utf8(lang, 0);
    }
}

ProcessActionResult terminate_process(uint32_t pid) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgProtectKernelTerm)};
    }
    if (pid == GetCurrentProcessId()) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgProtectSelfTerm)};
    }
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgOpenProcFail, err)};
    }
    const BOOL ok = TerminateProcess(h, 1);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return {false, err, format_win32_error(ht::i18n::S::MsgTermProcFail, err)};
    char msg[128];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgTermProcOkFmt), pid);
    return {true, 0, msg};
}

ProcessActionResult terminate_process_tree(uint32_t pid, const SystemSnapshot& snap) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgProtectKernelTerm)};
    }
    std::vector<std::pair<uint32_t, uint64_t>> order;
    std::unordered_set<uint32_t> seen;
    uint64_t root_ctime = 0;
    for (const auto& p : snap.processes) {
        if (p.pid == pid) { root_ctime = p.create_time_100ns; break; }
    }
    order.push_back({pid, root_ctime});
    seen.insert(pid);
    for (size_t i = 0; i < order.size(); ++i) {
        const uint32_t cur = order[i].first;
        const uint64_t cur_ctime = order[i].second;
        for (const auto& p : snap.processes) {
            // Skip recycled-PID false children whose creation time precedes the parent's creation time
            if (p.parent_pid == cur && p.pid != 0 && p.pid != 4 &&
                (cur_ctime == 0 || p.create_time_100ns == 0 || p.create_time_100ns >= cur_ctime) &&
                seen.insert(p.pid).second) {
                order.push_back({p.pid, p.create_time_100ns});
            }
        }
    }
    uint32_t killed = 0, failed = 0;
    DWORD last_err = 0;
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        auto r = terminate_process(it->first);
        if (r.ok) ++killed;
        else { ++failed; last_err = r.win32_error; }
    }
    if (killed == 0) return {false, last_err, format_win32_error(ht::i18n::S::MsgTermTreeFail, last_err)};
    char msg[256];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgTermTreeOkFmt), killed);
    std::string out(msg);
    if (failed > 0) {
        char pbuf[128];
        ht::win::fmt_a(pbuf, sizeof(pbuf), ht::i18n::tr_active_utf8(ht::i18n::S::MsgTermTreeProtectedFmt), failed);
        out += pbuf;
    }
    return {true, 0, out};
}

bool is_explorer_process_name(const char* name) noexcept {
    return name && _stricmp(name, "explorer.exe") == 0;
}

ProcessActionResult restart_explorer_process(uint32_t pid) {
    if (pid > 4 && pid != GetCurrentProcessId()) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (!h) {
            const DWORD err = GetLastError();
            return {false, err, format_win32_error(ht::i18n::S::MsgExplorerStopFail, err)};
        }
        const BOOL ok = TerminateProcess(h, 0);
        if (ok) {
            WaitForSingleObject(h, 2000);
        }
        CloseHandle(h);
        if (!ok) {
            const DWORD err = GetLastError();
            return {false, err, format_win32_error(ht::i18n::S::MsgExplorerTermFail, err)};
        }
    }

    wchar_t win_dir[MAX_PATH]{};
    GetWindowsDirectoryW(win_dir, MAX_PATH);
    std::wstring exe = std::wstring(win_dir) + L"\\explorer.exe";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), nullptr, nullptr, nullptr, FALSE,
                        DETACHED_PROCESS, nullptr, win_dir, &si, &pi)) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgExplorerRestartFail, err)};
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::MsgExplorerRestartOk)};
}

ProcessActionResult suspend_process(uint32_t pid) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSuspendProtect)};
    }
    static auto fn = reinterpret_cast<FnNtSuspendProcess>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSuspendProcess")));
    if (!fn) return {false, ERROR_PROC_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgNtSuspendMissing)};

    HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgSuspendOpenFail, err)};
    }
    const NTSTATUS st = fn(h);
    CloseHandle(h);
    if (st < 0) return {false, static_cast<uint32_t>(st), ht::i18n::tr_active_utf8(ht::i18n::S::MsgSuspendFail)};
    char msg[128];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgSuspendOkFmt), pid);
    return {true, 0, msg};
}

ProcessActionResult resume_process(uint32_t pid) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgResumeProtect)};
    }
    static auto fn = reinterpret_cast<FnNtResumeProcess>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtResumeProcess")));
    if (!fn) return {false, ERROR_PROC_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgNtResumeMissing)};

    HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgResumeOpenFail, err)};
    }
    const NTSTATUS st = fn(h);
    CloseHandle(h);
    if (st < 0) return {false, static_cast<uint32_t>(st), ht::i18n::tr_active_utf8(ht::i18n::S::MsgResumeFail)};
    char msg[128];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgResumeOkFmt), pid);
    return {true, 0, msg};
}

ProcessActionResult set_process_priority(uint32_t pid, ProcessPriority priority) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPrioProtect)};
    }
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgPrioOpenFail, err)};
    }
    const BOOL ok = SetPriorityClass(h, enum_to_win32_priority(priority));
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return {false, err, format_win32_error(ht::i18n::S::MsgPrioSetFail, err)};
    char msg[192];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgPrioOkFmt), pid, priority_to_string(priority));
    return {true, 0, msg};
}

ProcessActionResult set_efficiency_mode(uint32_t pid, bool enable) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) {
        return {false, ERROR_ACCESS_DENIED, ht::i18n::tr_active_utf8(ht::i18n::S::MsgEcoProtect)};
    }
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgEcoOpenFail, err)};
    }

    // Windows 11 EcoQoS: ProcessPowerThrottling (PROCESS_POWER_THROTTLING_EXECUTION_SPEED = 0x1).
    // Dynamically resolved via GetProcAddress so HyperTask has ZERO Win8+ static imports and runs on Windows 7 SP1!
    PROCESS_POWER_THROTTLING_STATE pts{};
    pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pts.StateMask = enable ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;

    using FnSetProcessInformation = BOOL(WINAPI*)(HANDLE, PROCESS_INFORMATION_CLASS, LPVOID, DWORD);
    static FnSetProcessInformation p_set_proc_info = []() -> FnSetProcessInformation {
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        return k32 ? reinterpret_cast<FnSetProcessInformation>(
                         reinterpret_cast<void*>(GetProcAddress(k32, "SetProcessInformation")))
                   : nullptr;
    }();
    const BOOL ok_eco = p_set_proc_info ? p_set_proc_info(h, ProcessPowerThrottling, &pts, sizeof(pts)) : FALSE;
    const BOOL ok_prio = SetPriorityClass(h, enable ? IDLE_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
    const DWORD err = (!ok_eco && !ok_prio) ? GetLastError() : 0;
    CloseHandle(h);

    if (!ok_eco && !ok_prio) {
        return {false, err, format_win32_error(ht::i18n::S::MsgEcoFail, err)};
    }
    char msg[192];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(enable ? ht::i18n::S::MsgEcoOnOkFmt : ht::i18n::S::MsgEcoOffOkFmt), pid);
    return {true, 0, msg};
}

bool get_process_affinity(uint32_t pid, uint64_t& proc_mask, uint64_t& sys_mask) {
    proc_mask = 0;
    sys_mask = 0;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD_PTR pm = 0, sm = 0;
    const BOOL ok = GetProcessAffinityMask(h, &pm, &sm);
    CloseHandle(h);
    if (!ok) return false;
    proc_mask = static_cast<uint64_t>(pm);
    sys_mask = static_cast<uint64_t>(sm);
    return true;
}

ProcessActionResult set_process_affinity(uint32_t pid, uint64_t mask) {
    if (pid == 0 || pid == 4 || mask == 0) {
        return {false, ERROR_INVALID_PARAMETER, ht::i18n::tr_active_utf8(ht::i18n::S::MsgAffinityInvalid)};
    }
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgAffinityOpenFail, err)};
    }
    const BOOL ok = SetProcessAffinityMask(h, static_cast<DWORD_PTR>(mask));
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return {false, err, format_win32_error(ht::i18n::S::MsgAffinitySetFail, err)};
    char msg[128];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgAffinityOkFmt), pid);
    return {true, 0, msg};
}

ProcessActionResult show_affinity_dialog(HWND owner, uint32_t pid, const char* proc_name) {
    uint64_t pm = 0, sm = 0;
    if (!get_process_affinity(pid, pm, sm)) {
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgAffinityReadFail)};
    }

    static bool cls_reg = false;
    if (!cls_reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &affinity_wnd_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"HyperTaskAffinityDlg";
        RegisterClassExW(&wc);
        cls_reg = true;
    }

    SYSTEM_INFO si{};
    GetSystemInfo(&si);

    AffinityDlgState st{};
    st.pid = pid;
    st.num_cpus = std::max<uint32_t>(1, si.dwNumberOfProcessors);
    st.proc_mask = pm;
    st.sys_mask = sm;

    const uint32_t shown = std::min<uint32_t>(st.num_cpus, 64);
    const uint32_t cols = (shown <= 8) ? 2 : 4;
    const uint32_t rows = (shown + cols - 1) / cols;
    const int dlg_w = 385;
    const int dlg_h = 152 + static_cast<int>(rows) * 26;

    RECT orc{};
    GetWindowRect(owner, &orc);
    const int x = orc.left + ((orc.right - orc.left) - dlg_w) / 2;
    const int y = orc.top + ((orc.bottom - orc.top) - dlg_h) / 2;

    wchar_t title[256];
    const std::wstring wname = utf8_to_wide(proc_name ? proc_name : "");
    ht::win::fmt_w(title, 256, ht::i18n::tr_active(ht::i18n::S::DlgAffinityTitleFmt), wname.c_str());
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        L"HyperTaskAffinityDlg",
        title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlg_w, dlg_h,
        owner, nullptr, GetModuleHandleW(nullptr), &st);
    if (!dlg) return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgAffinityDlgFail)};

    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg{};
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    if (!st.accepted) return {false, 0, ht::i18n::tr_active_utf8(ht::i18n::S::MsgAffinityCancelled)};
    return set_process_affinity(pid, st.proc_mask);
}

namespace {
HINSTANCE lazy_shell_execute(HWND hwnd, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, INT show) {
    using FnShellExecW = HINSTANCE(WINAPI*)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT);
    static FnShellExecW fn = nullptr;
    if (!fn) {
        HMODULE sh = LoadLibraryW(L"shell32.dll");
        if (sh) fn = reinterpret_cast<FnShellExecW>(reinterpret_cast<void*>(GetProcAddress(sh, "ShellExecuteW")));
    }
    return fn ? fn(hwnd, op, file, params, dir, show) : nullptr;
}

BOOL lazy_shell_execute_ex(SHELLEXECUTEINFOW* sei) {
    using FnShellExecExW = BOOL(WINAPI*)(SHELLEXECUTEINFOW*);
    static FnShellExecExW fn = nullptr;
    if (!fn) {
        HMODULE sh = LoadLibraryW(L"shell32.dll");
        if (sh) fn = reinterpret_cast<FnShellExecExW>(reinterpret_cast<void*>(GetProcAddress(sh, "ShellExecuteExW")));
    }
    return fn ? fn(sei) : FALSE;
}
} // namespace

ProcessActionResult open_file_location(uint32_t pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgPathQueryFail, err)};
    }
    wchar_t path_buf[MAX_PATH * 4]{};
    DWORD len = static_cast<DWORD>(std::size(path_buf));
    const BOOL ok = QueryFullProcessImageNameW(h, 0, path_buf, &len);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok || len == 0) return {false, err, format_win32_error(ht::i18n::S::MsgPathGetFail, err)};

    std::wstring args = L"/select,\"" + std::wstring(path_buf, len) + L"\"";
    HINSTANCE res = lazy_shell_execute(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<intptr_t>(res) <= 32) return {false, ERROR_GEN_FAILURE, ht::i18n::tr_active_utf8(ht::i18n::S::MsgOpenExplorerFail)};
    char msg[128];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgOpenFolderOkFmt), pid);
    return {true, 0, msg};
}

ProcessActionResult show_file_properties(HWND owner, uint32_t pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error(ht::i18n::S::MsgPropsQueryFail, err)};
    }
    wchar_t path_buf[MAX_PATH * 4]{};
    DWORD len = static_cast<DWORD>(std::size(path_buf));
    const BOOL ok = QueryFullProcessImageNameW(h, 0, path_buf, &len);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok || len == 0) return {false, err, format_win32_error(ht::i18n::S::MsgPathUnavailable, err)};

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST;
    sei.hwnd = owner;
    sei.lpVerb = L"properties";
    sei.lpFile = path_buf;
    sei.nShow = SW_SHOW;
    if (!lazy_shell_execute_ex(&sei)) {
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgPropsDlgFail)};
    }
    return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPropsOk)};
}

ProcessActionResult search_process_online(const char* proc_name) {
    if (!proc_name || !proc_name[0]) return {false, 0, ht::i18n::tr_active_utf8(ht::i18n::S::MsgInvalidProcName)};
    std::wstring url = L"https://www.bing.com/search?q=windows+process+" + utf8_to_wide(proc_name);
    if (reinterpret_cast<INT_PTR>(lazy_shell_execute(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        return {false, 0, ht::i18n::tr_active_utf8(ht::i18n::S::BrowserFailed)};
    char msg[256];
    ht::win::fmt_a(msg, sizeof(msg), ht::i18n::tr_active_utf8(ht::i18n::S::MsgSearchOnlineOkFmt), proc_name);
    return {true, 0, msg};
}

ProcessDetails query_process_details(uint32_t pid, bool query_version_info) {
    ProcessDetails d{};
    d.pid = pid;
    if (pid == 0 || pid == 4) return d;

    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return d;

    wchar_t path_buf[MAX_PATH * 4]{};
    DWORD len = static_cast<DWORD>(std::size(path_buf));
    if (QueryFullProcessImageNameW(h, 0, path_buf, &len) && len > 0) {
        d.full_path = wide_to_utf8(path_buf, static_cast<int>(len));
        if (query_version_info) {
            query_version_strings(path_buf, d.file_description, d.company_name);
        }
    }

    const DWORD prio = GetPriorityClass(h);
    if (prio != 0) {
        d.priority = win32_priority_to_enum(prio);
        d.is_efficiency_mode = (prio == IDLE_PRIORITY_CLASS);
    }

    d.gdi_objects = GetGuiResources(h, GR_GDIOBJECTS);
    d.user_objects = GetGuiResources(h, GR_USEROBJECTS);

    BOOL wow64 = FALSE;
    if (IsWow64Process(h, &wow64)) {
        d.is_wow64 = (wow64 == TRUE);
    }

    HANDLE tok = nullptr;
    if (OpenProcessToken(h, TOKEN_QUERY, &tok)) {
        TOKEN_ELEVATION elev{};
        DWORD ret = 0;
        if (GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &ret)) {
            d.is_elevated = (elev.TokenIsElevated != 0);
        }
        BYTE user_buf[512]{};
        if (GetTokenInformation(tok, TokenUser, user_buf, sizeof(user_buf), &ret)) {
            const auto* tu = reinterpret_cast<const TOKEN_USER*>(user_buf);
            wchar_t name[128]{};
            wchar_t dom[128]{};
            DWORD nlen = 128, dlen = 128;
            SID_NAME_USE use{};
            if (LookupAccountSidW(nullptr, tu->User.Sid, name, &nlen, dom, &dlen, &use)) {
                if (dlen > 0) {
                    d.user_domain = wide_to_utf8(dom, static_cast<int>(dlen)) + "\\" + wide_to_utf8(name, static_cast<int>(nlen));
                } else {
                    d.user_domain = wide_to_utf8(name, static_cast<int>(nlen));
                }
            }
        }
        CloseHandle(tok);
    }

    CloseHandle(h);
    return d;
}

bool query_pid_image_path_w(uint32_t pid, wchar_t* out_buf, uint32_t buf_chars) noexcept {
    if (pid <= 4 || !out_buf || buf_chars < 4) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD len = buf_chars;
    const BOOL ok = QueryFullProcessImageNameW(h, 0, out_buf, &len);
    CloseHandle(h);
    return (ok && len > 0);
}

std::wstring extract_exe_path_w(const std::string& raw_cmd_or_path) {
    if (raw_cmd_or_path.empty()) return {};
    std::wstring w = utf8_to_wide(raw_cmd_or_path.c_str());
    if (w.empty()) return {};

    if (w.find(L'%') != std::wstring::npos) {
        wchar_t exp[MAX_PATH * 4]{};
        DWORD n = ExpandEnvironmentStringsW(w.c_str(), exp, static_cast<DWORD>(std::size(exp)));
        if (n > 0 && n < std::size(exp)) w.assign(exp);
    }

    size_t a = 0;
    while (a < w.size() && (w[a] == L' ' || w[a] == L'\t')) ++a;
    if (a >= w.size()) return {};

    if (w[a] == L'"') {
        size_t b = w.find(L'"', a + 1);
        if (b != std::wstring::npos && b > a + 1) return w.substr(a + 1, b - a - 1);
    }

    std::wstring lower = w;
    for (wchar_t& ch : lower) if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch | 0x20);
    for (const wchar_t* ext : {L".exe", L".msc", L".cpl"}) {
        size_t pos = lower.find(ext, a);
        if (pos != std::wstring::npos) {
            return w.substr(a, pos + std::wcslen(ext) - a);
        }
    }
    size_t sp = w.find(L' ', a);
    return (sp != std::wstring::npos) ? w.substr(a, sp - a) : w.substr(a);
}

std::wstring resolve_system_fallback_exe_w(const char* image_name) {
    if (!image_name || !image_name[0]) return {};
    const std::wstring name_w = utf8_to_wide(image_name);
    if (name_w.empty() || name_w.find(L'\\') != std::wstring::npos || name_w.find(L'/') != std::wstring::npos) return {};
    if (name_w.find(L'.') == std::wstring::npos) return {};

    wchar_t sys_dir[MAX_PATH]{};
    wchar_t win_dir[MAX_PATH]{};
    GetSystemDirectoryW(sys_dir, MAX_PATH);
    GetWindowsDirectoryW(win_dir, MAX_PATH);

    auto try_path = [](const std::wstring& p) -> bool {
        const DWORD attr = GetFileAttributesW(p.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    };

    if (sys_dir[0]) {
        std::wstring p = std::wstring(sys_dir) + L"\\" + name_w;
        if (try_path(p)) return p;
    }
#if !defined(_WIN64)
    // 32-bit x86 running under WoW64 on 64-bit Windows: bypass SysWOW64 redirection for 64-bit-only binaries (e.g. dwm.exe).
    if (win_dir[0]) {
        std::wstring p = std::wstring(win_dir) + L"\\Sysnative\\" + name_w;
        if (try_path(p)) return p;
        std::wstring wbem_nat = std::wstring(win_dir) + L"\\Sysnative\\wbem\\" + name_w;
        if (try_path(wbem_nat)) return wbem_nat;
    }
#endif
    if (win_dir[0]) {
        std::wstring p = std::wstring(win_dir) + L"\\" + name_w;
        if (try_path(p)) return p;
        std::wstring wbem = std::wstring(win_dir) + L"\\System32\\wbem\\" + name_w;
        if (try_path(wbem)) return wbem;
    }
    if (_stricmp(image_name, "MsMpEng.exe") == 0 || _stricmp(image_name, "NisSrv.exe") == 0) {
        wchar_t pf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH) > 0) {
            std::wstring p = std::wstring(pf) + L"\\Windows Defender\\" + name_w;
            if (try_path(p)) return p;
        }
    }
    return {};
}

void query_exe_identity(const wchar_t* full_path, std::string& out_desc, HICON& out_icon, int icon_px) {
    out_desc.clear();
    out_icon = nullptr;
    if (!full_path || !full_path[0]) return;

    std::string comp;
    query_version_strings(full_path, out_desc, comp);
    if (out_desc.find("TODO:") != std::string::npos) {
        out_desc.clear();
    }

    // Zero-Shell32 native icon extraction via user32!PrivateExtractIconsW
    using FnPrivExtract = UINT(WINAPI*)(LPCWSTR, int, int, int, HICON*, UINT*, UINT, UINT);
    static FnPrivExtract p_extract = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
            p_extract = reinterpret_cast<FnPrivExtract>(reinterpret_cast<void*>(GetProcAddress(u32, "PrivateExtractIconsW")));
        }
    }
    if (p_extract) {
        HICON ic = nullptr;
        UINT id = 0;
        const UINT got = p_extract(full_path, 0, icon_px, icon_px, &ic, &id, 1, 0);
        if (got >= 1 && ic) {
            out_icon = ic;
        }
    }
}

namespace {
constexpr wchar_t kIfeoTaskMgrKey[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\taskmgr.exe";

std::wstring get_self_exe_path_w() {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return (n > 0 && n < std::size(buf)) ? std::wstring(buf, n) : std::wstring();
}
} // namespace

bool is_current_process_elevated() noexcept {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION elev{};
    DWORD ret = 0;
    const BOOL ok = GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &ret);
    CloseHandle(tok);
    return ok && (elev.TokenIsElevated != 0);
}

namespace {
constexpr wchar_t kSilentAdminTaskReg[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Schedule\\TaskCache\\Tree\\HyperTaskAdmin";
constexpr wchar_t kNativeTaskMgrTaskName[] = L"HyperTaskNativeTaskMgr";
constexpr wchar_t kNativeTaskMgrTaskReg[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Schedule\\TaskCache\\Tree\\HyperTaskNativeTaskMgr";

bool run_hidden_exe(const std::wstring& cmd_line, DWORD& out_exit_code) noexcept {
    out_exit_code = 1;
    std::vector<wchar_t> mut(cmd_line.begin(), cmd_line.end());
    mut.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 8000);
    GetExitCodeProcess(pi.hProcess, &out_exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool scheduled_task_exists_reg(const wchar_t* reg_path) noexcept {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, reg_path, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return false;
    }
    RegCloseKey(key);
    return true;
}

std::string xml_escape_utf8(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string current_user_sid_utf8() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return {};
    DWORD need = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &need);
    std::string sid_str;
    if (need > 0) {
        std::vector<BYTE> buf(need);
        if (GetTokenInformation(tok, TokenUser, buf.data(), need, &need)) {
            auto* tu = reinterpret_cast<TOKEN_USER*>(buf.data());
            LPSTR s = nullptr;
            if (ConvertSidToStringSidA(tu->User.Sid, &s) && s) {
                sid_str = s;
                LocalFree(s);
            }
        }
    }
    CloseHandle(tok);
    return sid_str;
}

bool create_elevated_ondemand_task(const wchar_t* task_name, const std::wstring& exe_path, const char* args_u8, DWORD& out_err) {
    out_err = 0;
    const std::string sid = current_user_sid_utf8();
    const std::string exe_u8 = xml_escape_utf8(wide_to_utf8(exe_path.c_str(), static_cast<int>(exe_path.size())));
    std::string xml_u8 = "<?xml version=\"1.0\" encoding=\"UTF-16\"?>"
                         "<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
                         "<Principals><Principal id=\"Author\">";
    if (!sid.empty()) {
        xml_u8 += "<UserId>" + sid + "</UserId>";
    }
    xml_u8 += "<LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel>"
              "</Principal></Principals><Settings>"
              "<MultipleInstancesPolicy>Parallel</MultipleInstancesPolicy>"
              "<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
              "<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
              "<AllowStartOnDemand>true</AllowStartOnDemand>"
              "<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>"
              "</Settings><Actions Context=\"Author\"><Exec>"
              "<Command>" + exe_u8 + "</Command>"
              "<Arguments>" + std::string(args_u8 ? args_u8 : "") + "</Arguments>"
              "</Exec></Actions></Task>";

    const int wlen = MultiByteToWideChar(CP_UTF8, 0, xml_u8.data(), static_cast<int>(xml_u8.size()), nullptr, 0);
    if (wlen <= 0) { out_err = GetLastError(); return false; }
    std::wstring xml_w(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, xml_u8.data(), static_cast<int>(xml_u8.size()), xml_w.data(), wlen);

    wchar_t tmp_dir[MAX_PATH]{};
    wchar_t tmp_xml[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tmp_dir) == 0 || GetTempFileNameW(tmp_dir, L"htx", 0, tmp_xml) == 0) {
        out_err = GetLastError();
        return false;
    }
    HANDLE hf = CreateFileW(tmp_xml, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        out_err = GetLastError();
        DeleteFileW(tmp_xml);
        return false;
    }
    const uint16_t bom = 0xFEFFu;
    DWORD wr = 0;
    WriteFile(hf, &bom, sizeof(bom), &wr, nullptr);
    WriteFile(hf, xml_w.data(), static_cast<DWORD>(xml_w.size() * sizeof(wchar_t)), &wr, nullptr);
    CloseHandle(hf);

    DWORD exit_code = 1;
    const std::wstring cmd = std::wstring(L"schtasks.exe /Create /TN \"") + task_name + L"\" /XML \"" + std::wstring(tmp_xml) + L"\" /F";
    const bool ok = run_hidden_exe(cmd, exit_code) && exit_code == 0;
    DeleteFileW(tmp_xml);
    if (!ok) out_err = exit_code;
    return ok;
}

bool delete_scheduled_task(const wchar_t* task_name, const wchar_t* reg_path, DWORD& out_err) noexcept {
    out_err = 0;
    if (!scheduled_task_exists_reg(reg_path)) return true;
    DWORD exit_code = 1;
    const std::wstring cmd = std::wstring(L"schtasks.exe /Delete /TN \"") + task_name + L"\" /F";
    if (!run_hidden_exe(cmd, exit_code) || exit_code != 0) {
        if (scheduled_task_exists_reg(reg_path)) {
            out_err = exit_code;
            return false;
        }
    }
    return true;
}

void ensure_native_taskmgr_task_installed() noexcept {
    if (!is_current_process_elevated()) return;
    std::wstring protected_exe;
    if (!stage_protected_permanent_exe(protected_exe)) return;
    DWORD err = 0;
    (void)create_elevated_ondemand_task(kNativeTaskMgrTaskName, protected_exe, "--native-taskmgr", err);
}

bool try_launch_native_taskmgr_via_task() noexcept {
    DWORD exit_code = 1;
    if (!run_hidden_exe(L"schtasks.exe /Run /TN \"HyperTaskNativeTaskMgr\"", exit_code) || exit_code != 0) {
        return false;
    }
    for (int i = 0; i < 40; ++i) {
        if (FindWindowW(L"TaskManagerWindow", nullptr) != nullptr) {
            return true;
        }
        Sleep(30);
    }
    return false;
}

TaskManagerOwner read_owner(HKEY key, const std::wstring& command) noexcept {
    wchar_t value[MAX_PATH * 4 + 16]{};
    DWORD size = sizeof(value), type = 0;
    const LONG rc = RegQueryValueExW(key, L"Debugger", nullptr, &type, reinterpret_cast<LPBYTE>(value), &size);
    if (rc == ERROR_FILE_NOT_FOUND) return TaskManagerOwner::Windows;
    if (rc == ERROR_SUCCESS && type == REG_SZ && size == (command.size() + 1) * sizeof(wchar_t) &&
        value[command.size()] == 0 && _wcsicmp(value, command.c_str()) == 0)
        return TaskManagerOwner::HyperTask;
    return TaskManagerOwner::Conflict;
}

std::wstring replacement_command() {
    const auto self = get_self_exe_path_w();
    return self.empty() ? std::wstring{} : L"\"" + self + L"\" --replaced";
}
} // namespace

bool is_native_taskmgr_task_installed() noexcept {
    if (is_current_process_elevated()) {
        return scheduled_task_exists_reg(kNativeTaskMgrTaskReg);
    }
    DWORD exit_code = 1;
    return run_hidden_exe(L"schtasks.exe /Query /TN \"HyperTaskNativeTaskMgr\"", exit_code) && exit_code == 0;
}

TaskManagerOwner taskmgr_owner() noexcept {
    HKEY key = nullptr;
    const LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (rc == ERROR_FILE_NOT_FOUND) return TaskManagerOwner::Windows;
    if (rc != ERROR_SUCCESS) return TaskManagerOwner::Conflict;
    const auto command = replacement_command();
    const auto owner = command.empty() ? TaskManagerOwner::Conflict : read_owner(key, command);
    RegCloseKey(key);
    return owner;
}

TaskManagerEntry taskmgr_entry(std::wstring_view origin) noexcept {
    if (origin == L"/2") return TaskManagerEntry::Shortcut;
    if (origin == L"/4") return TaskManagerEntry::Taskbar;
    if (origin == L"/3") return TaskManagerEntry::SecurityScreen;
    if (origin == L"/0") return TaskManagerEntry::WinX;
    if (origin == L"/7") return TaskManagerEntry::StartMenu;
    return TaskManagerEntry::Other;
}

uint32_t native_taskmgr_entries() noexcept {
    return i18n::load_pref_u32(L"NativeTaskMgrEntries", 0) & (entry_bit(TaskManagerEntry::Count) - 1);
}

namespace {
bool is_replace_enabled_for_current_user() noexcept {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\HyperTask", 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false; // Another Windows account that never enabled HyperTask -> forward to native Taskmgr
    }
    DWORD val = 1, sz = sizeof(val), type = 0;
    const LONG rc = RegQueryValueExW(key, L"ReplaceActive", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &sz);
    RegCloseKey(key);
    if (rc == ERROR_FILE_NOT_FOUND) return true; // Upgrade compat for the user who already enabled IFEO
    return rc == ERROR_SUCCESS && type == REG_DWORD && val != 0;
}
} // namespace

TaskManagerLaunch dispatch_taskmgr(std::wstring_view origin, bool elevated_request) {
    using Result = TaskManagerLaunch;
    const uint32_t entries = native_taskmgr_entries();
    const auto account = query_account_elevation_kind();
    const bool user_active = is_replace_enabled_for_current_user();
    if (elevated_request) {
        if (account != AccountElevationKind::ElevatedAdmin) return Result::WindowsFailed;
        if (user_active && entries == 0) return Result::WindowsFailed;
        if (user_active && !origin.empty() && !use_windows_taskmgr(entries, origin)) return Result::WindowsFailed;
        // Self-heal UAC-free native TaskMgr helper task for users upgrading from older IFEO setups
        if (user_active && !is_native_taskmgr_task_installed()) {
            ensure_native_taskmgr_task_installed();
        }
    } else {
        if (!is_taskmgr_replaced()) return Result::HyperTask;
        const bool want_native = !user_active || use_windows_taskmgr(entries, origin);
        if (!want_native) return Result::HyperTask;
    }

    std::wstring suffix;
    if (!origin.empty() && taskmgr_entry(origin) != TaskManagerEntry::Other) {
        suffix = L" ";
        suffix.append(origin);
    }
    if (!elevated_request && account == AccountElevationKind::SplitTokenAdmin) {
        // First try the protected on-demand scheduled task -> opens native Taskmgr.exe with ZERO UAC!
        if (try_launch_native_taskmgr_via_task()) {
            return Result::WindowsStarted;
        }
        const auto self = get_self_exe_path_w();
        if (self.empty()) return Result::WindowsFailed;
        const auto args = L"--native-taskmgr" + suffix;
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOASYNC;
        sei.lpVerb = L"runas";
        sei.lpFile = self.c_str();
        sei.lpParameters = args.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!lazy_shell_execute_ex(&sei))
            return GetLastError() == ERROR_CANCELLED ? Result::Cancelled : Result::WindowsFailed;
        return Result::WindowsStarted;
    }

    wchar_t dir[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return Result::WindowsFailed;
    std::wstring path = std::wstring(dir, n) + L"\\Taskmgr.exe";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // Windows would redirect a normal launch back to this handler.
    auto args = L"\"" + path + L"\"" + suffix;
    if (!CreateProcessW(path.c_str(), args.data(), nullptr, nullptr, FALSE, DEBUG_ONLY_THIS_PROCESS | CREATE_SUSPENDED,
                        nullptr, dir, &si, &pi)) return Result::WindowsFailed;
    const bool started = DebugActiveProcessStop(pi.dwProcessId) && ResumeThread(pi.hThread) != DWORD(-1);
    if (!started) TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    DWORD exit_code = 0;
    const bool ready = started && (WaitForSingleObject(pi.hProcess, 800) == WAIT_TIMEOUT ||
                                  (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code == 0));
    CloseHandle(pi.hProcess);
    return ready ? Result::WindowsStarted : Result::WindowsFailed;
}

ProcessActionResult set_taskmgr_replaced_direct(bool enable) {
    using S = i18n::S;
    const auto cmd = replacement_command();
    if (cmd.empty()) return {false, ERROR_FILE_NOT_FOUND, i18n::tr_active_utf8(S::MsgSelfPathFail)};
    HKEY key = nullptr;
    constexpr REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY;
    LONG rc = enable ? RegCreateKeyExW(HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, 0, nullptr, 0, access, nullptr, &key, nullptr)
                     : RegOpenKeyExW(HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, 0, access, &key);
    if (!enable && rc == ERROR_FILE_NOT_FOUND) {
        DWORD del_err = 0;
        (void)delete_scheduled_task(kNativeTaskMgrTaskName, kNativeTaskMgrTaskReg, del_err);
        cleanup_protected_permanent_exe_if_unused();
        return {true, 0, i18n::tr_active_utf8(S::MsgIfeoRestoredOk)};
    }
    if (rc != ERROR_SUCCESS)
        return {false, static_cast<DWORD>(rc), i18n::tr_active_utf8(enable ? S::MsgIfeoWriteAdmin : S::MsgIfeoRestoreAdmin)};
    const auto owner = read_owner(key, cmd);
    if (owner == TaskManagerOwner::Conflict) {
        RegCloseKey(key);
        return {false, ERROR_ALREADY_EXISTS, i18n::tr_active_utf8(S::RouteConflict)};
    }
    if (enable && owner == TaskManagerOwner::Windows)
        rc = RegSetValueExW(key, L"Debugger", 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    if (!enable && owner == TaskManagerOwner::HyperTask) rc = RegDeleteValueW(key, L"Debugger");
    const auto expected = enable ? TaskManagerOwner::HyperTask : TaskManagerOwner::Windows;
    if (rc == ERROR_SUCCESS && read_owner(key, cmd) != expected) rc = ERROR_INVALID_DATA;
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) return {false, static_cast<DWORD>(rc), i18n::tr_active_utf8(S::MsgIfeoToggleFail)};
    if (enable) {
        // Set up protected UAC-free native Task Manager launcher task during the same UAC consent
        ensure_native_taskmgr_task_installed();
        i18n::save_pref_u32(L"ReplaceActive", 1u);
    } else {
        DWORD del_err = 0;
        (void)delete_scheduled_task(kNativeTaskMgrTaskName, kNativeTaskMgrTaskReg, del_err);
        cleanup_protected_permanent_exe_if_unused();
        i18n::save_pref_u32(L"ReplaceActive", 0u);
    }
    return {true, 0, i18n::tr_active_utf8(enable ? S::MsgIfeoReplacedOk : S::MsgIfeoRestoredOk)};
}

ProcessActionResult set_taskmgr_replaced(bool enable, HWND owner) {
    if (is_current_process_elevated()) {
        return set_taskmgr_replaced_direct(enable);
    }
    const std::wstring self = get_self_exe_path_w();
    if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgLocateExeFail)};

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = owner;
    sei.lpVerb = L"runas";
    sei.lpFile = self.c_str();
    sei.lpParameters = enable ? L"--install-replace" : L"--uninstall-replace";
    sei.nShow = SW_HIDE;
    if (!lazy_shell_execute_ex(&sei)) {
        const DWORD err = GetLastError();
        return {false, err, ht::i18n::tr_active_utf8(err == ERROR_CANCELLED ? ht::i18n::S::MsgUacCancelled : ht::i18n::S::MsgUacFailed)};
    }
    DWORD exit_code = 1;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 15000);
        GetExitCodeProcess(sei.hProcess, &exit_code);
        CloseHandle(sei.hProcess);
    }
    if (exit_code == 0 && taskmgr_owner() == (enable ? TaskManagerOwner::HyperTask : TaskManagerOwner::Windows)) {
        i18n::save_pref_u32(L"ReplaceActive", enable ? 1u : 0u);
        return {true, 0, ht::i18n::tr_active_utf8(enable ? ht::i18n::S::MsgIfeoReplacedAdminOk : ht::i18n::S::MsgIfeoRestoredOk)};
    }
    return {false, exit_code, ht::i18n::tr_active_utf8(ht::i18n::S::MsgIfeoToggleFail)};
}

AccountElevationKind query_account_elevation_kind() noexcept {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return is_current_process_elevated() ? AccountElevationKind::ElevatedAdmin : AccountElevationKind::StandardUser;
    }
    TOKEN_ELEVATION_TYPE et = TokenElevationTypeDefault;
    DWORD sz = sizeof(et);
    const BOOL ok = GetTokenInformation(tok, TokenElevationType, &et, sz, &sz);
    CloseHandle(tok);
    if (ok) {
        if (et == TokenElevationTypeFull) return AccountElevationKind::ElevatedAdmin;
        if (et == TokenElevationTypeLimited) return AccountElevationKind::SplitTokenAdmin;
    }
    return is_current_process_elevated() ? AccountElevationKind::ElevatedAdmin : AccountElevationKind::StandardUser;
}

TaskQueryState query_silent_admin_task_state() noexcept {
    DWORD exit_code = 1;
    // schtasks /Query succeeds even for non-admin Medium Integrity users (verified on Win11)
    if (!run_hidden_exe(L"schtasks.exe /Query /TN \"HyperTaskAdmin\"", exit_code)) {
        return TaskQueryState::Unknown;
    }
    return (exit_code == 0) ? TaskQueryState::Ready : TaskQueryState::Missing;
}

bool is_silent_admin_task_enabled() noexcept {
    if (ht::i18n::load_pref_u32(L"SilentAdmin", 0u) == 0u) return false;
    return is_current_process_elevated() ? scheduled_task_exists_reg(kSilentAdminTaskReg) : true;
}

ProcessActionResult set_silent_admin_task_direct(bool enable, const wchar_t* target_exe) {
    DWORD err = 0;
    if (enable) {
        const std::wstring self = (target_exe && *target_exe) ? std::wstring(target_exe) : get_self_exe_path_w();
        if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgSelfPathFail)};
        if (!create_elevated_ondemand_task(L"HyperTaskAdmin", self, "--elevated-relaunch", err)) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
        }
        ht::i18n::save_pref_u32(L"SilentAdmin", 1u);
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastSilentAdminOn)};
    } else {
        if (!delete_scheduled_task(L"HyperTaskAdmin", kSilentAdminTaskReg, err)) {
            return {false, err, ht::i18n::tr_active_utf8(ht::i18n::S::MsgPermModeFail)};
        }
        ht::i18n::save_pref_u32(L"SilentAdmin", 0u);
        return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::ToastSilentAdminOff)};
    }
}

bool try_launch_via_silent_admin_task() noexcept {
    if (is_current_process_elevated() || ht::i18n::load_pref_u32(L"SilentAdmin", 0u) == 0u) return false;
    DWORD exit_code = 1;
    if (!run_hidden_exe(L"schtasks.exe /Run /TN \"HyperTaskAdmin\"", exit_code) || exit_code != 0) {
        return false;
    }
    // Wait up to 1.2s to verify the elevated instance actually created its window; if the task target
    // was moved/deleted or blocked, fall back gracefully to launching the normal window instead of vanishing!
    for (int i = 0; i < 30; ++i) {
        if (FindWindowW(L"HyperTaskMainWindow", nullptr) != nullptr) {
            return true;
        }
        Sleep(40);
    }
    return false;
}

ProcessActionResult relaunch_self_as_admin(HWND owner, const wchar_t* extra_args) {
    const std::wstring self = get_self_exe_path_w();
    if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, ht::i18n::tr_active_utf8(ht::i18n::S::MsgLocateExeFail)};
    HINSTANCE res = lazy_shell_execute(owner, L"runas", self.c_str(), extra_args, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<intptr_t>(res) <= 32) {
        return {false, GetLastError(), ht::i18n::tr_active_utf8(ht::i18n::S::MsgAdminRestartFail)};
    }
    return {true, 0, ht::i18n::tr_active_utf8(ht::i18n::S::MsgAdminRestarting)};
}

} // namespace ht::core
