#pragma once
// Universal Windows 7 / 8 / 10 / 11 compatibility + zero-bloat msvcrt formatting helpers.
// - Eliminates hard static imports on Win10-only USER32 DPI APIs (lazy GetProcAddress + Win7/8 fallback).
// - Routes formatting directly to OS-shared msvcrt.dll (_snprintf/_snwprintf), cutting ~150 KB of static libmingwex bloat.

#include <windows.h>

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cwchar>

namespace ht::win {

inline void enable_per_monitor_dpi_v2() noexcept {
    using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<FnSetDpiCtx>(reinterpret_cast<void*>(GetProcAddress(u32, "SetProcessDpiAwarenessContext")));
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE)) return;
    }
    SetProcessDPIAware();
}

[[nodiscard]] constexpr bool is_win8_or_later_version(DWORD major, DWORD minor) noexcept {
    return major > 6 || (major == 6 && minor >= 2);
}

// True un-shimmed Windows version check via ntdll!RtlGetVersion (Win7 SP1 = 6.1, Win8 = 6.2, Win10/11 = 10.0)
[[nodiscard]] inline bool is_win8_or_later() noexcept {
    static const bool res = []() noexcept {
        using FnRtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
        if (HMODULE nt = GetModuleHandleW(L"ntdll.dll")) {
            auto fn = reinterpret_cast<FnRtlGetVersion>(reinterpret_cast<void*>(GetProcAddress(nt, "RtlGetVersion")));
            if (fn) {
                OSVERSIONINFOW vi{};
                vi.dwOSVersionInfoSize = sizeof(vi);
                if (fn(&vi) == 0) {
                    return is_win8_or_later_version(vi.dwMajorVersion, vi.dwMinorVersion);
                }
            }
        }
        return false; // conservative fallback if version query fails
    }();
    return res;
}

[[nodiscard]] inline UINT get_dpi_for_system() noexcept {
    using FnGetSysDpi = UINT(WINAPI*)();
    static FnGetSysDpi fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
            fn = reinterpret_cast<FnGetSysDpi>(reinterpret_cast<void*>(GetProcAddress(u32, "GetDpiForSystem")));
        }
    }
    if (fn) {
        const UINT d = fn();
        if (d > 0) return d;
    }
    HDC dc = GetDC(nullptr);
    UINT dpi = 96;
    if (dc) {
        const int lx = GetDeviceCaps(dc, LOGPIXELSX);
        if (lx > 0) dpi = static_cast<UINT>(lx);
        ReleaseDC(nullptr, dc);
    }
    return dpi;
}

[[nodiscard]] inline UINT get_dpi_for_window(HWND hwnd) noexcept {
    using FnGetWinDpi = UINT(WINAPI*)(HWND);
    static FnGetWinDpi fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
            fn = reinterpret_cast<FnGetWinDpi>(reinterpret_cast<void*>(GetProcAddress(u32, "GetDpiForWindow")));
        }
    }
    if (fn && hwnd) {
        const UINT d = fn(hwnd);
        if (d > 0) return d;
    }
    return get_dpi_for_system();
}

[[nodiscard]] inline int get_system_metrics_for_dpi(int index, UINT dpi) noexcept {
    using FnGetMetricsDpi = int(WINAPI*)(int, UINT);
    static FnGetMetricsDpi fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
            fn = reinterpret_cast<FnGetMetricsDpi>(reinterpret_cast<void*>(GetProcAddress(u32, "GetSystemMetricsForDpi")));
        }
    }
    if (fn) return fn(index, dpi);
    return GetSystemMetrics(index);
}

// Guaranteed null-terminated native msvcrt.dll formatters (zero libmingwex mingw_pformat/wpformat/gdtoa linkage!)
inline int fmt_a(char* buf, size_t cap, const char* fmt, ...) noexcept {
    if (!buf || cap == 0) return 0;
    using FnVsnA = int(__cdecl*)(char*, size_t, const char*, va_list);
    static FnVsnA fn = []() noexcept -> FnVsnA {
        HMODULE m = GetModuleHandleW(L"msvcrt.dll");
        if (!m) m = LoadLibraryW(L"msvcrt.dll");
        return m ? reinterpret_cast<FnVsnA>(reinterpret_cast<void*>(GetProcAddress(m, "_vsnprintf"))) : nullptr;
    }();
    if (!fn) { buf[0] = '\0'; return 0; }
    va_list ap;
    va_start(ap, fmt);
    const int n = fn(buf, cap, fmt, ap);
    va_end(ap);
    buf[cap - 1] = '\0';
    return n;
}

inline int fmt_w(wchar_t* buf, size_t cap, const wchar_t* fmt, ...) noexcept {
    if (!buf || cap == 0) return 0;
    using FnVsnW = int(__cdecl*)(wchar_t*, size_t, const wchar_t*, va_list);
    static FnVsnW fn = []() noexcept -> FnVsnW {
        HMODULE m = GetModuleHandleW(L"msvcrt.dll");
        if (!m) m = LoadLibraryW(L"msvcrt.dll");
        return m ? reinterpret_cast<FnVsnW>(reinterpret_cast<void*>(GetProcAddress(m, "_vsnwprintf"))) : nullptr;
    }();
    if (!fn) { buf[0] = L'\0'; return 0; }
    va_list ap;
    va_start(ap, fmt);
    const int n = fn(buf, cap, fmt, ap);
    va_end(ap);
    buf[cap - 1] = L'\0';
    return n;
}

} // namespace ht::win
