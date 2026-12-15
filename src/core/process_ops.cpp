#include "process_ops.hpp"
#include "win_compat.hpp"

#include <windows.h>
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

std::string format_win32_error(const char* prefix, DWORD err) {
    char buf[192];
    if (err == ERROR_ACCESS_DENIED) {
        ht::win::fmt_a(buf, sizeof(buf), "%s：拒绝访问（请以管理员身份运行）。", prefix);
    } else if (err == ERROR_INVALID_PARAMETER) {
        ht::win::fmt_a(buf, sizeof(buf), "%s：目标进程已退出。", prefix);
    } else {
        ht::win::fmt_a(buf, sizeof(buf), "%s（错误码 %lu）。", prefix, static_cast<unsigned long>(err));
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
                                       L"选择允许该进程在哪些逻辑处理器上运行：",
                                       WS_CHILD | WS_VISIBLE, 16, 12, 340, 20, hwnd, nullptr, nullptr, nullptr);
            set_font(lbl);

            st->chk_all = CreateWindowExW(0, L"BUTTON", L"<所有处理器>",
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
            HWND ok = CreateWindowExW(0, L"BUTTON", L"确定",
                                      WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                      190, btn_y, 80, 28, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
            HWND cancel = CreateWindowExW(0, L"BUTTON", L"取消",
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
                    MessageBoxW(hwnd, L"进程必须至少关联一个逻辑处理器。", L"处理器相关性", MB_ICONWARNING);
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
    switch (p) {
        case ProcessPriority::Idle: return "低";
        case ProcessPriority::BelowNormal: return "低于正常";
        case ProcessPriority::Normal: return "正常";
        case ProcessPriority::AboveNormal: return "高于正常";
        case ProcessPriority::High: return "高";
        case ProcessPriority::Realtime: return "实时";
        default: return "—";
    }
}

const char* status_to_string(ProcessStatus s) noexcept {
    switch (s) {
        case ProcessStatus::Running: return "正在运行";
        case ProcessStatus::Suspended: return "已挂起";
        case ProcessStatus::HighUsage: return "高占用";
        case ProcessStatus::System: return "系统";
        case ProcessStatus::Efficiency: return "效率模式";
        default: return "正在运行";
    }
}

ProcessActionResult terminate_process(uint32_t pid) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, "受保护的 Windows 内核进程无法结束。"};
    }
    if (pid == GetCurrentProcessId()) {
        return {false, ERROR_ACCESS_DENIED, "已阻止结束 HyperTask 自身进程。"};
    }
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法打开进程", err)};
    }
    const BOOL ok = TerminateProcess(h, 1);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return {false, err, format_win32_error("结束进程失败", err)};
    return {true, 0, "已结束进程 PID " + std::to_string(pid)};
}

ProcessActionResult terminate_process_tree(uint32_t pid, const SystemSnapshot& snap) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, "受保护的 Windows 内核进程无法结束。"};
    }
    std::vector<uint32_t> order;
    std::unordered_set<uint32_t> seen;
    order.push_back(pid);
    seen.insert(pid);
    for (size_t i = 0; i < order.size(); ++i) {
        const uint32_t cur = order[i];
        for (const auto& p : snap.processes) {
            if (p.parent_pid == cur && p.pid != 0 && p.pid != 4 && seen.insert(p.pid).second) {
                order.push_back(p.pid);
            }
        }
    }
    uint32_t killed = 0, failed = 0;
    DWORD last_err = 0;
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        auto r = terminate_process(*it);
        if (r.ok) ++killed;
        else { ++failed; last_err = r.win32_error; }
    }
    if (killed == 0) return {false, last_err, format_win32_error("结束进程树失败", last_err)};
    return {true, 0, "已结束进程树中共 " + std::to_string(killed) + " 个进程" +
                         (failed > 0 ? "（" + std::to_string(failed) + " 个受保护）" : "")};
}

bool is_explorer_process_name(const char* name) noexcept {
    return name && _stricmp(name, "explorer.exe") == 0;
}

ProcessActionResult restart_explorer_process(uint32_t pid) {
    if (pid > 4 && pid != GetCurrentProcessId()) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (!h) {
            const DWORD err = GetLastError();
            return {false, err, format_win32_error("无法结束 Windows 资源管理器", err)};
        }
        const BOOL ok = TerminateProcess(h, 0);
        if (ok) {
            WaitForSingleObject(h, 2000);
        }
        CloseHandle(h);
        if (!ok) {
            const DWORD err = GetLastError();
            return {false, err, format_win32_error("结束 Windows 资源管理器失败", err)};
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
        return {false, err, format_win32_error("重启 Windows 资源管理器失败", err)};
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {true, 0, "已重新启动 Windows 资源管理器 (explorer.exe)"};
}

ProcessActionResult suspend_process(uint32_t pid) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) {
        return {false, ERROR_ACCESS_DENIED, "无法挂起受保护进程或自身。"};
    }
    static auto fn = reinterpret_cast<FnNtSuspendProcess>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSuspendProcess")));
    if (!fn) return {false, ERROR_PROC_NOT_FOUND, "NtSuspendProcess 不可用。"};

    HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法挂起进程", err)};
    }
    const NTSTATUS st = fn(h);
    CloseHandle(h);
    if (st < 0) return {false, static_cast<uint32_t>(st), "挂起进程失败。"};
    return {true, 0, "已挂起进程 PID " + std::to_string(pid)};
}

