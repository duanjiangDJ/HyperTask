#include "core/auto_updater.hpp"
#include "core/process_ops.hpp"
#include "core/telemetry_service.hpp"
#include "core/win_compat.hpp"
#include "ui/app_window.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace {

// Zero-Shell32 command line tokenizer (avoids importing shell32!CommandLineToArgvW!)
std::vector<std::wstring> split_cmdline(const wchar_t* cmd) {
    std::vector<std::wstring> args;
    if (!cmd) return args;
    const wchar_t* p = cmd;
    while (*p) {
        while (*p == L' ' || *p == L'\t') ++p;
        if (!*p) break;
        std::wstring arg;
        bool in_quotes = false;
        while (*p) {
            if (*p == L'"') {
                in_quotes = !in_quotes;
                ++p;
            } else if (!in_quotes && (*p == L' ' || *p == L'\t')) {
                break;
            } else {
                arg.push_back(*p++);
            }
        }
        if (!arg.empty()) args.push_back(std::move(arg));
    }
    return args;
}

bool iequals_w(const std::wstring& a, const wchar_t* b) noexcept {
    return _wcsicmp(a.c_str(), b) == 0;
}

} // namespace

int main() {
    LARGE_INTEGER start_qpc{};
    QueryPerformanceCounter(&start_qpc);
    ht::win::enable_per_monitor_dpi_v2();

    DWORD pids[2]{};
    if (GetConsoleProcessList(pids, 2) == 1) {
        FreeConsole();
    }

    const auto args = split_cmdline(GetCommandLineW());
    int initial_tab = -1;
    int show_cmd = SW_SHOWNORMAL;
    bool force_new = false;
    std::wstring bench_out;

    for (size_t i = 1; i < args.size(); ++i) {
        const auto& a = args[i];
        if (iequals_w(a, L"--telemetry-service")) {
            return ht::core::run_telemetry_service_main();
        }
        if (iequals_w(a, L"--install-service")) {
            auto res = ht::core::set_permanent_admin_mode_direct(ht::core::PermanentAdminMode::TelemetryService);
            return res.ok ? 0 : 1;
        }
        if (iequals_w(a, L"--uninstall-service")) {
            auto res = ht::core::set_telemetry_service_direct(false);
            return res.ok ? 0 : 1;
        }
        if (a.size() == 17 && _wcsnicmp(a.c_str(), L"--set-perm-mode=", 16) == 0 && a[16] >= L'0' && a[16] <= L'2') {
            auto res = ht::core::set_permanent_admin_mode_direct(static_cast<ht::core::PermanentAdminMode>(a[16] - L'0'));
            return res.ok ? 0 : 1;
        }
        if (iequals_w(a, L"--install-replace")) {
            auto res = ht::core::set_taskmgr_replaced_direct(true);
            return res.ok ? 0 : 1;
        }
        if (iequals_w(a, L"--uninstall-replace")) {
            auto res = ht::core::set_taskmgr_replaced_direct(false);
            return res.ok ? 0 : 1;
        }
        if (iequals_w(a, L"--install-silent-admin")) {
            auto res = ht::core::set_permanent_admin_mode_direct(ht::core::PermanentAdminMode::SilentAdmin);
            return res.ok ? 0 : 1;
        }
        if (iequals_w(a, L"--uninstall-silent-admin")) {
            auto res = ht::core::set_silent_admin_task_direct(false);
            return res.ok ? 0 : 1;
        }
        const bool elevated_request = iequals_w(a, L"--native-taskmgr");
        if (elevated_request || iequals_w(a, L"--replaced")) {
            const size_t pos = i + (elevated_request ? 1 : 2);
            const auto origin = pos + 1 == args.size() ? std::wstring_view(args[pos]) : std::wstring_view{};
            const auto result = ht::core::dispatch_taskmgr(origin, elevated_request);
            if (result == ht::core::TaskManagerLaunch::WindowsStarted ||
                result == ht::core::TaskManagerLaunch::Cancelled) return 0;
            if (result == ht::core::TaskManagerLaunch::WindowsFailed) {
                const auto pref = ht::i18n::load_pref_u32(L"Language", 0);
                const auto lang = ht::i18n::resolve_lang(pref < static_cast<uint32_t>(ht::i18n::LangChoice::Count)
                    ? static_cast<ht::i18n::LangChoice>(pref) : ht::i18n::LangChoice::Auto);
                MessageBoxW(nullptr, ht::i18n::tr(lang, ht::i18n::S::RouteFailed), L"HyperTask", MB_ICONWARNING);
            }
            break;
        }
        if (iequals_w(a, L"--elevated-relaunch") || iequals_w(a, L"--force-new")) {
            force_new = true;
            continue;
        }
        if (iequals_w(a, L"--bench-startup") && i + 1 < args.size()) {
            bench_out = args[++i];
            force_new = true;
            continue;
        }
        if (iequals_w(a, L"/d") || iequals_w(a, L"-m") || iequals_w(a, L"--minimized")) {
            show_cmd = SW_SHOWMINNOACTIVE;
            continue;
        }
        if (a.size() == 7 && _wcsnicmp(a.c_str(), L"--tab=", 6) == 0 && a[6] >= L'0' && a[6] <= L'7') {
            initial_tab = static_cast<int>(a[6] - L'0');
            continue;
        }
        if (iequals_w(a, L"--tab") && i + 1 < args.size() && args[i + 1].size() == 1 &&
            args[i + 1][0] >= L'0' && args[i + 1][0] <= L'7') {
            initial_tab = static_cast<int>(args[++i][0] - L'0');
            continue;
        }
    }

    // Atomic next-launch self-update swap (runs BEFORE single-instance check or window creation;
    // skips during --bench-startup so benchmark timings stay unaffected).
    if (bench_out.empty() && ht::core::try_apply_staged_update_on_startup(GetCommandLineW())) {
        return 0;
    }

    // Single-instance activation: when opened via Ctrl+Shift+Esc / Taskbar / taskmgr while already running,
    // immediately bring the live HyperTask window to the foreground instead of spawning a duplicate!
    if (!force_new) {
        if (HWND existing = FindWindowW(L"HyperTaskMainWindow", nullptr)) {
            PostMessageW(existing, WM_APP + 3, static_cast<WPARAM>(initial_tab), 0);
            SetForegroundWindow(existing);
            return 0;
        }
        // Optional silent Admin elevation via on-demand Scheduled Task (0 UAC prompts, 0 background service!)
        if (bench_out.empty() && ht::core::try_launch_via_silent_admin_task()) {
            return 0;
        }
    } else {
        // Wait briefly for the previous non-elevated instance to close during Admin relaunch
        for (int tries = 0; tries < 25; ++tries) {
            if (!FindWindowW(L"HyperTaskMainWindow", nullptr)) break;
            Sleep(20);
        }
    }

    ht::ui::AppWindow app;
    if (!bench_out.empty()) {
        app.configure_startup_bench(start_qpc.QuadPart, bench_out);
    }
    if (!app.create(GetModuleHandleW(nullptr), show_cmd, initial_tab)) {
        MessageBoxW(nullptr, ht::i18n::tr_active(ht::i18n::S::WindowFailed), L"HyperTask", MB_ICONERROR);
        return 1;
    }
    return app.run_message_loop();
}