ProcessActionResult resume_process(uint32_t pid) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, "无法操作内核进程。"};
    }
    static auto fn = reinterpret_cast<FnNtResumeProcess>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtResumeProcess")));
    if (!fn) return {false, ERROR_PROC_NOT_FOUND, "NtResumeProcess 不可用。"};

    HANDLE h = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法恢复进程", err)};
    }
    const NTSTATUS st = fn(h);
    CloseHandle(h);
    if (st < 0) return {false, static_cast<uint32_t>(st), "恢复进程失败。"};
    return {true, 0, "已恢复进程 PID " + std::to_string(pid)};
}

ProcessActionResult set_process_priority(uint32_t pid, ProcessPriority priority) {
    if (pid == 0 || pid == 4) {
        return {false, ERROR_ACCESS_DENIED, "无法修改内核进程优先级。"};
    }
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法设置优先级", err)};
    }
    const BOOL ok = SetPriorityClass(h, enum_to_win32_priority(priority));
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return {false, err, format_win32_error("设置优先级失败", err)};
    return {true, 0, std::string("已将 PID ") + std::to_string(pid) + " 优先级设为：" + priority_to_string(priority)};
}

ProcessActionResult set_efficiency_mode(uint32_t pid, bool enable) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) {
        return {false, ERROR_ACCESS_DENIED, "无法对该进程切换效率模式。"};
    }
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法切换效率模式", err)};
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
        return {false, err, format_win32_error("效率模式设置失败", err)};
    }
    return {true, 0, std::string(enable ? "已为 PID " : "已关闭 PID ") + std::to_string(pid) +
                         (enable ? " 启用效率模式 (EcoQoS)" : " 的效率模式")};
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
        return {false, ERROR_INVALID_PARAMETER, "无效的进程或处理器掩码。"};
    }
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法修改相关性", err)};
    }
    const BOOL ok = SetProcessAffinityMask(h, static_cast<DWORD_PTR>(mask));
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) return {false, err, format_win32_error("设置处理器相关性失败", err)};
    return {true, 0, "已更新 PID " + std::to_string(pid) + " 的 CPU 相关性"};
}

ProcessActionResult show_affinity_dialog(HWND owner, uint32_t pid, const char* proc_name) {
    uint64_t pm = 0, sm = 0;
    if (!get_process_affinity(pid, pm, sm)) {
        return {false, GetLastError(), "无法读取该进程的处理器相关性（受保护进程需管理员权限）。"};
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

    std::wstring title = L"处理器相关性 — " + utf8_to_wide(proc_name ? proc_name : "");
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        L"HyperTaskAffinityDlg",
        title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlg_w, dlg_h,
        owner, nullptr, GetModuleHandleW(nullptr), &st);
    if (!dlg) return {false, GetLastError(), "无法创建相关性设置窗口。"};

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

    if (!st.accepted) return {false, 0, "已取消相关性修改"};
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
        return {false, err, format_win32_error("无法查询映像路径", err)};
    }
    wchar_t path_buf[MAX_PATH * 4]{};
    DWORD len = static_cast<DWORD>(std::size(path_buf));
    const BOOL ok = QueryFullProcessImageNameW(h, 0, path_buf, &len);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok || len == 0) return {false, err, format_win32_error("无法获取映像路径", err)};

    std::wstring args = L"/select,\"" + std::wstring(path_buf, len) + L"\"";
    HINSTANCE res = lazy_shell_execute(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<intptr_t>(res) <= 32) return {false, ERROR_GEN_FAILURE, "打开资源管理器失败。"};
    return {true, 0, "已打开文件所在位置 (PID " + std::to_string(pid) + ")"};
}

ProcessActionResult show_file_properties(HWND owner, uint32_t pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        const DWORD err = GetLastError();
        return {false, err, format_win32_error("无法查询进程文件属性", err)};
    }
    wchar_t path_buf[MAX_PATH * 4]{};
    DWORD len = static_cast<DWORD>(std::size(path_buf));
    const BOOL ok = QueryFullProcessImageNameW(h, 0, path_buf, &len);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok || len == 0) return {false, err, format_win32_error("映像路径不可用", err)};

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_INVOKEIDLIST;
    sei.hwnd = owner;
    sei.lpVerb = L"properties";
    sei.lpFile = path_buf;
    sei.nShow = SW_SHOW;
    if (!lazy_shell_execute_ex(&sei)) {
        return {false, GetLastError(), "打开文件属性对话框失败。"};
    }
    return {true, 0, "已打开属性窗口"};
}

ProcessActionResult search_process_online(const char* proc_name) {
    if (!proc_name || !proc_name[0]) return {false, 0, "无效进程名。"};
    std::wstring url = L"https://www.bing.com/search?q=windows+process+" + utf8_to_wide(proc_name);
    lazy_shell_execute(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return {true, 0, std::string("已在浏览器中搜索：") + proc_name};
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

bool is_taskmgr_replaced() noexcept {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t val[MAX_PATH * 4]{};
    DWORD sz = sizeof(val);
    DWORD type = 0;
    const LONG rc = RegQueryValueExW(key, L"Debugger", nullptr, &type, reinterpret_cast<LPBYTE>(val), &sz);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || val[0] == L'\0') {
        return false;
    }
    std::wstring cur = val;
    std::wstring self = get_self_exe_path_w();
    if (self.empty()) return false;
    for (wchar_t& c : cur) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c | 0x20);
    for (wchar_t& c : self) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c | 0x20);
    return cur.find(self) != std::wstring::npos;
}

ProcessActionResult set_taskmgr_replaced_direct(bool enable) {
    if (enable) {
        const std::wstring self = get_self_exe_path_w();
        if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, "无法获取当前可执行文件路径。"};
        const std::wstring cmd = L"\"" + self + L"\" --replaced";
        HKEY key = nullptr;
        const LONG rc = RegCreateKeyExW(
            HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, 0, nullptr, 0,
            KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, nullptr);
        if (rc != ERROR_SUCCESS) {
            return {false, static_cast<uint32_t>(rc), "写入系统替换注册表需要管理员权限。"};
        }
        const LONG s = RegSetValueExW(
            key, L"Debugger", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
        if (s != ERROR_SUCCESS) return {false, static_cast<uint32_t>(s), "设置 IFEO Debugger 失败。"};
        return {true, 0, "已替换系统任务管理器（Ctrl+Shift+Esc / 任务栏 / taskmgr 均已接管）"};
    } else {
        HKEY key = nullptr;
        const LONG rc = RegOpenKeyExW(
            HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, 0,
            KEY_SET_VALUE | KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
        if (rc == ERROR_FILE_NOT_FOUND) {
            return {true, 0, "已还原为 Windows 默认任务管理器"};
        }
        if (rc != ERROR_SUCCESS) {
            return {false, static_cast<uint32_t>(rc), "还原系统任务管理器需要管理员权限。"};
        }
        RegDeleteValueW(key, L"Debugger");
        DWORD subkeys = 0, values = 0;
        RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr);
        RegCloseKey(key);
        if (subkeys == 0 && values == 0) {
            RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kIfeoTaskMgrKey, KEY_WOW64_64KEY, 0);
        }
        return {true, 0, "已还原为 Windows 默认任务管理器"};
    }
}

ProcessActionResult set_taskmgr_replaced(bool enable, HWND owner) {
    if (is_current_process_elevated()) {
        return set_taskmgr_replaced_direct(enable);
    }
    const std::wstring self = get_self_exe_path_w();
    if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, "无法定位可执行文件。"};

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
        return {false, err, err == ERROR_CANCELLED ? "用户已取消 UAC 管理员授权。" : "请求管理员权限失败。"};
    }
    DWORD exit_code = 1;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 15000);
        GetExitCodeProcess(sei.hProcess, &exit_code);
        CloseHandle(sei.hProcess);
    }
    if (exit_code == 0 && is_taskmgr_replaced() == enable) {
        return {true, 0, enable ? "已通过管理员授权替换系统任务管理器" : "已还原为 Windows 默认任务管理器"};
    }
    return {false, exit_code, "修改系统任务管理器替换状态失败。"};
}

ProcessActionResult relaunch_self_as_admin(HWND owner, const wchar_t* extra_args) {
    const std::wstring self = get_self_exe_path_w();
    if (self.empty()) return {false, ERROR_FILE_NOT_FOUND, "无法定位可执行文件。"};
    HINSTANCE res = lazy_shell_execute(owner, L"runas", self.c_str(), extra_args, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<intptr_t>(res) <= 32) {
        return {false, GetLastError(), "取消或无法以管理员身份重启。"};
    }
    return {true, 0, "正在以管理员身份重启..."};
}

} // namespace ht::core
