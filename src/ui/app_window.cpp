#include "app_window.hpp"
#include "../core/app_version.hpp"
#include "../core/win_compat.hpp"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace ht::ui {
namespace {

constexpr UINT kMsgSnapshotReady = WM_APP + 1;
constexpr UINT kMsgTrayIcon = WM_APP + 2;
constexpr UINT kMsgActivateFromCli = WM_APP + 3;
constexpr UINT kMsgSmoothFrame = WM_APP + 4;
constexpr UINT kMsgUpdateStateChanged = WM_APP + 5;
constexpr UINT kTrayIconId = 1001;
constexpr UINT_PTR kAnimTimerId = 1002;
constexpr UINT_PTR kIconProbeTimerId = 1003;
constexpr double kPageAnimDurationMs = 260.0;
constexpr double kPerfAnimDurationMs = 230.0;
constexpr double kRailAnimDurationMs = 240.0;
constexpr UINT kAppIconResId = 101;

constexpr float kTitleBarHeight = 42.0f;
constexpr float kSummaryBarHeight = 30.0f;
constexpr float kRailCompactWidth = 52.0f;
constexpr float kRowHeight = 30.0f;
constexpr float kScrollbarThickness = 10.0f;

constexpr float kDefaultProcPx[9] = {277.0f, 74.0f, 76.0f, 94.0f, 88.0f, 96.0f, 72.0f, 64.0f, 60.0f};
constexpr float kDefaultDetPx[10] = {175.0f, 64.0f, 76.0f, 98.0f, 64.0f, 94.0f, 94.0f, 82.0f, 74.0f, 240.0f};

enum HitKind : int {
    HitNone = 0,
    HitNavPage = 1,
    HitRailToggle = 2,
    HitSearchBox = 3,
    HitSearchClear = 4,
    HitProcViewMode = 5,
    HitRunNewTask = 6,
    HitColumnHeader = 7,
    HitColDivider = 8,
    HitRailSplitter = 9,
    HitPerfSplitter = 10,
    HitProcessRow = 11,
    HitProcGroupChevron = 12,
    HitCategoryHeader = 13,
    HitActionEndTask = 14,
    HitActionRestartExplorer = 15,
    HitActionEndTree = 16,
    HitActionEcoMode = 17,
    HitActionOpenFolder = 18,
    HitActionAffinity = 19,
    HitPerfSelect = 20,
    HitCpuGraphToggle = 21,
    HitGpuEngineDropdown = 22,
    HitHistoryReset = 23,
    HitStartupRow = 24,
    HitStartupToggle = 25,
    HitUserRow = 26,
    HitServiceRow = 27,
    HitServiceStart = 28,
    HitServiceStop = 29,
    HitServiceRestart = 30,
    HitRefreshTab = 31,
    HitOpenServicesMmc = 32,
    HitOpenResMon = 33,
    HitToggleAlwaysOnTop = 34,
    HitToggleMinToTray = 35,
    HitSetThemeId = 36,
    HitSetSpeedMs = 37,
    HitTrimMemory = 38,
    HitCapMin = 39,
    HitCapMax = 40,
    HitCapClose = 41,
    HitSummaryRestore = 42,
    HitSummarySwitchMode = 43,
    HitPerfPaneArea = 44,
    HitVScrollThumb = 45,
    HitHScrollThumb = 46,
    HitToggleAnimations = 47,
    HitToggleReplaceTaskMgr = 48,
    HitSetLang = 49,
    HitRelaunchAdmin = 50,
    HitTabColHeader = 51,
    HitUserChevron = 52,
    HitToggleExpandGroups = 53,
    HitHotkeyBind = 54,
    HitHotkeyReset = 55,
    HitSetStartPage = 56,
    HitToggleSmoothGraphs = 57,
    HitCapPin = 58,
    HitToggleAutoUpdate = 59,
    HitCheckUpdateNow = 60,
    HitApplyUpdateNow = 61,
    HitDismissNetBanner = 63,
    HitHideNetBannerForever = 64,
    HitOpenAdminSettings = 66,
    HitSetPermAdminMode = 67,
    HitToggleShowAdminBanner = 68,
    HitSettingsSection,
    HitRoutesExpand,
    HitRoute,
    HitMetric,
    HitToggleSmoothScroll,
};

enum ContextMenuId : UINT {
    CmdEndTask = 40001,
    CmdEndTree = 40002,
    CmdRestartExplorer = 40003,
    CmdEcoToggle = 40004,
    CmdSuspend = 40005,
    CmdResume = 40006,
    CmdGoToDetails = 40007,
    CmdSetAffinity = 40008,
    CmdOpenFolder = 40009,
    CmdSearchOnline = 40010,
    CmdProperties = 40011,
    CmdCopyPid = 40012,
    CmdPrioRealtime = 40013,
    CmdPrioHigh = 40014,
    CmdPrioAboveNormal = 40015,
    CmdPrioNormal = 40016,
    CmdPrioBelowNormal = 40017,
    CmdPrioIdle = 40018,
    CmdExpandAllGroups = 40019,
    CmdSvcStart = 40020,
    CmdSvcStop = 40021,
    CmdSvcRestart = 40022,
    CmdSvcGoToDetails = 40023,
    CmdCollapseAllGroups = 40024,
    CmdToggleDefaultExpand = 40025,
    CmdTrayRestore = 40030,
    CmdTrayExit = 40031,
    CmdPerfSummaryOverview = 40040,
    CmdPerfSummaryGraph = 40041,
    CmdPerfExitSummary = 40042,
    CmdPerfToggleCpuGrid = 40043,
    CmdPerfCopySummary = 40044,
    CmdColProcBase = 40100, // 40100..40108
    CmdColDetBase = 40120,  // 40120..40129
    CmdColResetProc = 40140,
    CmdColResetDet = 40141,
    CmdValMemValue = 40150,
    CmdValMemPct = 40151,
    CmdValDiskValue = 40152,
    CmdValDiskPct = 40153,
    CmdValNetValue = 40154,
    CmdValNetPct = 40155,
    CmdGpuEngineBase = 40200, // 40200..40249
};

struct ScaleResult {
    float ceiling;
    const wchar_t* label;
};

ScaleResult auto_scale_disk_bps(
    const core::RingBuffer<float, core::kHistoryCapacity>& r,
    const core::RingBuffer<float, core::kHistoryCapacity>& w) noexcept {
    float peak = 0.0f;
    for (size_t i = 0; i < r.size(); ++i) peak = std::max(peak, r.at(i));
    for (size_t i = 0; i < w.size(); ++i) peak = std::max(peak, w.at(i));

    constexpr float kKB = 1024.0f;
    constexpr float kMB = 1024.0f * 1024.0f;
    constexpr float kGB = 1024.0f * 1024.0f * 1024.0f;
    static constexpr ScaleResult kTiers[] = {
        {100.0f * kKB, L"100 KB/s"},
        {500.0f * kKB, L"500 KB/s"},
        {1.0f * kMB, L"1 MB/s"},
        {5.0f * kMB, L"5 MB/s"},
        {10.0f * kMB, L"10 MB/s"},
        {50.0f * kMB, L"50 MB/s"},
        {100.0f * kMB, L"100 MB/s"},
        {500.0f * kMB, L"500 MB/s"},
        {1.0f * kGB, L"1 GB/s"},
        {5.0f * kGB, L"5 GB/s"},
    };
    const float needed = peak * 1.15f;
    for (const auto& tier : kTiers) {
        if (needed <= tier.ceiling) return tier;
    }
    return kTiers[std::size(kTiers) - 1];
}

ScaleResult auto_scale_net_bps(
    const core::RingBuffer<float, core::kHistoryCapacity>& rx,
    const core::RingBuffer<float, core::kHistoryCapacity>& tx) noexcept {
    float peak = 0.0f;
    for (size_t i = 0; i < rx.size(); ++i) peak = std::max(peak, rx.at(i));
    for (size_t i = 0; i < tx.size(); ++i) peak = std::max(peak, tx.at(i));

    constexpr float kKbps = 1000.0f;
    constexpr float kMbps = 1'000'000.0f;
    constexpr float kGbps = 1'000'000'000.0f;
    static constexpr ScaleResult kTiers[] = {
        {100.0f * kKbps, L"100 Kbps"},
        {500.0f * kKbps, L"500 Kbps"},
        {1.0f * kMbps, L"1 Mbps"},
        {5.0f * kMbps, L"5 Mbps"},
        {10.0f * kMbps, L"10 Mbps"},
        {50.0f * kMbps, L"50 Mbps"},
        {100.0f * kMbps, L"100 Mbps"},
        {500.0f * kMbps, L"500 Mbps"},
        {1.0f * kGbps, L"1 Gbps"},
        {2.5f * kGbps, L"2.5 Gbps"},
        {10.0f * kGbps, L"10 Gbps"},
    };
    const float needed = peak * 1.15f;
    for (const auto& tier : kTiers) {
        if (needed <= tier.ceiling) return tier;
    }
    return kTiers[std::size(kTiers) - 1];
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c |= 0x20;
    return out;
}

bool icontains(const std::string& haystack, const std::string& needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        size_t j = 0;
        for (; j < needle.size(); ++j) {
            unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            unsigned char b = static_cast<unsigned char>(needle[j]);
            if (a >= 'A' && a <= 'Z') a |= 0x20;
            if (b >= 'A' && b <= 'Z') b |= 0x20;
            if (a != b) break;
        }
        if (j == needle.size()) return true;
    }
    return false;
}

theme::Color win11_cell_heat(float ratio, const theme::SemanticTheme& t) noexcept {
    const float r = std::clamp(ratio, 0.0f, 1.0f);
    if (r < 0.02f) return theme::Color{0, 0, 0, 0};
    if (r >= 0.50f) {
        return t.is_dark ? theme::Color{0.82f, 0.36f, 0.14f, 0.42f} : theme::Color{0.96f, 0.58f, 0.20f, 0.42f};
    }
    if (r >= 0.15f) {
        return t.is_dark ? theme::Color{0.78f, 0.52f, 0.14f, 0.28f} : theme::Color{0.98f, 0.76f, 0.28f, 0.34f};
    }
    return t.is_dark ? theme::Color{0.74f, 0.58f, 0.18f, 0.14f} : theme::Color{0.99f, 0.88f, 0.45f, 0.24f};
}

void format_mbps(uint64_t bps, char* buf, size_t n) noexcept {
    const double mbps = static_cast<double>(bps) * 8.0 / 1'000'000.0;
    if (mbps >= 1000.0) {
        const double gbps = mbps / 1000.0;
        if (gbps >= 100.0) ht::win::fmt_a(buf, n, "%.0f Gbps", gbps);
        else if (gbps >= 10.0) ht::win::fmt_a(buf, n, "%.1f Gbps", gbps);
        else ht::win::fmt_a(buf, n, "%.2f Gbps", gbps);
    } else if (mbps >= 100.0) ht::win::fmt_a(buf, n, "%.0f Mbps", mbps);
    else if (mbps >= 1.0) ht::win::fmt_a(buf, n, "%.1f Mbps", mbps);
    else {
        const double kbps = static_cast<double>(bps) * 8.0 / 1000.0;
        if (kbps >= 10.0) ht::win::fmt_a(buf, n, "%.0f Kbps", kbps);
        else if (bps > 0) ht::win::fmt_a(buf, n, "%.1f Kbps", std::max(0.1, kbps));
        else ht::win::fmt_a(buf, n, "0 Mbps");
    }
}

void format_cache_kb(uint64_t bytes, char* buf, size_t n) noexcept {
    if (bytes >= 1024ULL * 1024ULL) {
        ht::win::fmt_a(buf, n, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        ht::win::fmt_a(buf, n, "%I64u KB", static_cast<unsigned long long>(bytes / 1024ULL));
    } else {
        ht::win::fmt_a(buf, n, "—");
    }
}

bool copy_text_to_clipboard(HWND hwnd, const std::string& text) {
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, nullptr, 0);
    if (count <= 0 || !OpenClipboard(hwnd)) return false;
    bool ok = false;
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, size_t(count) * sizeof(wchar_t));
    if (hmem) {
        void* dst = GlobalLock(hmem);
        if (dst) {
            const int copied = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1,
                                                   static_cast<wchar_t*>(dst), count);
            GlobalUnlock(hmem);
            ok = copied == count && EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, hmem);
            if (!ok) GlobalFree(hmem);
        } else {
            GlobalFree(hmem);
        }
    }
    CloseClipboard();
    return ok;
}

static void sync_gpu_info_dynamic(core::GpuInfo& dst, const core::GpuInfo& src) {
    dst.available = src.available;
    dst.gpu_index = src.gpu_index;
    dst.luid = src.luid;
    dst.dedicated_used_bytes = src.dedicated_used_bytes;
    dst.shared_used_bytes = src.shared_used_bytes;
    dst.util_overall = src.util_overall;
    dst.util_3d = src.util_3d;
    dst.util_copy = src.util_copy;
    dst.util_video_decode = src.util_video_decode;
    dst.util_video_proc = src.util_video_proc;
    dst.mem_usage_percent = src.mem_usage_percent;
    dst.util_history = src.util_history;
    dst.eng_3d_history = src.eng_3d_history;
    dst.eng_copy_history = src.eng_copy_history;
    dst.eng_decode_history = src.eng_decode_history;
    dst.eng_proc_history = src.eng_proc_history;
    dst.mem_history = src.mem_history;
    if (dst.engines.size() == src.engines.size()) {
        for (size_t i = 0; i < src.engines.size(); ++i) {
            dst.engines[i].util_percent = src.engines[i].util_percent;
            dst.engines[i].history = src.engines[i].history;
        }
    } else {
        dst.engines = src.engines;
    }
}

void sync_hw_dynamic_fields(core::HardwareSpecs& dst, const core::HardwareSpecs& src) {
    dst.cpu.current_mhz = src.cpu.current_mhz;
    if (dst.cpu.socket_list.size() == src.cpu.socket_list.size()) {
        for (size_t i = 0; i < src.cpu.socket_list.size(); ++i) {
            dst.cpu.socket_list[i].current_mhz = src.cpu.socket_list[i].current_mhz;
            dst.cpu.socket_list[i].util_percent = src.cpu.socket_list[i].util_percent;
            dst.cpu.socket_list[i].kernel_percent = src.cpu.socket_list[i].kernel_percent;
            dst.cpu.socket_list[i].util_history = src.cpu.socket_list[i].util_history;
            dst.cpu.socket_list[i].kernel_history = src.cpu.socket_list[i].kernel_history;
        }
    } else {
        dst.cpu.socket_list = src.cpu.socket_list;
    }

    if (dst.disks.size() == src.disks.size()) {
        for (size_t i = 0; i < src.disks.size(); ++i) {
            dst.disks[i].disk_index = src.disks[i].disk_index;
            dst.disks[i].drive_letters = src.disks[i].drive_letters;
            dst.disks[i].active_percent = src.disks[i].active_percent;
            dst.disks[i].avg_response_ms = src.disks[i].avg_response_ms;
            dst.disks[i].read_bps = src.disks[i].read_bps;
            dst.disks[i].write_bps = src.disks[i].write_bps;
            dst.disks[i].has_ioctl_rates = src.disks[i].has_ioctl_rates;
            dst.disks[i].volumes = src.disks[i].volumes;
            dst.disks[i].active_history = src.disks[i].active_history;
            dst.disks[i].read_bps_history = src.disks[i].read_bps_history;
            dst.disks[i].write_bps_history = src.disks[i].write_bps_history;
        }
    } else {
        dst.disks = src.disks;
    }

    if (dst.nics.size() == src.nics.size()) {
        for (size_t i = 0; i < src.nics.size(); ++i) {
            dst.nics[i].luid_value = src.nics[i].luid_value;
            dst.nics[i].name = src.nics[i].name;
            dst.nics[i].alias = src.nics[i].alias;
            dst.nics[i].type_label = src.nics[i].type_label;
            dst.nics[i].ssid = src.nics[i].ssid;
            dst.nics[i].ipv4 = src.nics[i].ipv4;
            dst.nics[i].ipv6 = src.nics[i].ipv6;
            dst.nics[i].link_speed_bps = src.nics[i].link_speed_bps;
            dst.nics[i].total_rx_bytes = src.nics[i].total_rx_bytes;
            dst.nics[i].total_tx_bytes = src.nics[i].total_tx_bytes;
            dst.nics[i].rx_bps = src.nics[i].rx_bps;
            dst.nics[i].tx_bps = src.nics[i].tx_bps;
            dst.nics[i].rx_bits_history = src.nics[i].rx_bits_history;
            dst.nics[i].tx_bits_history = src.nics[i].tx_bits_history;
        }
    } else {
        dst.nics = src.nics;
    }

    if (dst.gpus.size() == src.gpus.size()) {
        for (size_t i = 0; i < src.gpus.size(); ++i) {
            sync_gpu_info_dynamic(dst.gpus[i], src.gpus[i]);
        }
    } else {
        dst.gpus = src.gpus;
    }

    dst.net.name = src.net.name;
    dst.net.alias = src.net.alias;
    dst.net.type_label = src.net.type_label;
    dst.net.ssid = src.net.ssid;
    dst.net.ipv4 = src.net.ipv4;
    dst.net.ipv6 = src.net.ipv6;
    dst.net.link_speed_bps = src.net.link_speed_bps;
    dst.net.total_rx_bytes = src.net.total_rx_bytes;
    dst.net.total_tx_bytes = src.net.total_tx_bytes;
    dst.net.rx_bps = src.net.rx_bps;
    dst.net.tx_bps = src.net.tx_bps;
    dst.volumes = src.volumes;

    sync_gpu_info_dynamic(dst.gpu, src.gpu);
    dst.gpu_pid_util = src.gpu_pid_util;
    dst.net_pid_bps = src.net_pid_bps;
    dst.net_pid_conns = src.net_pid_conns;
    dst.disk_pid_bps = src.disk_pid_bps;
    dst.pid_net_etw_active = src.pid_net_etw_active;
    dst.pid_disk_etw_active = src.pid_disk_etw_active;
    dst.pid_net_requires_admin = src.pid_net_requires_admin;
    dst.gpu_d3dkmt_active = src.gpu_d3dkmt_active;

    dst.npu.util_percent = src.npu.util_percent;
    dst.npu.shared_used_bytes = src.npu.shared_used_bytes;
    dst.npu.util_history = src.npu.util_history;
    dst.npu.mem_history = src.npu.mem_history;

    dst.disk_hw.disk_index = src.disk_hw.disk_index;
    dst.disk_hw.drive_letters = src.disk_hw.drive_letters;
    dst.disk_hw.active_percent = src.disk_hw.active_percent;
    dst.disk_hw.avg_response_ms = src.disk_hw.avg_response_ms;
    dst.disk_hw.read_bps = src.disk_hw.read_bps;
    dst.disk_hw.write_bps = src.disk_hw.write_bps;
    dst.disk_hw.has_ioctl_rates = src.disk_hw.has_ioctl_rates;
    dst.disk_active_history = src.disk_active_history;
    dst.disk_read_bps_history = src.disk_read_bps_history;
    dst.disk_write_bps_history = src.disk_write_bps_history;
    dst.net_rx_bps_history = src.net_rx_bps_history;
    dst.net_tx_bps_history = src.net_tx_bps_history;
    dst.core_histories = src.core_histories;
}

} // namespace

AppWindow::AppWindow() {
    hits_.reserve(384);
    grouped_rows_.reserve(512);
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    anim_qpc_freq_ms_ = freq.QuadPart > 0 ? (static_cast<double>(freq.QuadPart) / 1000.0) : 1.0;

    // Load persisted preferences (0 = Auto follow system language)
    const uint32_t saved_lang = i18n::load_pref_u32(L"Language", 0u);
    lang_choice_ = (saved_lang < static_cast<uint32_t>(i18n::LangChoice::Count))
                       ? static_cast<i18n::LangChoice>(saved_lang)
                       : i18n::LangChoice::Auto;
    lang_ = i18n::resolve_lang(lang_choice_);
    i18n::set_active_lang(lang_);

    const uint32_t saved_theme = i18n::load_pref_u32(L"Theme", static_cast<uint32_t>(theme::ThemeId::FluentDarkMica));
    if (saved_theme < static_cast<uint32_t>(theme::ThemeId::Count)) {
        theme_id_ = static_cast<theme::ThemeId>(saved_theme);
    }

    const uint32_t saved_start = i18n::load_pref_u32(L"StartPage", static_cast<uint32_t>(NavPage::Processes));
    if (saved_start <= static_cast<uint32_t>(NavPage::Services)) {
        default_start_page_ = static_cast<NavPage>(saved_start);
        page_ = default_start_page_;
        active_page_atomic_.store(static_cast<uint8_t>(page_), std::memory_order_relaxed);
    }

    // Respect Windows OS reduced-motion setting on first launch, overridable by saved preference
    BOOL os_anim = TRUE;
    bool def_anim = true;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &os_anim, 0)) {
        def_anim = (os_anim != FALSE);
    }
    animations_enabled_ = (i18n::load_pref_u32(L"Animations", def_anim ? 1u : 0u) != 0u);
    smooth_graphs_enabled_ = (i18n::load_pref_u32(L"SmoothGraphs", 1u) != 0u);
    smooth_scroll_enabled_ = (i18n::load_pref_u32(L"SmoothScroll", 1u) != 0u);
    always_on_top_ = (i18n::load_pref_u32(L"AlwaysOnTop", 0u) != 0u);
    expand_groups_by_default_ = (i18n::load_pref_u32(L"ExpandGroupsDefault", 0u) != 0u);
    auto_update_enabled_ = (i18n::load_pref_u32(L"AutoUpdate", 1u) != 0u);
    net_admin_banner_dismissed_ = (i18n::load_pref_u32(L"HideNetAdminBanner", 0u) != 0u);
    rail_metric_ = i18n::load_pref_u32(L"RailMetric", 0);
    native_entries_ = core::native_taskmgr_entries();
    load_hotkeys();
    is_admin_ = core::is_current_process_elevated();
    account_elev_kind_ = core::query_account_elevation_kind();
    os_supports_etw_ = ht::win::is_win8_or_later();
    taskmgr_owner_ = core::taskmgr_owner();
    silent_admin_enabled_ = core::is_silent_admin_task_enabled();
    svc_installed_ = core::is_telemetry_service_installed();
    telemetry_svc_enabled_ = svc_installed_ && core::is_telemetry_service_running();
    svc_etw_state_ = core::query_telemetry_service_etw_state();
}

AppWindow::~AppWindow() {
    updater_.stop();
    stop_vsync_thread();
    stop_sampler_thread();
    core::shutdown_hardware_monitors();
    remove_tray_icon();
    if (vsync_wake_event_) {
        CloseHandle(vsync_wake_event_);
        vsync_wake_event_ = nullptr;
    }
    if (wake_event_) {
        CloseHandle(wake_event_);
        wake_event_ = nullptr;
    }
    if (app_icon_big_) DestroyIcon(app_icon_big_);
    if (app_icon_small_) DestroyIcon(app_icon_small_);
}

float AppWindow::current_rail_width() const noexcept {
    if (rail_anim_active_) return rail_anim_cur_w_;
    return rail_collapsed_ ? kRailCompactWidth : rail_width_;
}

RectF AppWindow::perf_right_pane_rect(float w, float h) const noexcept {
    const float rw = current_rail_width();
    const RectF area = make_rect(rw + 12.0f, kTitleBarHeight + 8.0f, w - 12.0f, h - 10.0f);
    const float lw = std::clamp(perf_left_width_, 195.0f, std::min(360.0f, area.width() * 0.42f));
    return make_rect(area.left + lw + 12.0f, area.top, area.right, area.bottom);
}

bool AppWindow::is_pressed(int kind, int param) const noexcept {
    if (pressed_hit_kind_ != kind) return false;
    return (param < 0) || (pressed_hit_param_ == param);
}

float AppWindow::measure_button_w(theme::lucide::IconId icon, const wchar_t* label, float min_w) {
    const float tw = renderer_.measure_text_width(label ? label : L"", FontStyle::SmallBold);
    const float pad = (icon != theme::lucide::IconId::Count) ? 34.0f : 22.0f;
    return std::max(min_w, std::ceil(tw + pad));
}

void AppWindow::draw_action_button(const theme::SemanticTheme& t, RectF r, theme::lucide::IconId icon,
                                   const wchar_t* label, theme::Color icon_col, int hit_kind,
                                   bool enabled, int param, bool accent_fill) {
    const bool hov = enabled && point_in_rect(hover_x_, hover_y_, r);
    const bool prs = enabled && is_pressed(hit_kind, param);

    theme::Color bg = t.surface_elevated;
    theme::Color bd = t.border_subtle;
    if (!enabled) {
        bg = t.surface_card;
    } else if (accent_fill) {
        bg = prs ? theme::blend_over(theme::with_alpha(t.accent, 0.22f), t.surface_card)
                 : (hov ? theme::blend_over(theme::with_alpha(t.accent, 0.18f), t.surface_card)
                        : theme::blend_over(theme::with_alpha(t.accent, 0.13f), t.surface_card));
        bd = theme::blend_over(theme::with_alpha(t.accent, prs ? 0.85f : 0.72f), t.border_subtle);
    } else if (prs) {
        bg = theme::blend_over(theme::with_alpha(t.accent, 0.12f), t.surface_card);
        bd = theme::blend_over(theme::with_alpha(t.accent, 0.60f), t.border_subtle);
    } else if (hov) {
        bg = theme::blend_over(theme::with_alpha(t.text_primary, 0.06f), t.surface_elevated);
        bd = theme::blend_over(theme::with_alpha(t.accent, 0.38f), t.border_subtle);
    }

    const RectF draw_r = prs ? make_rect(r.left, r.top + 0.7f, r.right, r.bottom + 0.7f) : r;
    renderer_.fill_rounded_rect(draw_r, 6.0f, bg);
    renderer_.stroke_rounded_rect(draw_r, 6.0f, bd, prs ? 1.25f : 1.0f);

    if (icon != theme::lucide::IconId::Count) {
        const float icy = (draw_r.top + draw_r.bottom) * 0.5f;
        renderer_.draw_icon(icon, make_rect(draw_r.left + 8.0f, icy - 7.0f, draw_r.left + 22.0f, icy + 7.0f),
                            enabled ? icon_col : t.text_muted, 1.75f);
        renderer_.draw_text(label, make_rect(draw_r.left + 24.0f, draw_r.top, draw_r.right - 6.0f, draw_r.bottom),
                            enabled ? (accent_fill ? t.accent : t.text_primary) : t.text_muted,
                            FontStyle::SmallBold, TextAlign::Center);
    } else {
        renderer_.draw_text(label, draw_r,
                            enabled ? (accent_fill ? t.accent : t.text_primary) : t.text_muted,
                            FontStyle::SmallBold, TextAlign::Center);
    }
    if (enabled) add_hit(r, hit_kind, param);
}

bool AppWindow::is_selected_explorer() const noexcept {
    if (selected_pid_ == 0) return false;
    for (const auto& p : snapshot_.processes) {
        if (p.pid == selected_pid_) {
            return core::is_explorer_process_name(p.name);
        }
    }
    return false;
}

void AppWindow::set_language_choice(i18n::LangChoice choice) {
    lang_choice_ = choice;
    lang_ = i18n::resolve_lang(choice);
    i18n::set_active_lang(lang_);
    i18n::save_pref_u32(L"Language", static_cast<uint32_t>(choice));
    if (tray_icon_added_) update_tray_icon(false);
    if (hwnd_) {
        SetWindowTextW(hwnd_, L(i18n::S::AppTitle));
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::set_expand_groups_default(bool expand) {
    expand_groups_by_default_ = expand;
    toggled_proc_groups_.clear();
    i18n::save_pref_u32(L"ExpandGroupsDefault", expand ? 1u : 0u);
    rebuild_grouped_rows();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

bool AppWindow::is_group_expanded(const std::string& key) const noexcept {
    const bool in_set = (toggled_proc_groups_.find(key) != toggled_proc_groups_.end());
    return expand_groups_by_default_ ? !in_set : in_set;
}

void AppWindow::toggle_group_expanded(const std::string& key) {
    if (key.empty()) return;
    if (toggled_proc_groups_.find(key) != toggled_proc_groups_.end()) {
        toggled_proc_groups_.erase(key);
    } else {
        toggled_proc_groups_.insert(key);
    }
    rebuild_grouped_rows();
}

void AppWindow::expand_or_collapse_all_groups(bool expand_all) {
    toggled_proc_groups_.clear();
    if (expand_all != expand_groups_by_default_) {
        for (const auto& p : snapshot_.processes) {
            toggled_proc_groups_.insert(to_lower_ascii(std::string_view(p.name, p.name_len)));
        }
    }
    rebuild_grouped_rows();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::load_hotkeys() {
    static constexpr uint32_t kDefaults[static_cast<size_t>(HotkeyAction::Count)] = {
        VK_SPACE, VK_F5, 'M', 'S', 'V', 'A'
    };
    for (size_t i = 0; i < static_cast<size_t>(HotkeyAction::Count); ++i) {
        wchar_t key_name[24];
        ht::win::fmt_w(key_name, 24, L"Hotkey%u", static_cast<unsigned>(i));
        const uint32_t v = i18n::load_pref_u32(key_name, kDefaults[i]);
        hotkeys_[i] = ((v & 0xFFFFu) != 0) ? v : kDefaults[i];
    }
}

void AppWindow::save_hotkey(HotkeyAction act) {
    const size_t i = static_cast<size_t>(act);
    if (i >= static_cast<size_t>(HotkeyAction::Count)) return;
    wchar_t key_name[24];
    ht::win::fmt_w(key_name, 24, L"Hotkey%u", static_cast<unsigned>(i));
    i18n::save_pref_u32(key_name, hotkeys_[i]);
}

void AppWindow::reset_hotkeys_to_default() {
    static constexpr uint32_t kDefaults[static_cast<size_t>(HotkeyAction::Count)] = {
        VK_SPACE, VK_F5, 'M', 'S', 'V', 'A'
    };
    capturing_hotkey_idx_ = -1;
    for (size_t i = 0; i < static_cast<size_t>(HotkeyAction::Count); ++i) {
        hotkeys_[i] = kDefaults[i];
        save_hotkey(static_cast<HotkeyAction>(i));
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

std::wstring AppWindow::format_hotkey(uint32_t chord) {
    const uint32_t mods = (chord >> 16) & 0x7u;
    const uint32_t vk = chord & 0xFFFFu;
    std::wstring out;
    if (mods & 1u) out += L"Ctrl+";
    if (mods & 2u) out += L"Shift+";
    if (mods & 4u) out += L"Alt+";

    if (vk == VK_SPACE) out += L"Space";
    else if (vk == VK_TAB) out += L"Tab";
    else if (vk == VK_RETURN) out += L"Enter";
    else if (vk == VK_BACK) out += L"Backspace";
    else if (vk == VK_DELETE) out += L"Delete";
    else if (vk == VK_INSERT) out += L"Insert";
    else if (vk == VK_HOME) out += L"Home";
    else if (vk == VK_END) out += L"End";
    else if (vk == VK_PRIOR) out += L"PgUp";
    else if (vk == VK_NEXT) out += L"PgDn";
    else if (vk >= VK_F1 && vk <= VK_F12) {
        wchar_t fb[12];
        ht::win::fmt_w(fb, 12, L"F%u", static_cast<unsigned>(vk - VK_F1 + 1));
        out += fb;
    } else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        out.push_back(static_cast<wchar_t>(vk));
    } else {
        const UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        wchar_t kn[32]{};
        if (sc != 0 && GetKeyNameTextW(static_cast<LONG>(sc << 16), kn, 32) > 0) {
            out += kn;
        } else {
            wchar_t hb[16];
            ht::win::fmt_w(hb, 16, L"VK_%02X", static_cast<unsigned>(vk));
            out += hb;
        }
    }
    return out;
}

void AppWindow::maybe_finish_startup_bench() {
    if (!bench_mode_ || bench_done_) return;
    if (bench_cpu_live_qpc_ == 0 && snapshot_.sequence >= 2) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        bench_cpu_live_qpc_ = now.QuadPart;
    }
    if (bench_first_paint_qpc_ == 0 || !hw_static_synced_ || snapshot_.sequence < 3) return;
    if (icon_probe_timer_running_) return;

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (bench_live_ready_qpc_ == 0) bench_live_ready_qpc_ = now.QuadPart;
    bench_done_ = true;

    const double ttfw = static_cast<double>(bench_window_qpc_ - bench_start_qpc_) / anim_qpc_freq_ms_;
    const double ttfp = static_cast<double>(bench_first_paint_qpc_ - bench_start_qpc_) / anim_qpc_freq_ms_;
    const double cpu_net = bench_cpu_live_qpc_ > 0
                               ? static_cast<double>(bench_cpu_live_qpc_ - bench_start_qpc_) / anim_qpc_freq_ms_
                               : ttfp;
    const double ttli = static_cast<double>(bench_live_ready_qpc_ - bench_start_qpc_) / anim_qpc_freq_ms_;

    // Query self Private Working Set at settled live-ready moment
    uint64_t self_priv_kb = 0;
    const uint32_t self_pid = GetCurrentProcessId();
    for (const auto& p : snapshot_.processes) {
        if (p.pid == self_pid) {
            self_priv_kb = p.private_bytes / 1024ULL;
            break;
        }
    }

    char json[448];
    ht::win::fmt_a(json, sizeof(json),
                  "{\"ttfw_ms\":%.2f,\"ttfp_ms\":%.2f,\"cpu_disk_net_live_ms\":%.2f,\"all_hw_gpu_live_ms\":%.2f,\"first_frame_us\":%.1f,\"procs\":%u,\"self_priv_kb\":%I64u}\n",
                  ttfw, ttfp, cpu_net, ttli, renderer_.last_frame_us(), static_cast<unsigned>(snapshot_.processes.size()),
                  static_cast<unsigned long long>(self_priv_kb));
    HANDLE hf = CreateFileW(bench_out_path_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD wr = 0;
        WriteFile(hf, json, static_cast<DWORD>(std::strlen(json)), &wr, nullptr);
        CloseHandle(hf);
    }
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void AppWindow::schedule_icon_probe_followup() {
    if (!hwnd_ || icon_probe_timer_running_) return;
    icon_probe_timer_running_ = true;
    SetTimer(hwnd_, kIconProbeTimerId, 16, nullptr);
}

void AppWindow::resolve_row_identity(const std::string& key_lower, uint32_t pid, const std::string& fallback_name,
                                     const std::string& window_title, bool prefer_window_title,
                                     int& probe_budget, bool& more_pending, HICON& out_icon, std::string& out_label) {
    out_icon = nullptr;
    const core::AppIdentity* id = id_cache_.find(key_lower);
    if (!id && (pid > 4 || !fallback_name.empty())) {
        if (probe_budget > 0) {
            --probe_budget;
            const int icon_px = std::max(16, static_cast<int>(std::lround(16.0f * renderer_.dpi_scale())));
            id = &id_cache_.probe_pid(key_lower, pid, fallback_name.c_str(), icon_px);
        } else {
            more_pending = true;
        }
    }

    if (id) {
        out_icon = id->icon;
    }

    // Friendly name FIRST (100% consistent with Windows 11 Task Manager across all 4 languages):
    //   1. Canonical Windows OS/PPL localized process names (e.g. dwm.exe -> 桌面窗口管理器 / Desktop Window Manager)
    //   2. Visible window title when preferred on single-window App
    //   3. MUI-localized FileDescription from GetFileVersionInfoExW(FILE_VER_GET_LOCALISED)
    //   4. Window title fallback -> raw image name
    if (const char* canon = i18n::system_process_friendly_name(lang_, key_lower)) {
        out_label = canon;
    } else if (prefer_window_title && !window_title.empty()) {
        out_label = window_title;
    } else if (id && !id->friendly_name.empty()) {
        out_label = id->friendly_name;
    } else if (!window_title.empty()) {
        out_label = window_title;
    } else {
        out_label = fallback_name;
    }
}

bool AppWindow::create(HINSTANCE instance, int show_cmd, int initial_tab) {
    instance_ = instance;
    if (initial_tab >= 0 && initial_tab <= static_cast<int>(NavPage::Settings)) {
        page_ = static_cast<NavPage>(initial_tab);
        active_page_atomic_.store(static_cast<uint8_t>(page_), std::memory_order_relaxed);
    }

    // Load our custom branded multi-resolution ICO from embedded resource 101
    app_icon_big_ = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(kAppIconResId), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    app_icon_small_ = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(kAppIconResId), IMAGE_ICON, 24, 24, LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &AppWindow::wnd_proc_thunk;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hIcon = app_icon_big_ ? app_icon_big_ : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hIconSm = app_icon_small_ ? app_icon_small_ : wc.hIcon;
    wc.lpszClassName = L"HyperTaskMainWindow";
    if (!RegisterClassExW(&wc)) return false;

    const UINT sys_dpi = ht::win::get_dpi_for_system();
    const float init_scale = sys_dpi > 0 ? (static_cast<float>(sys_dpi) / 96.0f) : 1.0f;
    const int screen_w = GetSystemMetrics(SM_CXSCREEN);
    const int screen_h = GetSystemMetrics(SM_CYSCREEN);
    const int init_w = std::min(static_cast<int>(1220.0f * init_scale), screen_w - 80);
    const int init_h = std::min(static_cast<int>(760.0f * init_scale), screen_h - 100);
    const int pos_x = std::max(20, (screen_w - init_w) / 2);
    const int pos_y = std::max(20, (screen_h - init_h) / 2);

    hwnd_ = CreateWindowExW(
        0,
        wc.lpszClassName,
        L(i18n::S::AppTitle),
        WS_OVERLAPPEDWINDOW,
        pos_x, pos_y, init_w, init_h,
        nullptr, nullptr, instance, this);

    if (!hwnd_) return false;

    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    if (!renderer_.init(hwnd_)) return false;
    theme::apply_window_backdrop(hwnd_, theme::get_theme(theme_id_));

    // Ultra-fast cold startup (< 25 ms to first visible frame, 100% preserving native Win11 DWM pop-in animation!):
    //   - Populate ONLY 1 fast Class 5 NtEngine snapshot (~3 ms) + visible app window tags (~1 ms)
    //   - Heavy hardware specs (SMBIOS, Disk IOCTL, Wi-Fi SSID wlanapi, GPU/NPU Registry, PDH) run async off UI thread!
    hw_specs_.cpu.logical_cores = engine_.logical_cores();
    hw_specs_.cpu.physical_cores = std::max(1u, hw_specs_.cpu.logical_cores / 2u);
    engine_.sample(snapshot_);
    meta_cache_.refresh_visible_windows();
    last_win_enum_tick_ = GetTickCount64();

    back_snapshot_ = snapshot_;
    back_hw_specs_ = hw_specs_;
    rebuild_model();
    if (page_ == NavPage::AppHistory) {
        app_history_.update(snapshot_);
        filtered_history_idx_.clear();
        for (size_t i = 0; i < app_history_.entries().size(); ++i) filtered_history_idx_.push_back(i);
        sort_history_indices();
    } else if (page_ == NavPage::Startup) {
        refresh_startup_list();
    } else if (page_ == NavPage::Users) {
        refresh_users_list();
    } else if (page_ == NavPage::Services) {
        refresh_services_list();
    }

    // Launch background telemetry & async hardware probe BEFORE showing window, then pop in immediately!
    start_sampler_thread();

    ShowWindow(hwnd_, show_cmd);
    if (always_on_top_) {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    // Allow non-elevated single-instance launches to wake/activate an elevated tray window across UIPI!
    if (is_admin_) {
        using FnChangeMsgFilterEx = BOOL(WINAPI*)(HWND, UINT, DWORD, PCHANGEFILTERSTRUCT);
        if (HMODULE u32 = GetModuleHandleW(L"user32.dll")) {
            auto fn = reinterpret_cast<FnChangeMsgFilterEx>(
                reinterpret_cast<void*>(GetProcAddress(u32, "ChangeWindowMessageFilterEx")));
            if (fn) fn(hwnd_, kMsgActivateFromCli, MSGFLT_ALLOW, nullptr);
        }
    }
    update_smooth_graph_pacer();
    if (bench_mode_ && bench_window_qpc_ == 0) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        bench_window_qpc_ = now.QuadPart;
    }
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);

    // Silent background auto-update check (delayed 4s so cold startup has 0% overhead)
    updater_.attach_window(hwnd_, kMsgUpdateStateChanged);
    updater_.refresh_staged_state();
    if (auto_update_enabled_ && !bench_mode_) {
        updater_.start_check(false, 4000);
    }
    return true;
}

int AppWindow::run_message_loop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

static void set_window_ime_enabled(HWND hwnd, bool enabled) noexcept {
    if (!hwnd) return;
    using FnImmAssocEx = BOOL(WINAPI*)(HWND, void*, DWORD);
    static FnImmAssocEx p_assoc = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE m = GetModuleHandleW(L"imm32.dll");
        if (!m) m = LoadLibraryW(L"imm32.dll");
        if (m) {
            p_assoc = reinterpret_cast<FnImmAssocEx>(reinterpret_cast<void*>(GetProcAddress(m, "ImmAssociateContextEx")));
        }
    }
    if (p_assoc) {
        // IACE_DEFAULT = 0x0010 restores default IME context; 0 detaches IME context cleanly
        p_assoc(hwnd, nullptr, enabled ? 0x0010u : 0u);
    }
}

void AppWindow::set_search_focused(bool focused) noexcept {
    search_focused_ = focused;
    if (hwnd_ && ime_associated_ != focused) {
        set_window_ime_enabled(hwnd_, focused);
        ime_associated_ = focused;
    }
}

LRESULT CALLBACK AppWindow::wnd_proc_thunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AppWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<AppWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
        // Detach IME context until search box is actually focused (prevents 3rd-party IME DLL bloat on idle startup!)
        set_window_ime_enabled(hwnd, false);
        self->ime_associated_ = false;
    } else {
        self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handle_message(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT AppWindow::handle_nchittest(POINT screen_pt) const {
    RECT wr{};
    GetWindowRect(hwnd_, &wr);
    const bool maximized = IsZoomed(hwnd_) != FALSE;
    const float scale = renderer_.dpi_scale();
    const int border = std::max(5, static_cast<int>(std::lround(6.0f * scale)));

    if (!maximized) {
        const bool on_l = (screen_pt.x < wr.left + border);
        const bool on_r = (screen_pt.x >= wr.right - border);
        const bool on_t = (screen_pt.y < wr.top + border);
        const bool on_b = (screen_pt.y >= wr.bottom - border);

        if (on_t && on_l) return HTTOPLEFT;
        if (on_t && on_r) return HTTOPRIGHT;
        if (on_b && on_l) return HTBOTTOMLEFT;
        if (on_b && on_r) return HTBOTTOMRIGHT;
        if (on_l) return HTLEFT;
        if (on_r) return HTRIGHT;
        if (on_t) return HTTOP;
        if (on_b) return HTBOTTOM;
    }

    POINT cpt = screen_pt;
    ScreenToClient(hwnd_, &cpt);
    const float dx = static_cast<float>(cpt.x) / scale;
    const float dy = static_cast<float>(cpt.y) / scale;

    const bool in_summary = (summary_mode_ != SummaryMode::None);
    const float tb_h = in_summary ? kSummaryBarHeight : kTitleBarHeight;
    if (dy >= 0.0f && dy < tb_h) {
        if (point_in_rect(dx, dy, cap_close_rect_) ||
            point_in_rect(dx, dy, cap_max_rect_) ||
            point_in_rect(dx, dy, cap_min_rect_) ||
            point_in_rect(dx, dy, cap_pin_rect_)) {
            return HTCLIENT;
        }
        if (in_summary) {
            if (point_in_rect(dx, dy, summary_btn1_rect_) || point_in_rect(dx, dy, summary_btn2_rect_)) {
                return HTCLIENT;
            }
            return HTCAPTION;
        }
        if (point_in_rect(dx, dy, search_rect_)) return HTCLIENT;
        return HTCAPTION;
    }

    return HTCLIENT;
}

LRESULT AppWindow::handle_message(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCALCSIZE: {
            if (wp == TRUE) {
                auto* ncc = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                if (IsZoomed(hwnd_)) {
                    const UINT dpi = ht::win::get_dpi_for_window(hwnd_);
                    const int pad = ht::win::get_system_metrics_for_dpi(SM_CXPADDEDBORDER, dpi);
                    const int fx = ht::win::get_system_metrics_for_dpi(SM_CXFRAME, dpi) + pad;
                    const int fy = ht::win::get_system_metrics_for_dpi(SM_CYFRAME, dpi) + pad;
                    ncc->rgrc[0].left += fx;
                    ncc->rgrc[0].top += fy;
                    ncc->rgrc[0].right -= fx;
                    ncc->rgrc[0].bottom -= fy;
                }
                return 0;
            }
            return 0;
        }

        case WM_NCHITTEST: {
            const POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            return handle_nchittest(pt);
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            const float s = renderer_.dpi_scale();
            if (summary_mode_ != SummaryMode::None) {
                mmi->ptMinTrackSize.x = static_cast<LONG>(260.0f * s);
                mmi->ptMinTrackSize.y = static_cast<LONG>(210.0f * s);
            } else {
                mmi->ptMinTrackSize.x = static_cast<LONG>(680.0f * s);
                mmi->ptMinTrackSize.y = static_cast<LONG>(480.0f * s);
            }
            return 0;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lp) == HTCLIENT) {
                if (drag_kind_ == DragKind::RailSplitter || drag_kind_ == DragKind::PerfSplitter ||
                    drag_kind_ == DragKind::ProcColResize || drag_kind_ == DragKind::DetColResize ||
                    hover_resize_cursor_) {
                    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32644))); // IDC_SIZEWE
                    return TRUE;
                }
                if (hover_ibeam_cursor_) {
                    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32513))); // IDC_IBEAM
                    return TRUE;
                }
                if (hover_hand_cursor_) {
                    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); // IDC_HAND
                    return TRUE;
                }
            }
            return DefWindowProcW(hwnd_, msg, wp, lp);
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_SIZE: {
            finish_page_transition();
            if (wp == SIZE_MINIMIZED) {
                window_minimized_.store(true, std::memory_order_relaxed);
                update_smooth_graph_pacer();
                // Free full-screen DDB backbuffer while minimized -> drops minimized RAM to OS floor!
                renderer_.discard_device_resources();
                if (minimize_to_tray_) {
                    update_tray_icon(true);
                    ShowWindow(hwnd_, SW_HIDE);
                }
                core::NtEngine::trim_self_working_set();
                return 0;
            }
            const bool was_minimized = window_minimized_.exchange(false, std::memory_order_relaxed);
            if (was_minimized) {
                last_sample_qpc_ = 0;
                trigger_immediate_sample();
            }
            update_smooth_graph_pacer();
            const uint32_t w = LOWORD(lp);
            const uint32_t h = HIWORD(lp);
            if (w > 0 && h > 0) {
                renderer_.resize(w, h);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_DPICHANGED: {
            finish_page_transition();
            const auto* suggested = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            renderer_.resize(static_cast<uint32_t>(rc.right - rc.left), static_cast<uint32_t>(rc.bottom - rc.top));
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_TIMER:
            if (wp == kIconProbeTimerId) {
                KillTimer(hwnd_, kIconProbeTimerId);
                icon_probe_timer_running_ = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (wp == kAnimTimerId) {
                advance_ui_animations();
                update_anim_timer();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case kMsgSnapshotReady:
            on_snapshot_ready();
            return 0;

        case kMsgSmoothFrame:
            on_smooth_frame();
            return 0;

        case kMsgUpdateStateChanged: {
            const auto st = updater_.status();
            if ((st.state == core::UpdateState::ReadyToApply || st.state == core::UpdateState::ReadyNeedsAdmin) &&
                !st.target_version.empty() && !update_ready_toasted_) {
                update_ready_toasted_ = true;
                char tbuf[192];
                ht::win::fmt_a(tbuf, sizeof(tbuf), i18n::tr_utf8(lang_, st.state == core::UpdateState::ReadyNeedsAdmin ? i18n::S::UpdateStatusReadyAdminFmt : i18n::S::UpdateStatusReadyFmt), st.target_version.c_str());
                show_toast(tbuf);
            } else if (page_ == NavPage::Settings) {
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case kMsgActivateFromCli: {
            restore_from_tray();
            const int tab = static_cast<int>(wp);
            if (tab >= 0 && tab <= static_cast<int>(NavPage::Settings)) {
                switch_page(static_cast<NavPage>(tab), false);
            }
            return 0;
        }

        case kMsgTrayIcon:
            if (lp == WM_LBUTTONDBLCLK || lp == WM_LBUTTONUP) {
                restore_from_tray();
            } else if (lp == WM_RBUTTONUP) {
                HMENU m = CreatePopupMenu();
                AppendMenuW(m, MF_STRING, CmdTrayRestore, L(i18n::S::TrayOpen));
                AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(m, MF_STRING, CmdTrayExit, L(i18n::S::TrayExit));
                POINT pt{};
                GetCursorPos(&pt);
                SetForegroundWindow(hwnd_);
                TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_, nullptr);
                DestroyMenu(m);
            }
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd_, &ps);
            const bool want_gpu_now = smooth_graphs_enabled_ && !anim_active_ && !rail_anim_active_ &&
                                      (page_ == NavPage::Performance || summary_mode_ != SummaryMode::None);
            if (renderer_.would_use_gpu_present(want_gpu_now)) {
                // Release GDI window redirection lock BEFORE Direct2D EndDraw() to prevent DWM contention!
                EndPaint(hwnd_, &ps);
                on_paint(nullptr, false);
            } else {
                on_paint(hdc, false);
                EndPaint(hwnd_, &ps);
            }
            return 0;
        }

        case WM_PRINTCLIENT:
            on_paint(reinterpret_cast<HDC>(wp), true);
            return 0;

        case WM_MOUSEMOVE: {
            const float s = renderer_.dpi_scale();
            on_mouse_move(static_cast<float>(GET_X_LPARAM(lp)) / s, static_cast<float>(GET_Y_LPARAM(lp)) / s);
            return 0;
        }

        case WM_LBUTTONDOWN: {
            const float s = renderer_.dpi_scale();
            on_left_down(static_cast<float>(GET_X_LPARAM(lp)) / s, static_cast<float>(GET_Y_LPARAM(lp)) / s, false);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            const float s = renderer_.dpi_scale();
            on_left_down(static_cast<float>(GET_X_LPARAM(lp)) / s, static_cast<float>(GET_Y_LPARAM(lp)) / s, true);
            return 0;
        }

        case WM_LBUTTONUP:
            on_left_up();
            return 0;

        case WM_CAPTURECHANGED:
            drag_kind_ = DragKind::None;
            if (pressed_hit_kind_ != 0) {
                pressed_hit_kind_ = 0;
                pressed_hit_param_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_RBUTTONDOWN: {
            const float s = renderer_.dpi_scale();
            on_right_down(static_cast<float>(GET_X_LPARAM(lp)) / s, static_cast<float>(GET_Y_LPARAM(lp)) / s);
            return 0;
        }

        case WM_MOUSEWHEEL:
            on_mouse_wheel(GET_WHEEL_DELTA_WPARAM(wp), (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) != 0);
            return 0;

        case 0x020E: // WM_MOUSEHWHEEL
            on_mouse_wheel(-GET_WHEEL_DELTA_WPARAM(wp), true);
            return 0;

        case WM_KEYDOWN:
            on_key_down(wp);
            return 0;

        case WM_CHAR:
            on_char(static_cast<wchar_t>(wp));
            return 0;

        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
                resume_reset_requested_.store(true, std::memory_order_release);
                last_sample_qpc_ = 0;
                trigger_immediate_sample();
            }
            return TRUE;

        case WM_COMMAND:
            on_command(LOWORD(wp));
            return 0;

        case WM_DESTROY:
            if (icon_probe_timer_running_) {
                KillTimer(hwnd_, kIconProbeTimerId);
                icon_probe_timer_running_ = false;
            }
            finish_page_transition();
            updater_.stop();
            stop_vsync_thread();
            stop_sampler_thread();
            core::shutdown_hardware_monitors();
            remove_tray_icon();
            id_cache_.clear();
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

void AppWindow::set_always_on_top(bool on) {
    always_on_top_ = on;
    i18n::save_pref_u32(L"AlwaysOnTop", on ? 1u : 0u);
    if (hwnd_) {
        SetWindowPos(hwnd_, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    }
}

static BOOL lazy_shell_notify_icon(DWORD msg, NOTIFYICONDATAW* nid) {
    using FnNotifyW = BOOL(WINAPI*)(DWORD, PNOTIFYICONDATAW);
    static FnNotifyW fn = nullptr;
    if (!fn) {
        HMODULE sh = LoadLibraryW(L"shell32.dll");
        if (sh) fn = reinterpret_cast<FnNotifyW>(reinterpret_cast<void*>(GetProcAddress(sh, "Shell_NotifyIconW")));
    }
    return fn ? fn(msg, nid) : FALSE;
}

void AppWindow::update_tray_icon(bool add_or_modify) {
    if (!hwnd_) return;
    const int cpu_i = static_cast<int>(std::lround(snapshot_.sys.total_cpu_percent));
    const int mem_i = static_cast<int>(std::lround(snapshot_.sys.mem_load_percent));
    const int gpu_i = static_cast<int>(std::lround(hw_specs_.gpu.util_overall));
    if (!add_or_modify && tray_icon_added_ &&
        cpu_i == last_tray_cpu_int_ && mem_i == last_tray_mem_int_ && gpu_i == last_tray_gpu_int_) {
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = kMsgTrayIcon;
    nid.hIcon = app_icon_small_ ? app_icon_small_ : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    ht::win::fmt_w(nid.szTip, 128, L(i18n::S::TrayTooltipFmt),
                  snapshot_.sys.total_cpu_percent, snapshot_.sys.mem_load_percent, hw_specs_.gpu.util_overall);
    if (!tray_icon_added_ && add_or_modify) {
        if (lazy_shell_notify_icon(NIM_ADD, &nid)) {
            tray_icon_added_ = true;
            last_tray_cpu_int_ = cpu_i;
            last_tray_mem_int_ = mem_i;
            last_tray_gpu_int_ = gpu_i;
        }
    } else if (tray_icon_added_) {
        lazy_shell_notify_icon(NIM_MODIFY, &nid);
        last_tray_cpu_int_ = cpu_i;
        last_tray_mem_int_ = mem_i;
        last_tray_gpu_int_ = gpu_i;
    }
}

void AppWindow::remove_tray_icon() {
    if (!tray_icon_added_ || !hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    lazy_shell_notify_icon(NIM_DELETE, &nid);
    tray_icon_added_ = false;
}

void AppWindow::restore_from_tray() {
    window_minimized_.store(false, std::memory_order_relaxed);
    last_sample_qpc_ = 0;
    ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
    trigger_immediate_sample();
    update_smooth_graph_pacer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::set_summary_mode(SummaryMode mode) {
    if (!hwnd_ || summary_mode_ == mode) return;
    finish_page_transition();

    const bool was_normal = (summary_mode_ == SummaryMode::None);
    if (was_normal && mode != SummaryMode::None) {
        normal_was_maximized_ = (IsZoomed(hwnd_) != FALSE);
        if (normal_was_maximized_) ShowWindow(hwnd_, SW_RESTORE);
        GetWindowRect(hwnd_, &normal_window_rect_);
    }

    summary_mode_ = mode;
    summary_mode_atomic_.store(static_cast<uint8_t>(mode), std::memory_order_relaxed);

    if (mode == SummaryMode::None) {
        if (normal_window_rect_.right > normal_window_rect_.left &&
            normal_window_rect_.bottom > normal_window_rect_.top) {
            SetWindowPos(hwnd_, always_on_top_ ? HWND_TOPMOST : HWND_NOTOPMOST,
                         normal_window_rect_.left, normal_window_rect_.top,
                         normal_window_rect_.right - normal_window_rect_.left,
                         normal_window_rect_.bottom - normal_window_rect_.top, SWP_NOACTIVATE);
        }
        if (normal_was_maximized_) ShowWindow(hwnd_, SW_MAXIMIZE);
    } else {
        page_ = NavPage::Performance;
        active_page_atomic_.store(static_cast<uint8_t>(NavPage::Performance), std::memory_order_relaxed);
        set_search_focused(false);

        RECT cur_rc{};
        GetWindowRect(hwnd_, &cur_rc);
        const float s = renderer_.dpi_scale();
        int target_w = 0, target_h = 0;
        if (mode == SummaryMode::Overview) {
            const int cpu_cards = std::max(1, static_cast<int>(hw_specs_.cpu.socket_list.size()));
            const int disk_cards = std::max(1, static_cast<int>(hw_specs_.disks.size()));
            const int nic_cards = std::max(1, static_cast<int>(hw_specs_.nics.size()));
            const int gpu_cards = static_cast<int>(hw_specs_.gpus.size());
            const int card_count = cpu_cards + 1 + disk_cards + nic_cards + gpu_cards + (hw_specs_.npu.available ? 1 : 0);
            target_w = static_cast<int>(std::lround(330.0f * s));
            target_h = static_cast<int>(std::lround(std::min(720.0f, kSummaryBarHeight + 16.0f + card_count * 70.0f) * s));
        } else {
            // Single-Hardware Live Graph Summary View (exact Win11 TaskMgr graph-only compact mode!)
            target_w = static_cast<int>(std::lround(460.0f * s));
            target_h = static_cast<int>(std::lround((perf_sel_.kind == PerfKind::Gpu ? 370.0f : 310.0f) * s));
        }
        SetWindowPos(hwnd_, always_on_top_ ? HWND_TOPMOST : HWND_NOTOPMOST,
                     cur_rc.left, cur_rc.top, target_w, target_h, SWP_NOACTIVATE);
    }

    trigger_immediate_sample();
    update_smooth_graph_pacer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::reset_table_columns(bool details_table) {
    horiz_scroll_ = 0.0f;
    if (!details_table) {
        for (int i = 0; i < kProcColCount; ++i) {
            proc_col_px_[i] = kDefaultProcPx[i];
            proc_col_vis_[i] = true;
            proc_col_order_[i] = i;
        }
        gpu_col_visible_atomic_.store(true, std::memory_order_relaxed);
        net_col_visible_atomic_.store(true, std::memory_order_relaxed);
    } else {
        for (int i = 0; i < kDetColCount; ++i) {
            det_col_px_[i] = kDefaultDetPx[i];
            det_col_vis_[i] = true;
            det_col_order_[i] = i;
        }
    }
    show_toast(i18n::tr_utf8(lang_, i18n::S::ToastColsReset));
}

namespace {
struct SrwGuard {
    SRWLOCK& lock;
    explicit SrwGuard(SRWLOCK& l) noexcept : lock(l) { AcquireSRWLockExclusive(&lock); }
    ~SrwGuard() noexcept { ReleaseSRWLockExclusive(&lock); }
};
} // namespace

DWORD WINAPI AppWindow::sampler_thread_proc(LPVOID param) {
    if (auto* self = static_cast<AppWindow*>(param)) {
        self->run_sampler_loop();
    }
    return 0;
}

void AppWindow::run_sampler_loop() {
    core::SystemSnapshot local_snap;
    core::HardwareSpecs local_hw;
    {
        SrwGuard lk(snap_lock_);
        local_snap = back_snapshot_;
        local_hw = back_hw_specs_;
    }

    // Wave 0 (t = 0 ms): Prime PDH GPU/NPU T0 ONLY if starting on Processes/Performance/Summary!
    const auto init_p = static_cast<NavPage>(active_page_atomic_.load(std::memory_order_relaxed));
    const bool want_pdh_startup = !window_minimized_.load(std::memory_order_relaxed) &&
                                  (init_p == NavPage::Processes || init_p == NavPage::Performance ||
                                   summary_mode_atomic_.load(std::memory_order_relaxed) != 0);
    struct PdhPrimeCtx {
        int64_t done_qpc = 0;
        static DWORD WINAPI thread_proc(LPVOID p) {
            auto* c = static_cast<PdhPrimeCtx*>(p);
            core::prime_pdh_gpu_baseline();
            LARGE_INTEGER q{};
            QueryPerformanceCounter(&q);
            c->done_qpc = q.QuadPart;
            return 0;
        }
    } pdh_ctx{};
    HANDLE pdh_prime_thread = want_pdh_startup
                                  ? CreateThread(nullptr, 65536, &PdhPrimeCtx::thread_proc, &pdh_ctx, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)
                                  : nullptr;
    if (init_p == NavPage::Processes) {
        core::prime_tcp_net_baseline();
    }

    // Wave 1 (t ≈ 45 ms, while Win11 window pop-in & PDH T0 run concurrently):
    // 2nd delta sample -> LIVE CPU%, Memory, Disk I/O, AND Per-PID Network across all processes immediately!
    if (sampler_running_.load(std::memory_order_relaxed)) {
        if (wake_event_) WaitForSingleObject(wake_event_, 45);
        else Sleep(45);
        if (sampler_running_.load(std::memory_order_relaxed) && engine_.sample_hybrid(local_snap)) {
            core::update_hardware_dynamic(local_hw, local_snap, false, true);
            core::apply_net_pid_bps(local_snap, local_hw);
            {
                SrwGuard lk(snap_lock_);
                back_snapshot_.sequence = local_snap.sequence;
                back_snapshot_.sys = local_snap.sys;
                back_snapshot_.processes = local_snap.processes;
                back_snapshot_.cpu_history = local_snap.cpu_history;
                back_snapshot_.kernel_history = local_snap.kernel_history;
                back_snapshot_.mem_history = local_snap.mem_history;
                back_snapshot_.disk_mbps_history = local_snap.disk_mbps_history;
                back_snapshot_.net_mbps_history = local_snap.net_mbps_history;
                sync_hw_dynamic_fields(back_hw_specs_, local_hw);
            }
            if (hwnd_) PostMessageW(hwnd_, kMsgSnapshotReady, 0, 0);
        }
    }

    // Wave 2 (concurrent with PDH T0): query SMBIOS RAM, Disk IOCTL, Wi-Fi SSID, GPU/NPU Registry,
    // then immediately take PDH T1 -> LIVE Per-PID GPU%, System GPU/NPU%, and full hardware specs!
    if (sampler_running_.load(std::memory_order_relaxed)) {
        core::init_hardware_specs(local_hw);
        if (pdh_prime_thread) {
            WaitForSingleObject(pdh_prime_thread, 2500);
            CloseHandle(pdh_prime_thread);
            pdh_prime_thread = nullptr;
        }
        // Guarantee >= 55 ms PDH delta window so T1 returns real non-zero GPU% (usually 0 ms wait since init_hardware_specs ran concurrently!)
        if (pdh_ctx.done_qpc > 0) {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            const double elapsed_ms = static_cast<double>(now.QuadPart - pdh_ctx.done_qpc) / anim_qpc_freq_ms_;
            if (elapsed_ms < 55.0) {
                const DWORD rem = static_cast<DWORD>(std::ceil(55.0 - elapsed_ms));
                if (wake_event_) WaitForSingleObject(wake_event_, rem);
                else Sleep(rem);
            }
        }
        if (sampler_running_.load(std::memory_order_relaxed)) {
            engine_.sample_hybrid(local_snap);
            core::update_hardware_dynamic(local_hw, local_snap, want_pdh_startup, init_p == NavPage::Processes);
            if (want_pdh_startup) core::apply_gpu_pid_util(local_snap, local_hw);
            if (init_p == NavPage::Processes) {
                core::apply_net_pid_bps(local_snap, local_hw);
                core::apply_disk_pid_bps(local_snap, local_hw);
            }
            {
                SrwGuard lk(snap_lock_);
                back_snapshot_.sequence = local_snap.sequence;
                back_snapshot_.sys = local_snap.sys;
                back_snapshot_.processes = local_snap.processes;
                back_snapshot_.cpu_history = local_snap.cpu_history;
                back_snapshot_.kernel_history = local_snap.kernel_history;
                back_snapshot_.mem_history = local_snap.mem_history;
                back_snapshot_.disk_mbps_history = local_snap.disk_mbps_history;
                back_snapshot_.net_mbps_history = local_snap.net_mbps_history;
                back_hw_specs_ = local_hw;
                hw_static_ready_.store(true, std::memory_order_release);
            }
            if (hwnd_) PostMessageW(hwnd_, kMsgSnapshotReady, 0, 0);
            core::NtEngine::trim_self_working_set();
        }
    } else if (pdh_prime_thread) {
        WaitForSingleObject(pdh_prime_thread, 1000);
        CloseHandle(pdh_prime_thread);
    }

    bool pdh_activated = want_pdh_startup;
    LARGE_INTEGER last_loop_qpc{};
    QueryPerformanceCounter(&last_loop_qpc);
    bool first_steady_tick = true;
    while (sampler_running_.load(std::memory_order_relaxed)) {
        const bool minimized = window_minimized_.load(std::memory_order_relaxed);
        // Keep exact user refresh cadence even while minimized so Performance X-axis stays 1:1 true to time!
        DWORD target_ms = refresh_ms_.load(std::memory_order_relaxed);
        if (first_steady_tick && !minimized) {
            // One quick 250 ms convergence tick right after startup, then normal low-CPU cadence
            target_ms = std::min<DWORD>(target_ms, 250u);
            first_steady_tick = false;
        }
        if (wake_event_) {
            WaitForSingleObject(wake_event_, target_ms);
        } else {
            Sleep(target_ms);
        }
        if (!sampler_running_.load(std::memory_order_relaxed)) break;

        LARGE_INTEGER cur_loop_qpc{};
        QueryPerformanceCounter(&cur_loop_qpc);
        const double elapsed_sec = (cur_loop_qpc.QuadPart > last_loop_qpc.QuadPart)
                                       ? (static_cast<double>(cur_loop_qpc.QuadPart - last_loop_qpc.QuadPart) / (anim_qpc_freq_ms_ * 1000.0))
                                       : 0.0;
        last_loop_qpc = cur_loop_qpc;

        if (paused_.load(std::memory_order_relaxed)) continue;

        // Recover cleanly from sleep/hibernation or huge scheduling stalls (zero stale plateau or spike!)
        const double max_gap_sec = std::max(6.0, (static_cast<double>(target_ms) / 1000.0) * 4.5);
        if (resume_reset_requested_.exchange(false, std::memory_order_acq_rel) || elapsed_sec > max_gap_sec) {
            engine_.reset_baselines();
            core::reset_hardware_baselines();
            core::clear_perf_histories(local_snap, local_hw);
            engine_.sample_system_only(local_snap);
            core::update_hardware_dynamic(local_hw, local_snap, true, false, false, false);
            if (wake_event_) WaitForSingleObject(wake_event_, 120);
            else Sleep(120);
            QueryPerformanceCounter(&last_loop_qpc);
            if (!sampler_running_.load(std::memory_order_relaxed)) break;
        }

        const auto active_p = static_cast<NavPage>(active_page_atomic_.load(std::memory_order_relaxed));
        const bool in_summary = (summary_mode_atomic_.load(std::memory_order_relaxed) != 0);
        const bool on_perf = (active_p == NavPage::Performance || in_summary);
        const bool need_proc_list = !minimized && !on_perf &&
                                    (active_p == NavPage::Processes || active_p == NavPage::Details ||
                                     active_p == NavPage::AppHistory || active_p == NavPage::Users);
        // Always keep Disk Active, GPU (overall + engines + VRAM), and NPU 1:1 lockstepped with CPU/Mem/Net!
        // Skip expensive per-PID GPU aggregation when minimized or on tabs without the GPU column.
        const bool collect_pid_gpu = !minimized &&
                                     ((active_p == NavPage::Processes && gpu_col_visible_atomic_.load(std::memory_order_relaxed)) ||
                                      active_p == NavPage::Users);
        const bool poll_cpu_freq = !minimized && on_perf;
        const bool need_proc_net = !minimized && need_proc_list &&
                                   (active_p == NavPage::Processes || active_p == NavPage::Users);

        const bool reuse_nic_mon = !local_hw.nics.empty() && local_hw.nics[0].luid_value != 0;
        bool ok = false;
        if (!need_proc_list) {
            ok = engine_.sample_system_only(local_snap, reuse_nic_mon);
        } else {
            ok = engine_.sample_hybrid(local_snap, reuse_nic_mon);
        }

        const bool poll_pdh_now = pdh_activated || on_perf || collect_pid_gpu ||
                                  (!minimized && rail_metric_.load(std::memory_order_relaxed) >= uint32_t(RailMetric::Npu));
        if (poll_pdh_now) pdh_activated = true;

        if (ok) {
            core::update_hardware_dynamic(local_hw, local_snap, poll_pdh_now, need_proc_net, collect_pid_gpu, poll_cpu_freq);
            if (reuse_nic_mon) {
                uint64_t sum_rx = 0, sum_tx = 0;
                for (const auto& n : local_hw.nics) {
                    sum_rx += n.rx_bps;
                    sum_tx += n.tx_bps;
                }
                local_snap.sys.net_recv_bps = sum_rx;
                local_snap.sys.net_send_bps = sum_tx;
                local_snap.net_mbps_history.push(static_cast<float>(static_cast<double>(sum_rx + sum_tx) / (1024.0 * 1024.0)));
            }
            if (need_proc_list) {
                core::apply_gpu_pid_util(local_snap, local_hw);
                core::apply_net_pid_bps(local_snap, local_hw);
                core::apply_disk_pid_bps(local_snap, local_hw);
            }

            {
                SrwGuard lk(snap_lock_);
                back_snapshot_.sequence = local_snap.sequence;
                back_snapshot_.sys = local_snap.sys;
                if (need_proc_list) {
                    back_snapshot_.processes.swap(local_snap.processes);
                } else {
                    back_snapshot_.processes.clear();
                }
                back_snapshot_.cpu_history = local_snap.cpu_history;
                back_snapshot_.kernel_history = local_snap.kernel_history;
                back_snapshot_.mem_history = local_snap.mem_history;
                back_snapshot_.disk_mbps_history = local_snap.disk_mbps_history;
                back_snapshot_.net_mbps_history = local_snap.net_mbps_history;
                sync_hw_dynamic_fields(back_hw_specs_, local_hw);
            }
            if (hwnd_) {
                PostMessageW(hwnd_, kMsgSnapshotReady, 0, 0);
            }
        }
    }
}

void AppWindow::start_sampler_thread() {
    if (sampler_running_.exchange(true)) return;
    if (!wake_event_) {
        wake_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    sampler_thread_ = CreateThread(nullptr, 65536, &AppWindow::sampler_thread_proc, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
}

void AppWindow::stop_sampler_thread() {
    sampler_running_.store(false, std::memory_order_relaxed);
    if (wake_event_) SetEvent(wake_event_);
    if (sampler_thread_) {
        WaitForSingleObject(sampler_thread_, 3000);
        CloseHandle(sampler_thread_);
        sampler_thread_ = nullptr;
    }
}

DWORD WINAPI AppWindow::vsync_thread_proc(LPVOID param) {
    static_cast<AppWindow*>(param)->vsync_thread_main();
    return 0;
}

void AppWindow::vsync_thread_main() {
    while (vsync_running_.load(std::memory_order_relaxed)) {
        if (!vsync_active_.load(std::memory_order_acquire)) {
            if (vsync_wake_event_) {
                WaitForSingleObject(vsync_wake_event_, INFINITE);
            } else {
                Sleep(50);
            }
            continue;
        }
        // Never race ahead of the UI thread: wait until previous frame finishes!
        if (smooth_frame_pending_.load(std::memory_order_acquire) ||
            (!has_active_ui_anim() && full_paint_pending_.load(std::memory_order_acquire))) {
            Sleep(3);
            continue;
        }
        // Hardware VBlank lock (60/120/144/165/240 Hz) with 0% wait CPU; graceful fallback if DWM unavailable
        if (FAILED(DwmFlush())) {
            Sleep(16);
        }
        if (!vsync_running_.load(std::memory_order_relaxed) ||
            !vsync_active_.load(std::memory_order_acquire)) {
            continue;
        }
        if (!has_active_ui_anim() && full_paint_pending_.load(std::memory_order_acquire)) {
            continue;
        }
        if (hwnd_ && !smooth_frame_pending_.exchange(true, std::memory_order_acq_rel)) {
            if (!PostMessageW(hwnd_, kMsgSmoothFrame, 0, 0)) {
                smooth_frame_pending_.store(false, std::memory_order_release);
            }
        }
    }
}

void AppWindow::ensure_vsync_thread() {
    if (vsync_running_.exchange(true)) return;
    if (!vsync_wake_event_) {
        vsync_wake_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    vsync_thread_ = CreateThread(nullptr, 65536, &AppWindow::vsync_thread_proc, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
}

void AppWindow::stop_vsync_thread() {
    vsync_active_.store(false, std::memory_order_release);
    vsync_running_.store(false, std::memory_order_release);
    if (vsync_wake_event_) SetEvent(vsync_wake_event_);
    if (vsync_thread_) {
        WaitForSingleObject(vsync_thread_, 2000);
        CloseHandle(vsync_thread_);
        vsync_thread_ = nullptr;
    }
}

void AppWindow::update_smooth_graph_pacer() {
    const bool ui_anim = has_active_ui_anim();
    const bool on_perf_view = (page_ == NavPage::Performance || summary_mode_ != SummaryMode::None);
    const bool min_now = window_minimized_.load(std::memory_order_relaxed);
    const bool gpu_charts = smooth_graphs_enabled_ && on_perf_view &&
                            !min_now &&
                            !paused_.load(std::memory_order_relaxed) &&
                            !anim_active_ && !rail_anim_active_;
    // Keep Direct2D target warm during brief transitions on/between Performance views to eliminate 40-100ms GPU recreate stalls;
    // release GPU resources cleanly once fully away from Performance/Summary, minimized, or disabled.
    const bool release_gpu = min_now || !smooth_graphs_enabled_ || (!on_perf_view && !anim_active_ && !rail_anim_active_);
    const bool active = !min_now && (gpu_charts || ui_anim);
    renderer_.set_gpu_graphs_wanted(gpu_charts, release_gpu);
    if (active) {
        ensure_vsync_thread();
        vsync_active_.store(true, std::memory_order_release);
        if (vsync_wake_event_) SetEvent(vsync_wake_event_);
    } else {
        vsync_active_.store(false, std::memory_order_release);
        if (vsync_wake_event_) ResetEvent(vsync_wake_event_);
        smooth_frame_pending_.store(false, std::memory_order_release);
    }
}

float AppWindow::current_smooth_frac() const noexcept {
    if (!smooth_graphs_enabled_ || paused_.load(std::memory_order_relaxed) || last_sample_qpc_ == 0) {
        return 0.0f;
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    const double elapsed_ms = static_cast<double>(now.QuadPart - last_sample_qpc_) / anim_qpc_freq_ms_;
    const double denom = std::max(30.0, smooth_interval_ms_);
    return std::clamp(static_cast<float>(elapsed_ms / denom), 0.0f, 1.0f);
}

void AppWindow::on_smooth_frame() {
    if (!hwnd_ || !vsync_active_.load(std::memory_order_acquire)) {
        smooth_frame_pending_.store(false, std::memory_order_release);
        return;
    }
    if (has_active_ui_anim()) {
        advance_ui_animations();
        InvalidateRect(hwnd_, nullptr, FALSE);
        UpdateWindow(hwnd_);
        update_anim_timer();
        smooth_frame_pending_.store(false, std::memory_order_release);
        return;
    }
    // Always yield immediately if a full WM_PAINT or any mouse/keyboard input is queued -> ZERO starvation or freeze!
    if (full_paint_pending_.load(std::memory_order_acquire) ||
        HIWORD(GetQueueStatus(QS_PAINT | QS_INPUT)) != 0 ||
        !renderer_.can_fast_smooth_present()) {
        smooth_frame_pending_.store(false, std::memory_order_release);
        return;
    }
    HDC hdc = renderer_.is_gpu_active() ? nullptr : GetDC(hwnd_);
    renderer_.present_smooth_charts_only(current_smooth_frac(), hdc);
    if (hdc) ReleaseDC(hwnd_, hdc);
    // Release flag ONLY AFTER frame presentation finishes so vsync_thread_ never builds a backlog!
    smooth_frame_pending_.store(false, std::memory_order_release);
}

void AppWindow::trigger_immediate_sample() {
    if (wake_event_) SetEvent(wake_event_);
}

void AppWindow::on_snapshot_ready() {
    if (paused_.load(std::memory_order_relaxed)) return;

    {
        SrwGuard lk(snap_lock_);
        snapshot_.sequence = back_snapshot_.sequence;
        snapshot_.sys = back_snapshot_.sys;
        if (!back_snapshot_.processes.empty()) {
            snapshot_.processes.swap(back_snapshot_.processes);
            back_snapshot_.processes.clear();
        }
        snapshot_.cpu_history = back_snapshot_.cpu_history;
        snapshot_.kernel_history = back_snapshot_.kernel_history;
        snapshot_.mem_history = back_snapshot_.mem_history;
        snapshot_.disk_mbps_history = back_snapshot_.disk_mbps_history;
        snapshot_.net_mbps_history = back_snapshot_.net_mbps_history;
        if (!hw_static_synced_ && hw_static_ready_.load(std::memory_order_acquire)) {
            hw_specs_ = back_hw_specs_;
            hw_static_synced_ = true;
            if (page_ == NavPage::Settings) InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            sync_hw_dynamic_fields(hw_specs_, back_hw_specs_);
        }
    }

    if (tray_icon_added_) update_tray_icon(false);
    if (window_minimized_.load(std::memory_order_relaxed) || !IsWindowVisible(hwnd_)) {
        return;
    }

    if (!trimmed_after_warmup_ && snapshot_.sequence >= 4) {
        trimmed_after_warmup_ = true;
        core::NtEngine::trim_self_working_set();
    }

    const uint64_t now = GetTickCount64();
    if (summary_mode_ == SummaryMode::None && (page_ == NavPage::Processes || page_ == NavPage::Details) && now - last_win_enum_tick_ >= 10000ULL) {
        meta_cache_.refresh_visible_windows();
        meta_cache_.prune(snapshot_);
        last_win_enum_tick_ = now;
    }

    if (summary_mode_ == SummaryMode::None) {
        if (page_ == NavPage::Processes || page_ == NavPage::Details) {
            rebuild_model();
        } else if (page_ == NavPage::AppHistory) {
            app_history_.update(snapshot_);
            filtered_history_idx_.clear();
            const auto& ents = app_history_.entries();
            for (size_t i = 0; i < ents.size(); ++i) {
                if (icontains(ents[i].app_name, query_.search_text)) filtered_history_idx_.push_back(i);
            }
            sort_history_indices();
        } else if (page_ == NavPage::Users) {
            refresh_users_list();
        }
    }

    if (bench_mode_) maybe_finish_startup_bench();

    // Update exact sample cadence timestamp for constant-speed VSync scrolling on Performance charts
    {
        LARGE_INTEGER now_qpc{};
        QueryPerformanceCounter(&now_qpc);
        const double target_ms = static_cast<double>(std::max<uint32_t>(50u, refresh_ms_.load(std::memory_order_relaxed)));
        if (last_sample_qpc_ > 0 && now_qpc.QuadPart > last_sample_qpc_) {
            const double dt_ms = static_cast<double>(now_qpc.QuadPart - last_sample_qpc_) / anim_qpc_freq_ms_;
            if (dt_ms >= 25.0 && dt_ms <= target_ms * 0.65) {
                smooth_interval_ms_ = smooth_interval_ms_ * 0.5 + dt_ms * 0.5;
            } else {
                smooth_interval_ms_ = target_ms;
            }
        } else {
            smooth_interval_ms_ = target_ms;
        }
        last_sample_qpc_ = now_qpc.QuadPart;
        smooth_seq_ = snapshot_.sequence;
    }
    update_smooth_graph_pacer();

    // Defer telemetry repaint during active animation so motion stays locked at VBlank with 0 stutter
    if (anim_active_ || rail_anim_active_) {
        snapshot_deferred_during_anim_ = true;
    } else {
        const bool is_static_tab = (summary_mode_ == SummaryMode::None) &&
                                   (page_ == NavPage::Settings || page_ == NavPage::Startup || page_ == NavPage::Services);
        if (is_static_tab) {
            const int current_percent = static_cast<int>(std::lround(rail_percent(rail_metric_.load(), snapshot_.sys, hw_specs_)));
            if (!rail_collapsed_ && (snapshot_.sys.process_count != last_rail_proc_cnt_ || current_percent != last_rail_percent_)) {
                last_rail_proc_cnt_ = snapshot_.sys.process_count;
                last_rail_percent_ = current_percent;
                const float s = renderer_.dpi_scale();
                RECT rail_rc{0, 0, static_cast<LONG>(std::ceil(current_rail_width() * s)) + 2,
                             static_cast<LONG>(std::ceil(renderer_.height() * s))};
                InvalidateRect(hwnd_, &rail_rc, FALSE);
            }
        } else {
            full_paint_pending_.store(true, std::memory_order_release);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

float AppWindow::nav_item_y(NavPage p, float h) const noexcept {
    if (p == NavPage::Settings) return h - 46.0f;
    return kTitleBarHeight + 42.0f + static_cast<float>(static_cast<int>(p)) * 40.0f;
}

double AppWindow::qpc_now_ms() const noexcept {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) / std::max(0.001, anim_qpc_freq_ms_);
}

bool AppWindow::has_active_ui_anim() const noexcept {
    if (anim_active_ || rail_anim_active_ || settings_scroll_.target >= 0 ||
        routes_anim_active_ || list_expand_.active || admin_highlight_active_ ||
        settings_pill_target_sec_ >= 0 || theme_anim_active_ ||
        wheel_v_active_ || wheel_h_active_ || wheel_perf_active_) {
        return true;
    }
    for (const auto& s : seg_anims_) {
        if (s.active) return true;
    }
    return false;
}

void AppWindow::set_theme_id(theme::ThemeId next) {
    if (next == theme_id_) return;
    if (animations_enabled_ && hwnd_) {
        theme_anim_from_ = current_render_theme();
        theme_anim_cur_ = theme_anim_from_;
        theme_anim_start_ms_ = qpc_now_ms();
        theme_anim_active_ = true;
    } else {
        theme_anim_active_ = false;
    }
    theme_id_ = next;
    i18n::save_pref_u32(L"Theme", static_cast<uint32_t>(theme_id_));
    theme::apply_window_backdrop(hwnd_, theme::get_theme(theme_id_));
    update_anim_timer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

theme::SemanticTheme AppWindow::current_render_theme() const noexcept {
    if (theme_anim_active_) return theme_anim_cur_;
    return theme::get_theme(theme_id_);
}

void AppWindow::start_list_expand_anim(uint8_t kind, uint32_t id, const std::string& key, bool expand) {
    if (!animations_enabled_) {
        finish_list_expand_anim();
        if (kind == 0) {
            toggle_group_expanded(key);
        } else if (kind == 1) {
            group_collapsed_[id] = !expand;
            rebuild_grouped_rows();
        } else if (kind == 2) {
            if (expand) expanded_user_sids_.insert(id);
            else expanded_user_sids_.erase(id);
        }
        return;
    }
    float cur_p = expand ? 0.0f : 1.0f;
    const bool same = list_expand_.active && list_expand_.kind == kind && list_expand_.id == id && list_expand_.key == key;
    if (same) {
        cur_p = list_expand_.p;
    } else {
        // Commit any previous collapsing item immediately before starting a new one
        finish_list_expand_anim();
        if (expand) {
            if (kind == 0) {
                toggle_group_expanded(key);
            } else if (kind == 1) {
                group_collapsed_[id] = false;
                rebuild_grouped_rows();
            } else if (kind == 2) {
                expanded_user_sids_.insert(id);
            }
        }
    }
    list_expand_.active = true;
    list_expand_.expanding = expand;
    list_expand_.kind = kind;
    list_expand_.id = id;
    list_expand_.key = key;
    list_expand_.from_p = cur_p;
    list_expand_.p = cur_p;
    list_expand_.start_ms = qpc_now_ms();
    update_anim_timer();
}

void AppWindow::finish_list_expand_anim() {
    if (!list_expand_.active) return;
    const bool was_collapsing = !list_expand_.expanding;
    const uint8_t kind = list_expand_.kind;
    const uint32_t id = list_expand_.id;
    const std::string key = std::move(list_expand_.key);
    list_expand_.active = false;
    list_expand_.key.clear();
    list_expand_.p = list_expand_.expanding ? 1.0f : 0.0f;
    if (was_collapsing) {
        if (kind == 0 && !key.empty()) {
            if (is_group_expanded(key)) toggle_group_expanded(key);
        } else if (kind == 1 && id < 3) {
            group_collapsed_[id] = true;
            rebuild_grouped_rows();
        } else if (kind == 2) {
            expanded_user_sids_.erase(id);
        }
    }
}

void AppWindow::advance_ui_animations() {
    const double now_ms = qpc_now_ms();
    if (wheel_v_active_ || wheel_h_active_ || wheel_perf_active_) {
        const double dt = std::clamp(now_ms - wheel_last_ms_, 1.0, 34.0);
        wheel_last_ms_ = now_ms;
        // Refresh-rate-independent exponential ease-out: 1 - exp(-dt / 52ms) via 3rd-order Taylor denom (0 libm bloat)
        const float u = static_cast<float>(dt / 52.0);
        const float alpha = 1.0f - 1.0f / (1.0f + u + 0.5f * u * u + 0.1666667f * u * u * u);
        auto step_scroll = [&](float& cur, float& tgt, float max_v, bool& act) noexcept {
            if (!act) return;
            tgt = std::clamp(tgt, 0.0f, std::max(0.0f, max_v));
            cur += (tgt - cur) * alpha;
            if (std::fabs(tgt - cur) < 0.35f) {
                cur = tgt;
                act = false;
            }
        };
        step_scroll(scroll_offset_, wheel_v_target_, max_scroll_y_, wheel_v_active_);
        step_scroll(horiz_scroll_, wheel_h_target_, max_scroll_x_, wheel_h_active_);
        step_scroll(perf_cards_scroll_y_, wheel_perf_target_, perf_cards_max_scroll_, wheel_perf_active_);
    }
    if (settings_scroll_.target >= 0) {
        scroll_offset_ = settings_scroll_.advance(max_scroll_y_, now_ms, animations_enabled_);
    }
    if (settings_pill_target_sec_ >= 0) {
        const float target_y = static_cast<float>(settings_pill_target_sec_) * 38.0f;
        const float x = std::clamp(static_cast<float>((now_ms - settings_pill_start_ms_) / 200.0), 0.0f, 1.0f);
        const float inv = 1.0f - x;
        const float e = 1.0f - inv * inv * inv * inv;
        settings_pill_y_ = settings_pill_from_y_ + (target_y - settings_pill_from_y_) * e;
        if (x >= 0.999f || std::fabs(settings_pill_y_ - target_y) < 0.35f) {
            settings_pill_y_ = target_y;
            settings_pill_target_sec_ = -1;
        }
    }
    if (routes_anim_active_) {
        const float target_p = routes_expanded_ ? 1.0f : 0.0f;
        const float x = std::clamp(static_cast<float>((now_ms - routes_expand_start_ms_) / 200.0), 0.0f, 1.0f);
        const float inv = 1.0f - x;
        const float e = 1.0f - inv * inv * inv * inv;
        routes_expand_p_ = routes_expand_from_p_ + (target_p - routes_expand_from_p_) * e;
        if (x >= 0.999f || std::fabs(routes_expand_p_ - target_p) < 0.004f) {
            routes_expand_p_ = target_p;
            routes_anim_active_ = false;
        }
    }
    if (theme_anim_active_) {
        const float x = std::clamp(static_cast<float>((now_ms - theme_anim_start_ms_) / 260.0), 0.0f, 1.0f);
        const float inv = 1.0f - x;
        const float e = 1.0f - inv * inv * inv * inv;
        const auto& dst_t = theme::get_theme(theme_id_);
        theme_anim_cur_ = theme::lerp_theme(theme_anim_from_, dst_t, e);
        if (x >= 0.999f) {
            theme_anim_cur_ = dst_t;
            theme_anim_active_ = false;
        }
    }
    for (auto& s : seg_anims_) {
        if (!s.active) continue;
        const float x = std::clamp(static_cast<float>((now_ms - s.start_ms) / 220.0), 0.0f, 1.0f);
        const float inv = 1.0f - x;
        const float e = 1.0f - inv * inv * inv * inv;
        s.cur_x = s.from_x + (s.to_x - s.from_x) * e;
        s.cur_y = s.from_y + (s.to_y - s.from_y) * e;
        s.cur_w = s.from_w + (s.to_w - s.from_w) * e;
        if (x >= 0.999f || (std::fabs(s.cur_x - s.to_x) < 0.35f && std::fabs(s.cur_y - s.to_y) < 0.35f && std::fabs(s.cur_w - s.to_w) < 0.35f)) {
            s.cur_x = s.to_x;
            s.cur_y = s.to_y;
            s.cur_w = s.to_w;
            s.active = false;
        }
    }
    if (list_expand_.active) {
        const float target_p = list_expand_.expanding ? 1.0f : 0.0f;
        const double dur = list_expand_.expanding ? 190.0 : 155.0;
        const float x = std::clamp(static_cast<float>((now_ms - list_expand_.start_ms) / dur), 0.0f, 1.0f);
        const float inv = 1.0f - x;
        const float e = 1.0f - inv * inv * inv * inv;
        list_expand_.p = list_expand_.from_p + (target_p - list_expand_.from_p) * e;
        if (x >= 0.999f || std::fabs(list_expand_.p - target_p) < 0.004f) {
            finish_list_expand_anim();
        }
    }
    if (rail_anim_active_) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const float t_lin = std::clamp(
            static_cast<float>((static_cast<double>(now.QuadPart - rail_anim_start_qpc_) / anim_qpc_freq_ms_) / kRailAnimDurationMs),
            0.0f, 1.0f);
        const float e = Renderer::eval_cubic_bezier(0.32f, 0.72f, 0.0f, 1.0f, t_lin);
        rail_anim_cur_w_ = rail_anim_from_w_ + (rail_anim_to_w_ - rail_anim_from_w_) * e;
        if (t_lin >= 0.999f || std::fabs(rail_anim_cur_w_ - rail_anim_to_w_) < 0.35f) {
            rail_anim_cur_w_ = rail_anim_to_w_;
            rail_anim_active_ = false;
        }
    }
    if (anim_active_ && (anim_need_to_capture_ || !renderer_.has_transition_buffers())) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        if (static_cast<double>(now.QuadPart - anim_start_qpc_) / anim_qpc_freq_ms_ >= anim_duration_ms_) {
            finish_page_transition();
        }
    }
    if (admin_highlight_active_) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        if (static_cast<double>(now.QuadPart - admin_highlight_start_qpc_) / anim_qpc_freq_ms_ >= 1700.0) {
            admin_highlight_active_ = false;
        }
    }
}

void AppWindow::update_anim_timer() {
    if (!hwnd_) return;
    const bool need = has_active_ui_anim();
    update_smooth_graph_pacer();
    // Use hardware VBlank pacer when active; keep 16ms WM_TIMER only as fallback when VBlank thread is idle
    const bool use_timer_fallback = need && !vsync_active_.load(std::memory_order_acquire);
    if (use_timer_fallback && !anim_timer_running_) {
        SetTimer(hwnd_, kAnimTimerId, 16, nullptr);
        anim_timer_running_ = true;
    } else if (!use_timer_fallback && anim_timer_running_) {
        KillTimer(hwnd_, kAnimTimerId);
        anim_timer_running_ = false;
    }
}

void AppWindow::toggle_rail_collapsed() {
    const float cur_w = current_rail_width();
    rail_collapsed_ = !rail_collapsed_;
    const float target_w = rail_collapsed_ ? kRailCompactWidth : rail_width_;
    if (animations_enabled_ && summary_mode_ == SummaryMode::None && hwnd_) {
        finish_page_transition();
        rail_anim_from_w_ = cur_w;
        rail_anim_to_w_ = target_w;
        rail_anim_cur_w_ = cur_w;
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        rail_anim_start_qpc_ = now.QuadPart;
        rail_anim_active_ = true;
        update_anim_timer();
    } else {
        rail_anim_active_ = false;
        rail_anim_cur_w_ = target_w;
        update_anim_timer();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::start_page_transition(NavPage old_page, NavPage new_page) {
    if (!hwnd_ || !animations_enabled_ || summary_mode_ != SummaryMode::None || rail_anim_active_ || old_page == new_page) {
        finish_page_transition();
        return;
    }

    const float rw = current_rail_width();
    const float w = renderer_.width();
    const float h = renderer_.height();
    const RectF content = make_rect(rw + 12.0f, kTitleBarHeight + 8.0f, w - 12.0f, h - 10.0f);

    const float start_pill_y = (anim_active_ && anim_kind_ == TransitionKind::NavPage) ? anim_pill_cur_y_ : nav_item_y(old_page, h);
    // Sync outgoing smooth chart fraction before capturing so leaving Performance never snaps backward on Frame 0
    renderer_.set_smooth_graph_state(smooth_graphs_enabled_, current_smooth_frac(), smooth_seq_);
    if (!renderer_.capture_transition_from(content)) {
        finish_page_transition();
        return;
    }

    anim_kind_ = TransitionKind::NavPage;
    anim_duration_ms_ = kPageAnimDurationMs;
    anim_region_ = content;
    anim_pill_from_y_ = start_pill_y;
    anim_pill_to_y_ = nav_item_y(new_page, h);
    anim_pill_cur_y_ = start_pill_y;
    anim_direction_ = (static_cast<int>(new_page) > static_cast<int>(old_page)) ? 1 : -1;

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    anim_start_qpc_ = now.QuadPart;
    anim_active_ = true;
    anim_need_to_capture_ = true;
    update_anim_timer();
    update_smooth_graph_pacer();
}

void AppWindow::start_perf_transition(PerfSelection old_res, PerfSelection new_res) {
    if (!hwnd_ || !animations_enabled_ || summary_mode_ != SummaryMode::None || rail_anim_active_ || old_res == new_res) {
        finish_page_transition();
        return;
    }
    const RectF right_pane = perf_right_pane_rect(renderer_.width(), renderer_.height());
    renderer_.set_smooth_graph_state(smooth_graphs_enabled_, current_smooth_frac(), smooth_seq_);
    if (!renderer_.capture_transition_from(right_pane)) {
        finish_page_transition();
        return;
    }

    anim_kind_ = TransitionKind::PerfHardware;
    anim_duration_ms_ = kPerfAnimDurationMs;
    anim_region_ = right_pane;
    const int old_k = pack_perf_sel(old_res);
    const int new_k = pack_perf_sel(new_res);
    anim_direction_ = (new_k > old_k) ? 1 : -1;

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    anim_start_qpc_ = now.QuadPart;
    anim_active_ = true;
    anim_need_to_capture_ = true;
    update_anim_timer();
    update_smooth_graph_pacer();
}

void AppWindow::finish_page_transition() {
    const bool was_active = anim_active_;
    anim_active_ = false;
    anim_need_to_capture_ = false;
    anim_kind_ = TransitionKind::None;
    // Immediately VirtualFree temporary transition buffers -> 0 bytes idle RAM!
    renderer_.release_transition_buffers();
    update_anim_timer();
    update_smooth_graph_pacer();
    if (was_active && hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::switch_page(NavPage p, bool allow_animate) {
    if (summary_mode_ != SummaryMode::None) {
        set_summary_mode(SummaryMode::None);
    }
    const NavPage old_p = page_;
    if (allow_animate && animations_enabled_ && old_p != p) {
        start_page_transition(old_p, p);
    } else {
        finish_page_transition();
    }

    finish_list_expand_anim();
    settings_scroll_.target = -1;
    settings_pill_target_sec_ = -1;
    routes_anim_active_ = false;
    routes_expand_p_ = routes_expanded_ ? 1.0f : 0.0f;
    wheel_v_active_ = false;
    wheel_h_active_ = false;
    wheel_perf_active_ = false;
    for (auto& s : seg_anims_) s.active = false;
    update_anim_timer();
    page_ = p;
    active_page_atomic_.store(static_cast<uint8_t>(p), std::memory_order_relaxed);
    if (p != NavPage::Settings && admin_highlight_active_) {
        admin_highlight_active_ = false;
        update_anim_timer();
    }
    scroll_offset_ = 0.0f;
    horiz_scroll_ = 0.0f;
    hovered_row_ = -1;
    hovered_hit_idx_ = -1;
    set_search_focused(false);

    if (p == NavPage::Performance) {
        // Only wake sampler if history is cold or stale; avoid injecting a premature mid-interval sample that jolts smooth chart velocity!
        const double target_ms = static_cast<double>(std::max<uint32_t>(50u, refresh_ms_.load(std::memory_order_relaxed)));
        bool need_sample = (last_sample_qpc_ == 0);
        if (!need_sample) {
            LARGE_INTEGER now_q{};
            QueryPerformanceCounter(&now_q);
            need_sample = (static_cast<double>(now_q.QuadPart - last_sample_qpc_) / anim_qpc_freq_ms_) >= target_ms;
        }
        if (need_sample) trigger_immediate_sample();
    } else if (p == NavPage::AppHistory) {
        app_history_.update(snapshot_);
        filtered_history_idx_.clear();
        for (size_t i = 0; i < app_history_.entries().size(); ++i) {
            if (icontains(app_history_.entries()[i].app_name, query_.search_text)) filtered_history_idx_.push_back(i);
        }
        sort_history_indices();
    } else if (p == NavPage::Startup && startup_apps_.empty()) {
        refresh_startup_list();
    } else if (p == NavPage::Users) {
        refresh_users_list();
    } else if (p == NavPage::Services && services_.empty()) {
        refresh_services_list();
    } else if (p == NavPage::Settings) {
        refresh_admin_settings_state();
    } else if (p == NavPage::Details || p == NavPage::Processes) {
        rebuild_model();
        trigger_immediate_sample();
    }
    capturing_hotkey_idx_ = -1;
    update_smooth_graph_pacer();
    if (old_p == NavPage::Performance && p != NavPage::Performance) {
        if (anim_active_) {
            pending_perf_trim_ = true; // Defer trim until after page transition completes -> zero page-fault stutter!
        } else {
            core::NtEngine::trim_self_working_set();
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::jump_to_details_pid(uint32_t pid) {
    if (pid == 0) {
        show_toast(i18n::tr_utf8(lang_, i18n::S::ToastSvcNoProc), true);
        return;
    }
    query_.search_text.clear();
    select_pid(pid);
    switch_page(NavPage::Details);
    for (size_t i = 0; i < details_sorted_rec_idx_.size(); ++i) {
        const uint32_t ridx = details_sorted_rec_idx_[i];
        if (ridx < snapshot_.processes.size() && snapshot_.processes[ridx].pid == pid) {
            scroll_offset_ = std::max(0.0f, static_cast<float>(i) * kRowHeight - 120.0f);
            break;
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::rebuild_model() {
    query_.tree_mode = false;
    model_.update(snapshot_, query_);
    if (page_ == NavPage::Processes) {
        rebuild_grouped_rows();
    } else if (page_ == NavPage::Details) {
        rebuild_details_sorted();
    }

    if (page_ == NavPage::AppHistory) {
        filtered_history_idx_.clear();
        const auto& ents = app_history_.entries();
        for (size_t i = 0; i < ents.size(); ++i) {
            if (icontains(ents[i].app_name, query_.search_text)) filtered_history_idx_.push_back(i);
        }
        sort_history_indices();
    } else if (page_ == NavPage::Startup) {
        filtered_startup_idx_.clear();
        for (size_t i = 0; i < startup_apps_.size(); ++i) {
            if (icontains(startup_apps_[i].name, query_.search_text) ||
                icontains(startup_apps_[i].command, query_.search_text)) {
                filtered_startup_idx_.push_back(i);
            }
        }
        sort_startup_indices();
    } else if (page_ == NavPage::Services) {
        filtered_service_idx_.clear();
        for (size_t i = 0; i < services_.size(); ++i) {
            if (icontains(services_[i].name, query_.search_text) ||
                icontains(services_[i].display_name, query_.search_text)) {
                filtered_service_idx_.push_back(i);
            }
        }
        sort_services_indices();
    }
}

void AppWindow::rebuild_details_sorted() {
    details_sorted_rec_idx_.clear();
    const auto& rows = model_.rows();
    details_sorted_rec_idx_.reserve(rows.size());
    for (const auto& dr : rows) {
        if (dr.record_index < snapshot_.processes.size()) {
            details_sorted_rec_idx_.push_back(dr.record_index);
        }
    }
    const int col = details_sort_col_;
    const bool desc = details_sort_desc_;
    std::sort(details_sorted_rec_idx_.begin(), details_sorted_rec_idx_.end(), [&](uint32_t ia, uint32_t ib) {
        const auto& a = snapshot_.processes[ia];
        const auto& b = snapshot_.processes[ib];
        int c = 0;
        switch (col) {
            case 0: c = _stricmp(a.name, b.name); break;
            case 1: c = (a.pid > b.pid) - (a.pid < b.pid); break;
            case 2: c = static_cast<int>(a.status) - static_cast<int>(b.status); break;
            case 3: {
                const auto& ma = meta_cache_.get_or_probe(a, false);
                const auto& mb = meta_cache_.get_or_probe(b, false);
                const char* ua = ma.user_protected ? i18n::tr_utf8(lang_, i18n::S::UserProtected) : ma.user_name.c_str();
                const char* ub = mb.user_protected ? i18n::tr_utf8(lang_, i18n::S::UserProtected) : mb.user_name.c_str();
                c = _stricmp(ua, ub);
                break;
            }
            case 4: c = (a.cpu_percent > b.cpu_percent) - (a.cpu_percent < b.cpu_percent); break;
            case 5: {
                const uint64_t ma = a.private_bytes > 0 ? a.private_bytes : a.working_set_bytes;
                const uint64_t mb = b.private_bytes > 0 ? b.private_bytes : b.working_set_bytes;
                c = (ma > mb) - (ma < mb);
                break;
            }
            case 6: c = (a.commit_bytes > b.commit_bytes) - (a.commit_bytes < b.commit_bytes); break;
            case 7: {
                const auto& ma = meta_cache_.get_or_probe(a, false);
                const auto& mb = meta_cache_.get_or_probe(b, false);
                const uint32_t ga = ma.gdi_objects + ma.user_objects;
                const uint32_t gb = mb.gdi_objects + mb.user_objects;
                c = (ga > gb) - (ga < gb);
                break;
            }
            case 8: {
                const auto& ma = meta_cache_.get_or_probe(a, false);
                const auto& mb = meta_cache_.get_or_probe(b, false);
                c = static_cast<int>(ma.priority) - static_cast<int>(mb.priority);
                break;
            }
            case 9: {
                const auto& ma = meta_cache_.get_or_probe(a, false);
                const auto& mb = meta_cache_.get_or_probe(b, false);
                const std::string& da = !ma.file_description.empty() ? ma.file_description : ma.full_path;
                const std::string& db = !mb.file_description.empty() ? mb.file_description : mb.full_path;
                c = _stricmp(da.c_str(), db.c_str());
                break;
            }
            default: c = (a.cpu_percent > b.cpu_percent) - (a.cpu_percent < b.cpu_percent); break;
        }
        if (c != 0) return desc ? (c > 0) : (c < 0);
        return a.pid < b.pid;
    });
}

void AppWindow::sort_history_indices() {
    const auto& ents = app_history_.entries();
    const int col = history_sort_col_;
    const bool desc = history_sort_desc_;
    std::sort(filtered_history_idx_.begin(), filtered_history_idx_.end(), [&](size_t ia, size_t ib) {
        const auto& a = ents[ia];
        const auto& b = ents[ib];
        int c = 0;
        switch (col) {
            case 0: c = _stricmp(a.app_name.c_str(), b.app_name.c_str()); break;
            case 1: c = (a.cpu_time_100ns > b.cpu_time_100ns) - (a.cpu_time_100ns < b.cpu_time_100ns); break;
            case 2: c = (a.disk_read_bytes > b.disk_read_bytes) - (a.disk_read_bytes < b.disk_read_bytes); break;
            case 3: c = (a.disk_write_bytes > b.disk_write_bytes) - (a.disk_write_bytes < b.disk_write_bytes); break;
            case 4: c = (a.peak_mem_bytes > b.peak_mem_bytes) - (a.peak_mem_bytes < b.peak_mem_bytes); break;
            case 5: c = (a.instances > b.instances) - (a.instances < b.instances); break;
            default: break;
        }
        if (c != 0) return desc ? (c > 0) : (c < 0);
        return _stricmp(a.app_name.c_str(), b.app_name.c_str()) < 0;
    });
}

void AppWindow::sort_startup_indices() {
    const int col = startup_sort_col_;
    const bool desc = startup_sort_desc_;
    std::sort(filtered_startup_idx_.begin(), filtered_startup_idx_.end(), [&](size_t ia, size_t ib) {
        const auto& a = startup_apps_[ia];
        const auto& b = startup_apps_[ib];
        int c = 0;
        switch (col) {
            case 0: c = _stricmp(a.name.c_str(), b.name.c_str()); break;
            case 1: c = _stricmp(a.publisher_or_dir.c_str(), b.publisher_or_dir.c_str()); break;
            case 2: {
                const char* sa = i18n::tr_utf8(lang_, a.is_hkcu ? i18n::S::ScopeCurrentUser : i18n::S::ScopeAllUsers);
                const char* sb = i18n::tr_utf8(lang_, b.is_hkcu ? i18n::S::ScopeCurrentUser : i18n::S::ScopeAllUsers);
                c = _stricmp(sa, sb);
                break;
            }
            case 3: c = static_cast<int>(a.enabled) - static_cast<int>(b.enabled); break;
            case 4: c = _stricmp(a.command.c_str(), b.command.c_str()); break;
            default: break;
        }
        if (c != 0) return desc ? (c > 0) : (c < 0);
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
}

void AppWindow::sort_services_indices() {
    const int col = services_sort_col_;
    const bool desc = services_sort_desc_;
    std::sort(filtered_service_idx_.begin(), filtered_service_idx_.end(), [&](size_t ia, size_t ib) {
        const auto& a = services_[ia];
        const auto& b = services_[ib];
        int c = 0;
        switch (col) {
            case 0: {
                const std::string& fa = !a.display_name.empty() ? a.display_name : a.name;
                const std::string& fb = !b.display_name.empty() ? b.display_name : b.name;
                c = _stricmp(fa.c_str(), fb.c_str());
                break;
            }
            case 1: c = _stricmp(a.name.c_str(), b.name.c_str()); break;
            case 2: c = (a.pid > b.pid) - (a.pid < b.pid); break;
            case 3: c = static_cast<int>(a.state) - static_cast<int>(b.state); break;
            case 4: {
                const char* ta = i18n::tr_utf8(lang_, a.is_shared_process ? i18n::S::SvcTypeShared : i18n::S::SvcTypeOwn);
                const char* tb = i18n::tr_utf8(lang_, b.is_shared_process ? i18n::S::SvcTypeShared : i18n::S::SvcTypeOwn);
                c = _stricmp(ta, tb);
                break;
            }
            default: break;
        }
        if (c != 0) return desc ? (c > 0) : (c < 0);
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
}

void AppWindow::sort_users_list() {
    const int col = users_sort_col_;
    const bool desc = users_sort_desc_;
    std::sort(user_sessions_.begin(), user_sessions_.end(), [&](const core::UserSessionEntry& a, const core::UserSessionEntry& b) {
        int c = 0;
        switch (col) {
            case 0: c = _stricmp(a.user_name.c_str(), b.user_name.c_str()); break;
            case 1: c = _stricmp(a.status.c_str(), b.status.c_str()); break;
            case 2: c = (a.cpu_percent > b.cpu_percent) - (a.cpu_percent < b.cpu_percent); break;
            case 3: c = (a.memory_bytes > b.memory_bytes) - (a.memory_bytes < b.memory_bytes); break;
            case 4: c = (a.disk_bps > b.disk_bps) - (a.disk_bps < b.disk_bps); break;
            default: c = (a.cpu_percent > b.cpu_percent) - (a.cpu_percent < b.cpu_percent); break;
        }
        if (c != 0) return desc ? (c > 0) : (c < 0);
        return a.session_id < b.session_id;
    });
}

void AppWindow::rebuild_grouped_rows() {
    grouped_rows_.clear();
    const auto& rows = model_.rows();

    struct ProcGroup {
        std::string key;
        std::string display_title;
        core::ProcessCategory category = core::ProcessCategory::Background;
        std::vector<uint32_t> rec_indices;
        uint32_t primary_rec_idx = 0;
        float sum_cpu = 0.0f;
        float sum_gpu = 0.0f;
        uint64_t sum_mem = 0;
        uint64_t sum_disk = 0;
        uint64_t sum_net = 0;
        uint32_t sum_conns = 0;
        uint32_t sum_threads = 0;
        bool has_app_window = false;
    };

    // Zero-string-alloc PID -> record_index map for helper-child folding (eliminates 350+ heap strings/sec!)
    std::unordered_map<uint32_t, uint32_t> pid_to_rec;
    pid_to_rec.reserve(rows.size() * 2);
    for (const auto& dr : rows) {
        if (dr.record_index >= snapshot_.processes.size()) continue;
        pid_to_rec.emplace(snapshot_.processes[dr.record_index].pid, dr.record_index);
    }

    auto is_helper_child = [](std::string_view k) noexcept -> bool {
        return k == "conhost.exe" || k == "openconsole.exe" || k == "crashpad_handler.exe";
    };
    auto is_root_shell = [](std::string_view k) noexcept -> bool {
        return k == "explorer.exe" || k == "services.exe" || k == "svchost.exe" ||
               k == "wininit.exe" || k == "winlogon.exe" || k == "system" || k == "smss.exe";
    };

    std::unordered_map<std::string, size_t> group_map;
    std::vector<ProcGroup> groups;
    groups.reserve(160);

    for (const auto& dr : rows) {
        if (dr.record_index >= snapshot_.processes.size()) continue;
        const auto& p = snapshot_.processes[dr.record_index];
        const auto cat = meta_cache_.classify(p);
        const auto& meta = meta_cache_.get_or_probe(p, false);
        std::string key = to_lower_ascii(std::string_view(p.name, p.name_len));
        if (is_helper_child(key) && p.parent_pid > 4) {
            auto pit = pid_to_rec.find(p.parent_pid);
            if (pit != pid_to_rec.end() && pit->second < snapshot_.processes.size()) {
                const auto& par = snapshot_.processes[pit->second];
                std::string pkey = to_lower_ascii(std::string_view(par.name, par.name_len));
                if (!pkey.empty() && !is_root_shell(pkey)) {
                    key = std::move(pkey);
                }
            }
        }

        auto lookup_conns = [&](uint32_t pid) noexcept -> uint32_t {
            if (hw_specs_.net_pid_conns.empty()) return 0;
            auto cit = hw_specs_.net_pid_conns.find(pid);
            return (cit != hw_specs_.net_pid_conns.end()) ? static_cast<uint32_t>(cit->second) : 0u;
        };

        auto it = group_map.find(key);
        if (it == group_map.end()) {
            const size_t idx = groups.size();
            group_map[key] = idx;
            ProcGroup g{};
            g.key = key;
            g.category = cat;
            g.primary_rec_idx = dr.record_index;
            if (cat == core::ProcessCategory::App && !meta.window_title.empty()) {
                g.display_title = meta.window_title;
                g.has_app_window = true;
            }
            g.rec_indices.push_back(dr.record_index);
            g.sum_cpu = p.cpu_percent;
            g.sum_gpu = p.gpu_percent;
            g.sum_mem = p.private_bytes;
            g.sum_disk = p.io_read_bps + p.io_write_bps;
            g.sum_net = p.net_bps;
            g.sum_conns = lookup_conns(p.pid);
            g.sum_threads = p.thread_count;
            groups.push_back(std::move(g));
        } else {
            auto& g = groups[it->second];
            g.rec_indices.push_back(dr.record_index);
            g.sum_cpu += p.cpu_percent;
            g.sum_gpu += p.gpu_percent;
            g.sum_mem += p.private_bytes;
            g.sum_disk += p.io_read_bps + p.io_write_bps;
            g.sum_net += p.net_bps;
            g.sum_conns += lookup_conns(p.pid);
            g.sum_threads += p.thread_count;
            const std::string own_k = to_lower_ascii(std::string_view(p.name, p.name_len));
            if (own_k == g.key && is_helper_child(to_lower_ascii(std::string_view(snapshot_.processes[g.primary_rec_idx].name, snapshot_.processes[g.primary_rec_idx].name_len)))) {
                g.primary_rec_idx = dr.record_index;
            }
            if (cat == core::ProcessCategory::App && !g.has_app_window) {
                g.category = core::ProcessCategory::App;
                g.has_app_window = true;
                g.primary_rec_idx = dr.record_index;
                if (!meta.window_title.empty()) g.display_title = meta.window_title;
            }
        }
    }

    auto cmp_group = [&](size_t a_idx, size_t b_idx) -> bool {
        const auto& a = groups[a_idx];
        const auto& b = groups[b_idx];
        const auto& pa = snapshot_.processes[a.primary_rec_idx];
        const auto& pb = snapshot_.processes[b.primary_rec_idx];
        int c = 0;
        switch (query_.sort_column) {
            case core::SortColumn::Name: c = _stricmp(pa.name, pb.name); break;
            case core::SortColumn::Pid: c = (pa.pid > pb.pid) - (pa.pid < pb.pid); break;
            case core::SortColumn::Cpu: c = (a.sum_cpu > b.sum_cpu) - (a.sum_cpu < b.sum_cpu); break;
            case core::SortColumn::Memory: c = (a.sum_mem > b.sum_mem) - (a.sum_mem < b.sum_mem); break;
            case core::SortColumn::DiskIo: c = (a.sum_disk > b.sum_disk) - (a.sum_disk < b.sum_disk); break;
            case core::SortColumn::Network:
                c = (a.sum_net > b.sum_net) - (a.sum_net < b.sum_net);
                if (c == 0) c = (a.sum_conns > b.sum_conns) - (a.sum_conns < b.sum_conns);
                break;
            case core::SortColumn::Gpu: c = (a.sum_gpu > b.sum_gpu) - (a.sum_gpu < b.sum_gpu); break;
            case core::SortColumn::Threads: c = (a.sum_threads > b.sum_threads) - (a.sum_threads < b.sum_threads); break;
            case core::SortColumn::Status: c = static_cast<int>(pa.status) - static_cast<int>(pb.status); break;
            default: c = (a.sum_cpu > b.sum_cpu) - (a.sum_cpu < b.sum_cpu); break;
        }
        if (c != 0) return query_.sort_descending ? (c > 0) : (c < 0);
        return _stricmp(pa.name, pb.name) < 0;
    };

    auto emit_group = [&](size_t gi) {
        const auto& g = groups[gi];
        if (g.rec_indices.size() == 1) {
            const uint32_t ridx = g.rec_indices[0];
            const auto& p = snapshot_.processes[ridx];
            GroupedRowItem item{};
            item.kind = ProcRowKind::SingleProcess;
            item.category = g.category;
            item.record_index = ridx;
            item.depth = 0;
            item.display_title = g.display_title;
            item.agg_cpu = p.cpu_percent;
            item.agg_gpu = p.gpu_percent;
            item.agg_mem = p.private_bytes;
            item.agg_disk_bps = p.io_read_bps + p.io_write_bps;
            item.agg_net_bps = p.net_bps;
            item.agg_net_conns = g.sum_conns;
            item.agg_threads = p.thread_count;
            grouped_rows_.push_back(std::move(item));
        } else {
            const bool is_exp = is_group_expanded(g.key);
            GroupedRowItem parent{};
            parent.kind = ProcRowKind::GroupParent;
            parent.category = g.category;
            parent.group_count = static_cast<uint32_t>(g.rec_indices.size());
            parent.record_index = g.primary_rec_idx;
            parent.depth = 0;
            parent.expanded = is_exp;
            parent.group_key = g.key;
            parent.display_title = g.display_title;
            parent.agg_cpu = std::min(100.0f, g.sum_cpu);
            parent.agg_gpu = std::min(100.0f, g.sum_gpu);
            parent.agg_mem = g.sum_mem;
            parent.agg_disk_bps = g.sum_disk;
            parent.agg_net_bps = g.sum_net;
            parent.agg_net_conns = g.sum_conns;
            parent.agg_threads = g.sum_threads;
            grouped_rows_.push_back(std::move(parent));

            if (is_exp) {
                for (uint32_t ridx : g.rec_indices) {
                    const auto& p = snapshot_.processes[ridx];
                    GroupedRowItem child{};
                    child.kind = ProcRowKind::SingleProcess;
                    child.category = g.category;
                    child.record_index = ridx;
                    child.depth = 1;
                    child.agg_cpu = p.cpu_percent;
                    child.agg_gpu = p.gpu_percent;
                    child.agg_mem = p.private_bytes;
                    child.agg_disk_bps = p.io_read_bps + p.io_write_bps;
                    child.agg_net_bps = p.net_bps;
                    if (!hw_specs_.net_pid_conns.empty()) {
                        auto cit = hw_specs_.net_pid_conns.find(p.pid);
                        if (cit != hw_specs_.net_pid_conns.end()) child.agg_net_conns = static_cast<uint32_t>(cit->second);
                    }
                    child.agg_threads = p.thread_count;
                    grouped_rows_.push_back(std::move(child));
                }
            }
        }
    };

    if (proc_view_mode_ == ProcessViewMode::Flat) {
        // Flat sort STILL keeps same-process & child tasks cleanly collapsed into groups!
        std::vector<size_t> all_idx(groups.size());
        for (size_t i = 0; i < groups.size(); ++i) all_idx[i] = i;
        std::sort(all_idx.begin(), all_idx.end(), cmp_group);
        for (size_t gi : all_idx) emit_group(gi);
        return;
    }

    std::vector<size_t> buckets[3];
    for (size_t i = 0; i < groups.size(); ++i) {
        buckets[static_cast<size_t>(groups[i].category)].push_back(i);
    }

    for (int cat = 0; cat < 3; ++cat) {
        if (buckets[cat].empty()) continue;
        std::sort(buckets[cat].begin(), buckets[cat].end(), cmp_group);

        GroupedRowItem chdr{};
        chdr.kind = ProcRowKind::CategoryHeader;
        chdr.category = static_cast<core::ProcessCategory>(cat);
        chdr.group_count = static_cast<uint32_t>(buckets[cat].size());
        grouped_rows_.push_back(std::move(chdr));

        if (group_collapsed_[cat]) continue;
        for (size_t gi : buckets[cat]) emit_group(gi);
    }
}

void AppWindow::refresh_startup_list() {
    startup_apps_ = core::query_startup_apps();
    filtered_startup_idx_.clear();
    for (size_t i = 0; i < startup_apps_.size(); ++i) {
        if (icontains(startup_apps_[i].name, query_.search_text) ||
            icontains(startup_apps_[i].command, query_.search_text)) {
            filtered_startup_idx_.push_back(i);
        }
    }
    sort_startup_indices();
}

void AppWindow::refresh_users_list() {
    user_sessions_ = core::query_user_sessions(snapshot_);
    if (!users_initialized_expand_ && !user_sessions_.empty()) {
        users_initialized_expand_ = true;
        expanded_user_sids_.insert(user_sessions_[0].session_id);
        selected_user_sid_ = static_cast<int>(user_sessions_[0].session_id);
    }
    sort_users_list();
}

void AppWindow::refresh_services_list() {
    services_ = core::query_windows_services();
    filtered_service_idx_.clear();
    for (size_t i = 0; i < services_.size(); ++i) {
        if (icontains(services_[i].name, query_.search_text) ||
            icontains(services_[i].display_name, query_.search_text)) {
            filtered_service_idx_.push_back(i);
        }
    }
    sort_services_indices();
}

void AppWindow::select_pid(uint32_t pid) {
    selected_pid_ = pid;
    if (pid > 0) selected_details_ = core::query_process_details(pid, true);
    else selected_details_ = {};
}

void AppWindow::show_toast(const std::string& msg, bool is_error) {
    toast_text_ = msg;
    toast_is_error_ = is_error;
    toast_expire_tick_ = GetTickCount64() + 3200;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::add_hit(RectF rect, int kind, int param, uint32_t extra) {
    hits_.push_back(HitTarget{rect, kind, param, extra});
}

bool AppWindow::point_in_rect(float x, float y, RectF r) const noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

void AppWindow::on_mouse_move(float x, float y) {
    hover_x_ = x;
    hover_y_ = y;

    if (drag_kind_ != DragKind::None) {
        const float dx = x - drag_start_x_;
        const float dy = y - drag_start_y_;
        if (std::fabs(dx) > 5.0f || std::fabs(dy) > 5.0f) drag_moved_ = true;

        if (drag_kind_ == DragKind::RailSplitter) {
            const float target = drag_orig_val_ + dx;
            if (target < 96.0f) {
                rail_collapsed_ = true;
            } else {
                rail_collapsed_ = false;
                rail_width_ = std::clamp(target, 132.0f, 280.0f);
            }
        } else if (drag_kind_ == DragKind::PerfSplitter) {
            perf_left_width_ = std::clamp(drag_orig_val_ + dx, 195.0f, 360.0f);
        } else if (drag_kind_ == DragKind::ProcColResize && drag_col_id_ >= 0 && drag_col_id_ < kProcColCount) {
            // Exact Win11 behavior: ONLY change the column to the left of the divider; all right columns stay fixed!
            proc_col_px_[drag_col_id_] = std::clamp(drag_orig_val_ + dx, 46.0f, 680.0f);
        } else if (drag_kind_ == DragKind::DetColResize && drag_col_id_ >= 0 && drag_col_id_ < kDetColCount) {
            det_col_px_[drag_col_id_] = std::clamp(drag_orig_val_ + dx, 46.0f, 680.0f);
        } else if (drag_kind_ == DragKind::ProcColReorder || drag_kind_ == DragKind::DetColReorder) {
            const bool is_det = (drag_kind_ == DragKind::DetColReorder);
            const int count = is_det ? kDetColCount : kProcColCount;
            const int* ord = is_det ? det_col_order_ : proc_col_order_;
            const bool* vis = is_det ? det_col_vis_ : proc_col_vis_;
            const float* widths = is_det ? det_col_px_ : proc_col_px_;

            // Compute target slot from mouse x
            float cx = list_viewport_.left - horiz_scroll_;
            int best_slot = drag_order_slot_;
            float best_dist = 1e9f;
            for (int s = 0; s < count; ++s) {
                const int cid = ord[s];
                if (!vis[cid]) continue;
                const float mid = cx + widths[cid] * 0.5f;
                if (s >= 1) { // Slot 0 (Name) is pinned like Win11 Task Manager
                    const float dist = std::fabs(x - mid);
                    if (dist < best_dist) {
                        best_dist = dist;
                        best_slot = s;
                    }
                }
                cx += widths[cid];
            }
            drag_drop_slot_ = best_slot;
        } else if (drag_kind_ == DragKind::VScrollThumb) {
            const float track_h = std::max(1.0f, vscroll_track_.height());
            const float ratio = dy / track_h;
            scroll_offset_ = std::clamp(drag_orig_val_ + ratio * (max_scroll_y_ + list_viewport_.height()), 0.0f, max_scroll_y_);
        } else if (drag_kind_ == DragKind::HScrollThumb) {
            const float track_w = std::max(1.0f, hscroll_track_.width());
            const float ratio = dx / track_w;
            horiz_scroll_ = std::clamp(drag_orig_val_ + ratio * (max_scroll_x_ + list_viewport_.width()), 0.0f, max_scroll_x_);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    int new_row = -1;
    if (point_in_rect(x, y, list_viewport_)) {
        const float rel_y = (y - list_viewport_.top) + scroll_offset_;
        const int idx = static_cast<int>(rel_y / kRowHeight);
        if (idx >= 0) new_row = idx;
    }

    int new_hit = -1;
    bool resize_cur = false;
    bool ibeam_cur = false;
    bool hand_cur = false;
    for (int i = static_cast<int>(hits_.size()) - 1; i >= 0; --i) {
        const auto k = hits_[static_cast<size_t>(i)].kind;
        if (k == HitProcessRow || k == HitStartupRow || k == HitServiceRow || k == HitUserRow || k == HitPerfPaneArea) continue;
        if (point_in_rect(x, y, hits_[static_cast<size_t>(i)].rect)) {
            new_hit = i;
            if (k == HitRailSplitter || k == HitPerfSplitter || k == HitColDivider) {
                resize_cur = true;
            } else if (k == HitSearchBox) {
                ibeam_cur = true;
            } else if (k != HitVScrollThumb && k != HitHScrollThumb && k != HitColumnHeader) {
                hand_cur = true;
            }
            break;
        }
    }

    hover_resize_cursor_ = resize_cur;
    hover_ibeam_cursor_ = ibeam_cur;
    hover_hand_cursor_ = hand_cur;
    const bool track_perf_hover = (page_ == NavPage::Performance || summary_mode_ == SummaryMode::Graph);
    if (new_row != hovered_row_ || new_hit != hovered_hit_idx_ || track_perf_hover) {
        hovered_row_ = new_row;
        hovered_hit_idx_ = new_hit;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::on_left_up() {
    const bool had_press = (pressed_hit_kind_ != 0);
    pressed_hit_kind_ = 0;
    pressed_hit_param_ = -1;
    pressed_hit_extra_ = 0;

    if (drag_kind_ == DragKind::None) {
        if (had_press) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (drag_kind_ == DragKind::ProcColReorder || drag_kind_ == DragKind::DetColReorder) {
        const bool is_det = (drag_kind_ == DragKind::DetColReorder);
        if (drag_moved_ && drag_order_slot_ >= 1 && drag_drop_slot_ >= 1 && drag_order_slot_ != drag_drop_slot_) {
            int* ord = is_det ? det_col_order_ : proc_col_order_;
            const int moved_cid = ord[drag_order_slot_];
            if (drag_drop_slot_ > drag_order_slot_) {
                for (int s = drag_order_slot_; s < drag_drop_slot_; ++s) ord[s] = ord[s + 1];
            } else {
                for (int s = drag_order_slot_; s > drag_drop_slot_; --s) ord[s] = ord[s - 1];
            }
            ord[drag_drop_slot_] = moved_cid;
        } else if (!drag_moved_ && drag_col_id_ >= 0) {
            // Short click -> sort by this column!
            if (is_det) {
                if (details_sort_col_ == drag_col_id_) details_sort_desc_ = !details_sort_desc_;
                else {
                    details_sort_col_ = drag_col_id_;
                    details_sort_desc_ = (drag_col_id_ >= 4 && drag_col_id_ <= 7);
                }
                rebuild_details_sorted();
            } else {
                static constexpr core::SortColumn kProcSort[9] = {
                    core::SortColumn::Name, core::SortColumn::Status, core::SortColumn::Cpu,
                    core::SortColumn::Memory, core::SortColumn::DiskIo, core::SortColumn::Network,
                    core::SortColumn::Gpu, core::SortColumn::Pid, core::SortColumn::Threads
                };
                const core::SortColumn col = kProcSort[drag_col_id_];
                if (query_.sort_column == col) query_.sort_descending = !query_.sort_descending;
                else {
                    query_.sort_column = col;
                    query_.sort_descending = (col != core::SortColumn::Name && col != core::SortColumn::Pid);
                }
                rebuild_model();
            }
        }
    }

    drag_kind_ = DragKind::None;
    drag_col_id_ = -1;
    drag_order_slot_ = -1;
    drag_drop_slot_ = -1;
    drag_moved_ = false;
    ReleaseCapture();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::on_left_down(float x, float y, bool double_click) {
    if (settings_scroll_.target >= 0) {
        settings_scroll_.target = -1;
        update_anim_timer();
    }
    bool clicked_search = false;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (!point_in_rect(x, y, it->rect)) continue;
        pressed_hit_kind_ = it->kind;
        pressed_hit_param_ = it->param;
        pressed_hit_extra_ = it->extra;
        switch (it->kind) {
            case HitCapPin:
                set_always_on_top(!always_on_top_);
                show_toast(i18n::tr_utf8(lang_, always_on_top_ ? i18n::S::ToastAlwaysOnTopOn : i18n::S::ToastAlwaysOnTopOff));
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            case HitCapMin:
                ShowWindow(hwnd_, SW_MINIMIZE);
                return;
            case HitCapMax:
                ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
                return;
            case HitCapClose:
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                return;
            case HitSummaryRestore:
                set_summary_mode(SummaryMode::None);
                return;
            case HitSummarySwitchMode:
                set_summary_mode(summary_mode_ == SummaryMode::Overview ? SummaryMode::Graph : SummaryMode::Overview);
                return;

            case HitRailToggle:
                toggle_rail_collapsed();
                return;

            case HitRailSplitter:
                if (double_click) {
                    rail_collapsed_ = false;
                    rail_width_ = 184.0f;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else {
                    drag_kind_ = DragKind::RailSplitter;
                    drag_start_x_ = x;
                    drag_orig_val_ = current_rail_width();
                    SetCapture(hwnd_);
                }
                return;

            case HitPerfSplitter:
                if (double_click) {
                    perf_left_width_ = 248.0f;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else {
                    drag_kind_ = DragKind::PerfSplitter;
                    drag_start_x_ = x;
                    drag_orig_val_ = perf_left_width_;
                    SetCapture(hwnd_);
                }
                return;

            case HitVScrollThumb:
                wheel_v_active_ = false;
                settings_scroll_.target = -1;
                drag_kind_ = DragKind::VScrollThumb;
                drag_start_y_ = y;
                drag_orig_val_ = scroll_offset_;
                SetCapture(hwnd_);
                return;

            case HitHScrollThumb:
                wheel_h_active_ = false;
                drag_kind_ = DragKind::HScrollThumb;
                drag_start_x_ = x;
                drag_orig_val_ = horiz_scroll_;
                SetCapture(hwnd_);
                return;

            case HitColDivider: {
                const bool is_det = (it->extra == 1);
                const int cid = it->param;
                if (double_click) {
                    reset_table_columns(is_det);
                    return;
                }
                if (cid >= 0 && cid < (is_det ? kDetColCount : kProcColCount)) {
                    drag_kind_ = is_det ? DragKind::DetColResize : DragKind::ProcColResize;
                    drag_col_id_ = cid;
                    drag_start_x_ = x;
                    drag_orig_val_ = is_det ? det_col_px_[cid] : proc_col_px_[cid];
                    SetCapture(hwnd_);
                }
                return;
            }

            case HitColumnHeader: {
                const bool is_det = (page_ == NavPage::Details);
                const int cid = it->param;
                const int slot = static_cast<int>(it->extra);
                if (slot == 0) {
                    if (is_det) {
                        if (details_sort_col_ == 0) details_sort_desc_ = !details_sort_desc_;
                        else { details_sort_col_ = 0; details_sort_desc_ = false; }
                        rebuild_details_sorted();
                    } else {
                        const core::SortColumn col = core::SortColumn::Name;
                        if (query_.sort_column == col) query_.sort_descending = !query_.sort_descending;
                        else { query_.sort_column = col; query_.sort_descending = false; }
                        rebuild_model();
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else {
                    // Non-Name column -> press-drag reorders, short click sorts on release!
                    drag_kind_ = is_det ? DragKind::DetColReorder : DragKind::ProcColReorder;
                    drag_col_id_ = cid;
                    drag_order_slot_ = slot;
                    drag_drop_slot_ = slot;
                    drag_moved_ = false;
                    drag_start_x_ = x;
                    drag_start_y_ = y;
                    SetCapture(hwnd_);
                }
                return;
            }

            case HitTabColHeader: {
                const int col = it->param;
                if (page_ == NavPage::AppHistory) {
                    if (history_sort_col_ == col) history_sort_desc_ = !history_sort_desc_;
                    else { history_sort_col_ = col; history_sort_desc_ = (col != 0); }
                    sort_history_indices();
                } else if (page_ == NavPage::Startup) {
                    if (startup_sort_col_ == col) startup_sort_desc_ = !startup_sort_desc_;
                    else { startup_sort_col_ = col; startup_sort_desc_ = false; }
                    sort_startup_indices();
                } else if (page_ == NavPage::Services) {
                    if (services_sort_col_ == col) services_sort_desc_ = !services_sort_desc_;
                    else { services_sort_col_ = col; services_sort_desc_ = (col == 2 || col == 3); }
                    sort_services_indices();
                } else if (page_ == NavPage::Users) {
                    if (users_sort_col_ == col) users_sort_desc_ = !users_sort_desc_;
                    else { users_sort_col_ = col; users_sort_desc_ = (col >= 2); }
                    sort_users_list();
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }

            case HitNavPage:
                pressed_hit_kind_ = 0;
                pressed_hit_param_ = -1;
                switch_page(static_cast<NavPage>(it->param), true);
                return;

            case HitSearchBox:
                set_search_focused(true);
                clicked_search = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitSearchClear:
                query_.search_text.clear();
                scroll_offset_ = 0.0f;
                rebuild_model();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitProcViewMode:
                proc_view_mode_ = static_cast<ProcessViewMode>(it->param);
                scroll_offset_ = 0.0f;
                rebuild_model();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitRunNewTask:
                core::open_run_new_task_dialog(hwnd_);
                return;

            case HitCategoryHeader:
                if (it->param >= 0 && it->param < 3) {
                    const uint32_t gidx = static_cast<uint32_t>(it->param);
                    start_list_expand_anim(1, gidx, {}, group_collapsed_[gidx]);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;

            case HitProcGroupChevron:
                if (it->param >= 0 && static_cast<size_t>(it->param) < grouped_rows_.size()) {
                    const std::string key = grouped_rows_[static_cast<size_t>(it->param)].group_key;
                    if (!key.empty()) {
                        start_list_expand_anim(0, 0, key, !is_group_expanded(key));
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                }
                return;

            case HitProcessRow:
                select_pid(it->extra);
                if (double_click && page_ == NavPage::Processes &&
                    it->param >= 0 && static_cast<size_t>(it->param) < grouped_rows_.size()) {
                    const auto& row = grouped_rows_[static_cast<size_t>(it->param)];
                    if (row.kind == ProcRowKind::GroupParent && !row.group_key.empty()) {
                        start_list_expand_anim(0, 0, row.group_key, !is_group_expanded(row.group_key));
                    }
                }
                set_search_focused(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitActionEndTask: on_command(CmdEndTask); return;
            case HitActionRestartExplorer: on_command(CmdRestartExplorer); return;
            case HitActionEndTree: on_command(CmdEndTree); return;
            case HitActionEcoMode: on_command(CmdEcoToggle); return;
            case HitActionOpenFolder: on_command(CmdOpenFolder); return;
            case HitActionAffinity: on_command(CmdSetAffinity); return;

            case HitPerfSelect: {
                pressed_hit_kind_ = 0;
                pressed_hit_param_ = -1;
                const PerfSelection next_res = unpack_perf_sel(it->param);
                if (double_click) {
                    perf_sel_ = next_res;
                    if (summary_mode_ == SummaryMode::None) {
                        set_summary_mode(SummaryMode::Overview);
                    } else {
                        set_summary_mode(SummaryMode::None);
                    }
                } else {
                    const PerfSelection old_res = perf_sel_;
                    if (old_res != next_res) {
                        start_perf_transition(old_res, next_res);
                        perf_sel_ = next_res;
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;
            }

            case HitPerfPaneArea:
                if (double_click) {
                    if (summary_mode_ == SummaryMode::None) {
                        set_summary_mode(SummaryMode::Graph);
                    } else {
                        set_summary_mode(SummaryMode::None);
                    }
                }
                return;

            case HitCpuGraphToggle:
                cpu_logical_grid_ = (it->param != 0);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitGpuEngineDropdown:
                show_gpu_engine_menu(it->param);
                return;

            case HitHistoryReset:
                app_history_.reset_baseline(snapshot_);
                rebuild_model();
                show_toast(i18n::tr_utf8(lang_, i18n::S::ToastHistoryReset));
                return;

            case HitStartupRow:
                selected_startup_idx_ = it->param;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitStartupToggle:
                if (selected_startup_idx_ >= 0 && static_cast<size_t>(selected_startup_idx_) < startup_apps_.size()) {
                    auto& e = startup_apps_[static_cast<size_t>(selected_startup_idx_)];
                    auto res = core::set_startup_app_enabled(e, !e.enabled);
                    show_toast(res.message, !res.ok);
                    if (res.ok) refresh_startup_list();
                }
                return;

            case HitUserChevron: {
                const uint32_t sid = static_cast<uint32_t>(it->param);
                const bool is_exp = (expanded_user_sids_.find(sid) != expanded_user_sids_.end());
                start_list_expand_anim(2, sid, {}, !is_exp);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }

            case HitUserRow: {
                selected_user_sid_ = it->param;
                if (double_click) {
                    const uint32_t sid = static_cast<uint32_t>(it->param);
                    const bool is_exp = (expanded_user_sids_.find(sid) != expanded_user_sids_.end());
                    start_list_expand_anim(2, sid, {}, !is_exp);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }

            case HitServiceRow:
                selected_service_idx_ = it->param;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitServiceStart: on_command(CmdSvcStart); return;
            case HitServiceStop: on_command(CmdSvcStop); return;
            case HitServiceRestart: on_command(CmdSvcRestart); return;
            case HitOpenServicesMmc: core::open_services_mmc(); return;
            case HitOpenResMon: core::open_resource_monitor(); return;

            case HitRefreshTab:
                if (page_ == NavPage::Startup) refresh_startup_list();
                else if (page_ == NavPage::Services) refresh_services_list();
                else if (page_ == NavPage::Users) refresh_users_list();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitToggleAlwaysOnTop:
                set_always_on_top(!always_on_top_);
                show_toast(i18n::tr_utf8(lang_, always_on_top_ ? i18n::S::ToastAlwaysOnTopOn : i18n::S::ToastAlwaysOnTopOff));
                return;

            case HitToggleMinToTray:
                minimize_to_tray_ = !minimize_to_tray_;
                if (minimize_to_tray_) update_tray_icon(true);
                else remove_tray_icon();
                show_toast(i18n::tr_utf8(lang_, minimize_to_tray_ ? i18n::S::ToastMinTrayOn : i18n::S::ToastMinTrayOff));
                return;

            case HitToggleAnimations:
                animations_enabled_ = !animations_enabled_;
                i18n::save_pref_u32(L"Animations", animations_enabled_ ? 1u : 0u);
                if (!animations_enabled_) {
                    rail_anim_active_ = false;
                    finish_page_transition();
                }
                show_toast(i18n::tr_utf8(lang_, animations_enabled_ ? i18n::S::ToastAnimOn : i18n::S::ToastAnimOff));
                return;

            case HitToggleSmoothGraphs:
                smooth_graphs_enabled_ = !smooth_graphs_enabled_;
                i18n::save_pref_u32(L"SmoothGraphs", smooth_graphs_enabled_ ? 1u : 0u);
                update_smooth_graph_pacer();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitToggleSmoothScroll:
                smooth_scroll_enabled_ = !smooth_scroll_enabled_;
                i18n::save_pref_u32(L"SmoothScroll", smooth_scroll_enabled_ ? 1u : 0u);
                if (!smooth_scroll_enabled_) {
                    wheel_v_active_ = false;
                    wheel_h_active_ = false;
                    wheel_perf_active_ = false;
                    update_anim_timer();
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitSettingsSection: {
                capturing_hotkey_idx_ = -1;
                wheel_v_active_ = false;
                const double now_ms = qpc_now_ms();
                settings_scroll_.jump(it->param, scroll_offset_, now_ms);
                if (!animations_enabled_) {
                    scroll_offset_ = settings_scroll_.advance(max_scroll_y_, now_ms, false);
                    settings_pill_y_ = static_cast<float>(it->param) * 38.0f;
                    settings_pill_target_sec_ = -1;
                }
                update_anim_timer();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            case HitRoutesExpand:
                if (taskmgr_owner_ != core::TaskManagerOwner::HyperTask) return;
                routes_expanded_ = !routes_expanded_;
                if (animations_enabled_) {
                    routes_expand_from_p_ = routes_expand_p_;
                    routes_expand_start_ms_ = qpc_now_ms();
                    routes_anim_active_ = true;
                } else {
                    routes_expand_p_ = routes_expanded_ ? 1.0f : 0.0f;
                    routes_anim_active_ = false;
                }
                update_anim_timer();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            case HitRoute: {
                const uint32_t bit = core::entry_bit(static_cast<core::TaskManagerEntry>(it->param / 2));
                const auto current = core::native_taskmgr_entries();
                const auto next = (it->param & 1) ? current | bit : current & ~bit;
                i18n::save_pref_u32(L"NativeTaskMgrEntries", next);
                native_entries_ = core::native_taskmgr_entries();
                if (native_entries_ != next) show_toast(i18n::tr_utf8(lang_, i18n::S::SaveFailed), true);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            case HitMetric: {
                const auto next = static_cast<uint32_t>(it->param);
                i18n::save_pref_u32(L"RailMetric", next);
                rail_metric_ = i18n::load_pref_u32(L"RailMetric", 0);
                if (rail_metric_ != next) show_toast(i18n::tr_utf8(lang_, i18n::S::SaveFailed), true);
                trigger_immediate_sample();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            case HitToggleReplaceTaskMgr: {
                const auto owner = core::taskmgr_owner();
                if (owner != taskmgr_owner_) {
                    taskmgr_owner_ = owner;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    return;
                }
                if (owner == core::TaskManagerOwner::Conflict) {
                    show_toast(i18n::tr_utf8(lang_, i18n::S::RouteConflict), true);
                    return;
                }
                const bool target = owner == core::TaskManagerOwner::Windows;
                if (target &&
                    MessageBoxW(hwnd_, L(i18n::S::RouteConfirm), L(i18n::S::SetReplaceTitle),
                                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
                auto res = core::set_taskmgr_replaced(target, hwnd_);
                taskmgr_owner_ = core::taskmgr_owner();
                if (taskmgr_owner_ != core::TaskManagerOwner::HyperTask && (routes_expanded_ || routes_expand_p_ > 0.0f)) {
                    routes_expanded_ = false;
                    if (animations_enabled_) {
                        routes_expand_from_p_ = routes_expand_p_;
                        routes_expand_start_ms_ = qpc_now_ms();
                        routes_anim_active_ = true;
                        update_anim_timer();
                    } else {
                        routes_expand_p_ = 0.0f;
                        routes_anim_active_ = false;
                    }
                }
                show_toast(res.message, !res.ok);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }

            case HitSetPermAdminMode: {
                const int target_i = std::clamp(it->param, 0, 2);
                const auto target = static_cast<core::PermanentAdminMode>(target_i);

                if (target == core::PermanentAdminMode::TelemetryService && !os_supports_etw_) {
                    show_toast(i18n::tr_utf8(lang_, i18n::S::MsgSvcWin8Required), true);
                    return;
                }
                if (target == core::PermanentAdminMode::SilentAdmin &&
                    account_elev_kind_ == core::AccountElevationKind::StandardUser) {
                    show_toast(i18n::tr_utf8(lang_, i18n::S::SetAdminStdAcctNote), false);
                    return;
                }

                const bool task_present = (silent_admin_task_state_ == core::TaskQueryState::Ready) ||
                                          (silent_admin_task_state_ == core::TaskQueryState::Unknown && silent_admin_enabled_);
                const bool any_installed = svc_installed_ || task_present;
                const bool svc_healthy = svc_installed_ && telemetry_svc_enabled_ &&
                                         svc_etw_state_ != core::TelemetryEtwState::Failed;
                const bool exact_match =
                    (target_i == 0 && !any_installed) ||
                    (target_i == 1 && svc_healthy && !task_present) ||
                    (target_i == 2 && !svc_installed_ && task_present && silent_admin_enabled_);
                if (exact_match) return;

                if (target == core::PermanentAdminMode::TelemetryService) {
                    const int ans = MessageBoxW(
                        hwnd_,
                        L(i18n::S::DlgSvcHelperBody),
                        L(i18n::S::DlgSvcHelperTitle),
                        MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2);
                    if (ans != IDYES) return;
                } else if (target == core::PermanentAdminMode::SilentAdmin) {
                    const int ans = MessageBoxW(
                        hwnd_,
                        L(i18n::S::DlgSilentAdminBody),
                        L(i18n::S::DlgSilentAdminTitle),
                        MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2);
                    if (ans != IDYES) return;
                }

                // Close any client SHM/event handles synchronously BEFORE restarting/switching the service
                core::close_telemetry_service_client_now();
                auto res = core::set_permanent_admin_mode(target, hwnd_);
                refresh_admin_settings_state();
                show_toast(res.message, !res.ok && res.win32_error != ERROR_CANCELLED);
                trigger_immediate_sample();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }

            case HitToggleShowAdminBanner:
                net_admin_banner_dismissed_ = !net_admin_banner_dismissed_;
                i18n::save_pref_u32(L"HideNetAdminBanner", net_admin_banner_dismissed_ ? 1u : 0u);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitOpenAdminSettings: {
                switch_page(NavPage::Settings, false);
                settings_scroll_.jump(SettingsScroll::Admin, 0, qpc_now_ms());
                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                admin_highlight_start_qpc_ = now.QuadPart;
                admin_highlight_active_ = true;
                update_anim_timer();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }

            case HitDismissNetBanner:
                net_admin_banner_dismissed_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitHideNetBannerForever:
                net_admin_banner_dismissed_ = true;
                i18n::save_pref_u32(L"HideNetAdminBanner", 1u);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitToggleExpandGroups:
                set_expand_groups_default(!expand_groups_by_default_);
                return;

            case HitToggleAutoUpdate:
                auto_update_enabled_ = !auto_update_enabled_;
                i18n::save_pref_u32(L"AutoUpdate", auto_update_enabled_ ? 1u : 0u);
                show_toast(i18n::tr_utf8(lang_, auto_update_enabled_ ? i18n::S::ToastAutoUpdateOn : i18n::S::ToastAutoUpdateOff));
                if (auto_update_enabled_) {
                    updater_.start_check(false, 200);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitCheckUpdateNow:
                show_toast(i18n::tr_utf8(lang_, i18n::S::ToastUpdateChecking));
                updater_.start_check(true, 0);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitApplyUpdateNow: {
                const auto st = updater_.status();
                const bool needs_admin = (st.state == core::UpdateState::ReadyNeedsAdmin);
                if (core::relaunch_to_apply_staged_update(hwnd_, needs_admin)) {
                    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                } else {
                    show_toast(i18n::tr_utf8(lang_, i18n::S::MsgAdminRestartFail), true);
                }
                return;
            }

            case HitHotkeyBind:
                capturing_hotkey_idx_ = (capturing_hotkey_idx_ == it->param) ? -1 : it->param;
                set_search_focused(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;

            case HitHotkeyReset:
                reset_hotkeys_to_default();
                return;

            case HitSetLang:
                set_language_choice(static_cast<i18n::LangChoice>(it->param));
                return;

            case HitRelaunchAdmin: {
                auto res = core::relaunch_self_as_admin(hwnd_, L"--elevated-relaunch");
                if (res.ok) {
                    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                } else {
                    show_toast(res.message, true);
                }
                return;
            }

            case HitSetThemeId:
                set_theme_id(static_cast<theme::ThemeId>(it->param));
                return;

            case HitSetStartPage:
                if (it->param >= 0 && it->param <= static_cast<int>(NavPage::Services)) {
                    default_start_page_ = static_cast<NavPage>(it->param);
                    i18n::save_pref_u32(L"StartPage", static_cast<uint32_t>(default_start_page_));
                    show_toast(i18n::tr_utf8(lang_, i18n::S::ToastStartPageSaved));
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return;

            case HitSetSpeedMs:
                if (it->param == 0) {
                    paused_.store(true);
                    show_toast(i18n::tr_utf8(lang_, i18n::S::ToastPaused));
                } else {
                    paused_.store(false);
                    refresh_ms_.store(static_cast<uint32_t>(it->param));
                    last_sample_qpc_ = 0;
                    trigger_immediate_sample();
                    {
                        char tbuf[128];
                        ht::win::fmt_a(tbuf, sizeof(tbuf), i18n::tr_utf8(lang_, i18n::S::ToastIntervalSetFmt), it->param);
                        show_toast(tbuf);
                    }
                }
                return;

            case HitTrimMemory:
                core::NtEngine::trim_self_working_set();
                trigger_immediate_sample();
                show_toast(i18n::tr_utf8(lang_, i18n::S::ToastMemTrimmed));
                return;

            default:
                break;
        }
    }

    if (!clicked_search && search_focused_) {
        set_search_focused(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::on_right_down(float x, float y) {
    if (summary_mode_ != SummaryMode::None) {
        show_perf_context_menu();
        return;
    }

    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (!point_in_rect(x, y, it->rect)) continue;
        if (it->kind == HitColumnHeader || it->kind == HitColDivider) {
            if (page_ == NavPage::Processes || page_ == NavPage::Details) {
                show_column_header_menu(page_ == NavPage::Details);
                return;
            }
        }
        if (it->kind == HitProcessRow) {
            select_pid(it->extra);
            InvalidateRect(hwnd_, nullptr, FALSE);
            show_process_context_menu(it->extra, page_ == NavPage::Details);
            return;
        }
        if (it->kind == HitServiceRow && it->param >= 0 && static_cast<size_t>(it->param) < services_.size()) {
            selected_service_idx_ = it->param;
            InvalidateRect(hwnd_, nullptr, FALSE);
            show_service_context_menu(services_[static_cast<size_t>(it->param)].pid);
            return;
        }
        if (it->kind == HitGpuEngineDropdown) {
            show_gpu_engine_menu(it->param);
            return;
        }
        if (it->kind == HitPerfSelect || it->kind == HitPerfPaneArea) {
            if (it->kind == HitPerfSelect) {
                perf_sel_ = unpack_perf_sel(it->param);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            show_perf_context_menu();
            return;
        }
    }
}

void AppWindow::show_gpu_engine_menu(int slot_idx) {
    if (slot_idx < 0 || slot_idx >= 4) return;
    gpu_menu_target_slot_ = slot_idx;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    const size_t gi = hw_specs_.gpus.empty() ? 0 : std::clamp<size_t>(static_cast<size_t>(std::max(0, perf_sel_.index)), 0, hw_specs_.gpus.size() - 1);
    const auto& engs = hw_specs_.gpus.empty() ? hw_specs_.gpu.engines : hw_specs_.gpus[gi].engines;
    const size_t gs = std::min<size_t>(gi, gpu_quad_slots_.size() - 1);
    const int cur_idx = gpu_quad_slots_[gs][static_cast<size_t>(slot_idx)];
    for (size_t i = 0; i < engs.size() && i < 40; ++i) {
        wchar_t wlbl[96]{};
        MultiByteToWideChar(CP_UTF8, 0, engs[i].label.c_str(), -1, wlbl, 96);
        wchar_t item[128];
        ht::win::fmt_w(item, 128, L"%ls  (%.0f%%)", wlbl, engs[i].util_percent);
        AppendMenuW(menu, MF_STRING | (static_cast<int>(i) == cur_idx ? MF_CHECKED : MF_UNCHECKED),
                    CmdGpuEngineBase + static_cast<UINT>(i), item);
    }
    if (engs.empty()) {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L(i18n::S::MenuGpuInitWait));
    }

    POINT pt{};
    GetCursorPos(&pt);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
}

void AppWindow::show_column_header_menu(bool details_table) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    if (!details_table) {
        const wchar_t* names[kProcColCount] = {
            L(i18n::S::ColName), L(i18n::S::ColStatus), L(i18n::S::ColCpu),
            L(i18n::S::ColMemory), L(i18n::S::ColDisk), L(i18n::S::ColNetwork),
            L(i18n::S::ColGpu), L(i18n::S::ColPid), L(i18n::S::ColThreads)
        };
        for (int i = 0; i < kProcColCount; ++i) {
            UINT fl = MF_STRING | (proc_col_vis_[i] ? MF_CHECKED : MF_UNCHECKED);
            if (i == 0) fl |= MF_GRAYED;
            AppendMenuW(menu, fl, CmdColProcBase + static_cast<UINT>(i), names[i]);
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        // Win11 TaskMgr "Resource values" (Values vs Percentages) submenu
        HMENU rv = CreatePopupMenu();
        HMENU rm = CreatePopupMenu();
        AppendMenuW(rm, MF_STRING | (!mem_as_percent_ ? MF_CHECKED : MF_UNCHECKED), CmdValMemValue, L(i18n::S::MenuValMemUnit));
        AppendMenuW(rm, MF_STRING | (mem_as_percent_ ? MF_CHECKED : MF_UNCHECKED), CmdValMemPct, L(i18n::S::MenuValPercent));
        AppendMenuW(rv, MF_POPUP, reinterpret_cast<UINT_PTR>(rm), L(i18n::S::MenuValMem));

        HMENU rd = CreatePopupMenu();
        AppendMenuW(rd, MF_STRING | (!disk_as_percent_ ? MF_CHECKED : MF_UNCHECKED), CmdValDiskValue, L(i18n::S::MenuValDiskUnit));
        AppendMenuW(rd, MF_STRING | (disk_as_percent_ ? MF_CHECKED : MF_UNCHECKED), CmdValDiskPct, L(i18n::S::MenuValPercent));
        AppendMenuW(rv, MF_POPUP, reinterpret_cast<UINT_PTR>(rd), L(i18n::S::MenuValDisk));

        HMENU rn = CreatePopupMenu();
        AppendMenuW(rn, MF_STRING | (!net_as_percent_ ? MF_CHECKED : MF_UNCHECKED), CmdValNetValue, L(i18n::S::MenuValNetUnit));
        AppendMenuW(rn, MF_STRING | (net_as_percent_ ? MF_CHECKED : MF_UNCHECKED), CmdValNetPct, L(i18n::S::MenuValPercent));
        AppendMenuW(rv, MF_POPUP, reinterpret_cast<UINT_PTR>(rn), L(i18n::S::MenuValNet));

        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(rv), L(i18n::S::MenuResourceValues));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, CmdColResetProc, L(i18n::S::MenuResetColumns));
    } else {
        const wchar_t* names[kDetColCount] = {
            L(i18n::S::ColImageName), L(i18n::S::ColPid), L(i18n::S::ColStatus),
            L(i18n::S::ColUserName), L(i18n::S::ColCpu), L(i18n::S::ColPrivateWs),
            L(i18n::S::ColCommitSize), L"GDI/USER", L(i18n::S::ColPriority),
            L(i18n::S::ColDescription)
        };
        for (int i = 0; i < kDetColCount; ++i) {
            UINT fl = MF_STRING | (det_col_vis_[i] ? MF_CHECKED : MF_UNCHECKED);
            if (i == 0) fl |= MF_GRAYED;
            AppendMenuW(menu, fl, CmdColDetBase + static_cast<UINT>(i), names[i]);
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, CmdColResetDet, L(i18n::S::MenuResetColumns));
    }

    POINT pt{};
    GetCursorPos(&pt);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
}

void AppWindow::show_perf_context_menu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING | (summary_mode_ == SummaryMode::Overview ? MF_CHECKED : MF_UNCHECKED),
                CmdPerfSummaryOverview, L(i18n::S::MenuPerfSummaryOverview));
    AppendMenuW(menu, MF_STRING | (summary_mode_ == SummaryMode::Graph ? MF_CHECKED : MF_UNCHECKED),
                CmdPerfSummaryGraph, L(i18n::S::MenuPerfSummaryGraph));
    if (summary_mode_ != SummaryMode::None) {
        AppendMenuW(menu, MF_STRING, CmdPerfExitSummary, L(i18n::S::MenuPerfExitSummary));
    }
    if (perf_sel_.kind == PerfKind::Cpu) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | (cpu_logical_grid_ ? MF_CHECKED : MF_UNCHECKED),
                    CmdPerfToggleCpuGrid, L(i18n::S::MenuPerfToggleCpuGrid));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CmdPerfCopySummary, L(i18n::S::MenuPerfCopySummary));

    POINT pt{};
    GetCursorPos(&pt);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
}

void AppWindow::show_process_context_menu(uint32_t pid, bool from_details) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    if (is_selected_explorer()) {
        AppendMenuW(menu, MF_STRING, CmdRestartExplorer, L(i18n::S::MenuRestartExplorer));
    } else {
        AppendMenuW(menu, MF_STRING, CmdEndTask, L(i18n::S::BtnEndTask));
        AppendMenuW(menu, MF_STRING, CmdEndTree, L(i18n::S::MenuEndTree));
    }
    if (!from_details) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, CmdExpandAllGroups, L(i18n::S::MenuExpandAll));
        AppendMenuW(menu, MF_STRING, CmdCollapseAllGroups, L(i18n::S::MenuCollapseAll));
        AppendMenuW(menu, MF_STRING | (expand_groups_by_default_ ? MF_CHECKED : MF_UNCHECKED),
                    CmdToggleDefaultExpand, L(i18n::S::MenuDefaultExpandGroups));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CmdEcoToggle, selected_details_.is_efficiency_mode ? L(i18n::S::MenuEcoOff) : L(i18n::S::MenuEcoOn));
    AppendMenuW(menu, MF_STRING, CmdSuspend, L(i18n::S::MenuSuspend));
    AppendMenuW(menu, MF_STRING, CmdResume, L(i18n::S::MenuResume));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    if (!from_details) {
        AppendMenuW(menu, MF_STRING, CmdGoToDetails, L(i18n::S::MenuGoToDetails));
    }

    HMENU prio = CreatePopupMenu();
    AppendMenuW(prio, MF_STRING, CmdPrioRealtime, L(i18n::S::PrioRealtime));
    AppendMenuW(prio, MF_STRING, CmdPrioHigh, L(i18n::S::PrioHigh));
    AppendMenuW(prio, MF_STRING, CmdPrioAboveNormal, L(i18n::S::PrioAboveNormal));
    AppendMenuW(prio, MF_STRING, CmdPrioNormal, L(i18n::S::PrioNormal));
    AppendMenuW(prio, MF_STRING, CmdPrioBelowNormal, L(i18n::S::PrioBelowNormal));
    AppendMenuW(prio, MF_STRING, CmdPrioIdle, L(i18n::S::PrioIdle));
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(prio), L(i18n::S::MenuSetPriority));
    AppendMenuW(menu, MF_STRING, CmdSetAffinity, L(i18n::S::MenuSetAffinity));

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CmdOpenFolder, L(i18n::S::MenuOpenFolder));
    AppendMenuW(menu, MF_STRING, CmdSearchOnline, L(i18n::S::MenuSearchOnline));
    AppendMenuW(menu, MF_STRING, CmdProperties, L(i18n::S::MenuProperties));
    AppendMenuW(menu, MF_STRING, CmdCopyPid, L(i18n::S::MenuCopyPid));

    POINT pt{};
    GetCursorPos(&pt);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    (void)pid;
}

void AppWindow::show_service_context_menu(uint32_t pid) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, CmdSvcStart, L(i18n::S::BtnStart));
    AppendMenuW(menu, MF_STRING, CmdSvcStop, L(i18n::S::BtnStop));
    AppendMenuW(menu, MF_STRING, CmdSvcRestart, L(i18n::S::BtnRestart));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, pid > 0 ? MF_STRING : (MF_STRING | MF_GRAYED), CmdSvcGoToDetails, L(i18n::S::MenuGoToDetails));
    POINT pt{};
    GetCursorPos(&pt);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
}

void AppWindow::on_command(UINT cmd_id) {
    if (cmd_id == CmdTrayRestore) { restore_from_tray(); return; }
    if (cmd_id == CmdTrayExit) { DestroyWindow(hwnd_); return; }
    if (cmd_id == CmdExpandAllGroups) { expand_or_collapse_all_groups(true); return; }
    if (cmd_id == CmdCollapseAllGroups) { expand_or_collapse_all_groups(false); return; }
    if (cmd_id == CmdToggleDefaultExpand) { set_expand_groups_default(!expand_groups_by_default_); return; }
    if (cmd_id == CmdPerfSummaryOverview) { set_summary_mode(SummaryMode::Overview); return; }
    if (cmd_id == CmdPerfSummaryGraph) { set_summary_mode(SummaryMode::Graph); return; }
    if (cmd_id == CmdPerfExitSummary) { set_summary_mode(SummaryMode::None); return; }
    if (cmd_id == CmdPerfToggleCpuGrid) {
        cpu_logical_grid_ = !cpu_logical_grid_;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (cmd_id == CmdPerfCopySummary) {
        char buf[512];
        ht::win::fmt_a(buf, sizeof(buf),
                      "CPU: %s (%.1f%%, %.2f GHz)\r\nRAM: %.1f / %.1f GB (%s %u MT/s)\r\nGPU 0: %s (%.0f%%)\r\nNPU 0: %s (%.0f%%)",
                      hw_specs_.cpu.brand_name.c_str(), snapshot_.sys.total_cpu_percent,
                      static_cast<double>(hw_specs_.cpu.current_mhz) / 1000.0,
                      static_cast<double>(snapshot_.sys.mem_used_bytes) / (1024.0 * 1024.0 * 1024.0),
                      static_cast<double>(snapshot_.sys.mem_total_bytes) / (1024.0 * 1024.0 * 1024.0),
                      hw_specs_.ram_hw.mem_type.c_str(), hw_specs_.ram_hw.speed_mts,
                      hw_specs_.gpu.available ? hw_specs_.gpu.name.c_str() : "N/A", hw_specs_.gpu.util_overall,
                      hw_specs_.npu.available ? hw_specs_.npu.name.c_str() : "N/A", hw_specs_.npu.util_percent);
        const bool ok = copy_text_to_clipboard(hwnd_, buf);
        show_toast(i18n::tr_utf8(lang_, ok ? i18n::S::ToastPerfCopied : i18n::S::CopyFailed), !ok);
        return;
    }

    if (cmd_id >= CmdGpuEngineBase && cmd_id < CmdGpuEngineBase + 50) {
        const int eng_idx = static_cast<int>(cmd_id - CmdGpuEngineBase);
        const size_t gi = hw_specs_.gpus.empty() ? 0 : std::clamp<size_t>(static_cast<size_t>(std::max(0, perf_sel_.index)), 0, hw_specs_.gpus.size() - 1);
        const auto& engs = hw_specs_.gpus.empty() ? hw_specs_.gpu.engines : hw_specs_.gpus[gi].engines;
        const size_t gs = std::min<size_t>(gi, gpu_quad_slots_.size() - 1);
        if (gpu_menu_target_slot_ >= 0 && gpu_menu_target_slot_ < 4 &&
            static_cast<size_t>(eng_idx) < engs.size()) {
            gpu_quad_slots_[gs][static_cast<size_t>(gpu_menu_target_slot_)] = eng_idx;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    if (cmd_id >= CmdColProcBase && cmd_id < CmdColProcBase + kProcColCount) {
        const int idx = static_cast<int>(cmd_id - CmdColProcBase);
        if (idx > 0) {
            proc_col_vis_[idx] = !proc_col_vis_[idx];
            if (idx == 5) net_col_visible_atomic_.store(proc_col_vis_[5], std::memory_order_relaxed);
            if (idx == 6) gpu_col_visible_atomic_.store(proc_col_vis_[6], std::memory_order_relaxed);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (cmd_id >= CmdColDetBase && cmd_id < CmdColDetBase + kDetColCount) {
        const int idx = static_cast<int>(cmd_id - CmdColDetBase);
        if (idx > 0) {
            det_col_vis_[idx] = !det_col_vis_[idx];
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (cmd_id == CmdColResetProc) { reset_table_columns(false); return; }
    if (cmd_id == CmdColResetDet) { reset_table_columns(true); return; }
    if (cmd_id == CmdValMemValue) { mem_as_percent_ = false; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (cmd_id == CmdValMemPct) { mem_as_percent_ = true; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (cmd_id == CmdValDiskValue) { disk_as_percent_ = false; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (cmd_id == CmdValDiskPct) { disk_as_percent_ = true; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (cmd_id == CmdValNetValue) { net_as_percent_ = false; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    if (cmd_id == CmdValNetPct) { net_as_percent_ = true; InvalidateRect(hwnd_, nullptr, FALSE); return; }

    if (cmd_id >= CmdSvcStart && cmd_id <= CmdSvcGoToDetails) {
        if (selected_service_idx_ < 0 || static_cast<size_t>(selected_service_idx_) >= services_.size()) {
            show_toast(i18n::tr_utf8(lang_, i18n::S::ToastSelectService), true);
            return;
        }
        const auto& svc = services_[static_cast<size_t>(selected_service_idx_)];
        if (cmd_id == CmdSvcGoToDetails) {
            jump_to_details_pid(svc.pid);
            return;
        }
        core::ServiceAction act = (cmd_id == CmdSvcStart) ? core::ServiceAction::Start
                                                          : (cmd_id == CmdSvcStop ? core::ServiceAction::Stop : core::ServiceAction::Restart);
        auto res = core::control_windows_service(svc.name, act);
        show_toast(res.message, !res.ok);
        if (res.ok) refresh_services_list();
        return;
    }

    if (selected_pid_ == 0 && cmd_id >= CmdEndTask && cmd_id <= CmdPrioIdle) {
        show_toast(i18n::tr_utf8(lang_, i18n::S::ToastSelectProcess), true);
        return;
    }

    const char* cur_name = "";
    for (const auto& p : snapshot_.processes) {
        if (p.pid == selected_pid_) { cur_name = p.name; break; }
    }

    core::ProcessActionResult res{};
    switch (cmd_id) {
        case CmdRestartExplorer: res = core::restart_explorer_process(selected_pid_); break;
        case CmdEndTask:
            res = core::is_explorer_process_name(cur_name) ? core::restart_explorer_process(selected_pid_)
                                                           : core::terminate_process(selected_pid_);
            break;
        case CmdEndTree: res = core::terminate_process_tree(selected_pid_, snapshot_); break;
        case CmdEcoToggle: {
            const bool enable = !selected_details_.is_efficiency_mode;
            res = core::set_efficiency_mode(selected_pid_, enable);
            if (res.ok) {
                engine_.mark_efficiency_pid(selected_pid_, enable);
                meta_cache_.invalidate_pid(selected_pid_);
            }
            break;
        }
        case CmdSuspend: res = core::suspend_process(selected_pid_); break;
        case CmdResume: res = core::resume_process(selected_pid_); break;
        case CmdGoToDetails: jump_to_details_pid(selected_pid_); return;
        case CmdSetAffinity: res = core::show_affinity_dialog(hwnd_, selected_pid_, cur_name); break;
        case CmdOpenFolder: res = core::open_file_location(selected_pid_); break;
        case CmdSearchOnline: res = core::search_process_online(cur_name); break;
        case CmdProperties: res = core::show_file_properties(hwnd_, selected_pid_); break;
        case CmdCopyPid:
            if (!copy_text_to_clipboard(hwnd_, std::to_string(selected_pid_))) {
                show_toast(i18n::tr_utf8(lang_, i18n::S::CopyFailed), true);
                return;
            }
            {
                char tbuf[128];
                ht::win::fmt_a(tbuf, sizeof(tbuf), i18n::tr_utf8(lang_, i18n::S::ToastCopiedPidFmt), selected_pid_);
                show_toast(tbuf);
            }
            return;
        case CmdPrioRealtime: res = core::set_process_priority(selected_pid_, core::ProcessPriority::Realtime); meta_cache_.invalidate_pid(selected_pid_); break;
        case CmdPrioHigh: res = core::set_process_priority(selected_pid_, core::ProcessPriority::High); meta_cache_.invalidate_pid(selected_pid_); break;
        case CmdPrioAboveNormal: res = core::set_process_priority(selected_pid_, core::ProcessPriority::AboveNormal); meta_cache_.invalidate_pid(selected_pid_); break;
        case CmdPrioNormal: res = core::set_process_priority(selected_pid_, core::ProcessPriority::Normal); engine_.mark_efficiency_pid(selected_pid_, false); meta_cache_.invalidate_pid(selected_pid_); break;
        case CmdPrioBelowNormal: res = core::set_process_priority(selected_pid_, core::ProcessPriority::BelowNormal); meta_cache_.invalidate_pid(selected_pid_); break;
        case CmdPrioIdle: res = core::set_process_priority(selected_pid_, core::ProcessPriority::Idle); meta_cache_.invalidate_pid(selected_pid_); break;
        default: return;
    }

    if (!res.message.empty()) show_toast(res.message, !res.ok);
    if (res.ok) {
        trigger_immediate_sample();
        select_pid(selected_pid_);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AppWindow::on_mouse_wheel(int delta, bool shift_down) {
    const float steps = static_cast<float>(delta) / 120.0f;
    const bool scroll_perf_cards = (summary_mode_ == SummaryMode::Overview) ||
                                   (summary_mode_ == SummaryMode::None && page_ == NavPage::Performance &&
                                    point_in_rect(hover_x_, hover_y_, perf_left_pane_rect_));
    if (scroll_perf_cards) {
        if (perf_cards_max_scroll_ > 0.0f) {
            if (smooth_scroll_enabled_) {
                const float base = wheel_perf_active_ ? wheel_perf_target_ : perf_cards_scroll_y_;
                wheel_perf_target_ = std::clamp(base - steps * 82.0f, 0.0f, perf_cards_max_scroll_);
                wheel_perf_active_ = true;
                wheel_last_ms_ = qpc_now_ms();
                update_anim_timer();
            } else {
                perf_cards_scroll_y_ = std::clamp(perf_cards_scroll_y_ - steps * 68.0f, 0.0f, perf_cards_max_scroll_);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        return;
    }
    if (summary_mode_ != SummaryMode::None) return;

    if (shift_down && max_scroll_x_ > 0.0f) {
        if (smooth_scroll_enabled_) {
            const float base = wheel_h_active_ ? wheel_h_target_ : horiz_scroll_;
            wheel_h_target_ = std::clamp(base - steps * 64.0f, 0.0f, max_scroll_x_);
            wheel_h_active_ = true;
            wheel_last_ms_ = qpc_now_ms();
            update_anim_timer();
        } else {
            horiz_scroll_ = std::clamp(horiz_scroll_ - steps * 48.0f, 0.0f, max_scroll_x_);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    if (settings_scroll_.target >= 0) {
        settings_scroll_.target = -1;
        update_anim_timer();
    }
    if (max_scroll_y_ <= 0.0f) return;
    if (smooth_scroll_enabled_) {
        const float base = wheel_v_active_ ? wheel_v_target_ : scroll_offset_;
        wheel_v_target_ = std::clamp(base - steps * (kRowHeight * 3.4f), 0.0f, max_scroll_y_);
        wheel_v_active_ = true;
        wheel_last_ms_ = qpc_now_ms();
        update_anim_timer();
    } else {
        scroll_offset_ = std::clamp(scroll_offset_ - steps * (kRowHeight * 3.0f), 0.0f, max_scroll_y_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::on_key_down(WPARAM vk) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

    // Interactive shortcut capture mode in Settings
    if (capturing_hotkey_idx_ >= 0 && capturing_hotkey_idx_ < static_cast<int>(HotkeyAction::Count)) {
        if (vk == VK_ESCAPE) {
            capturing_hotkey_idx_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) {
            return;
        }
        const uint32_t mods = (ctrl ? 1u : 0u) | (shift ? 2u : 0u) | (alt ? 4u : 0u);
        hotkeys_[capturing_hotkey_idx_] = (mods << 16) | static_cast<uint32_t>(vk & 0xFFFFu);
        save_hotkey(static_cast<HotkeyAction>(capturing_hotkey_idx_));
        capturing_hotkey_idx_ = -1;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (ctrl && vk == 'F' && summary_mode_ == SummaryMode::None && search_rect_.width() > 0) {
        set_search_focused(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (vk == VK_ESCAPE) {
        if (summary_mode_ != SummaryMode::None) {
            set_summary_mode(SummaryMode::None);
            return;
        }
        if (search_focused_ && !query_.search_text.empty()) {
            query_.search_text.clear();
            rebuild_model();
        }
        set_search_focused(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (!search_focused_) {
        const uint32_t mods = (ctrl ? 1u : 0u) | (shift ? 2u : 0u) | (alt ? 4u : 0u);
        const uint32_t chord = (mods << 16) | static_cast<uint32_t>(vk & 0xFFFFu);

        if (chord == hotkeys_[static_cast<size_t>(HotkeyAction::RefreshNow)]) {
            trigger_immediate_sample();
            if (page_ == NavPage::Startup) refresh_startup_list();
            else if (page_ == NavPage::Services) refresh_services_list();
            else if (page_ == NavPage::Users) refresh_users_list();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (chord == hotkeys_[static_cast<size_t>(HotkeyAction::PauseResume)]) {
            const bool p = !paused_.load();
            paused_.store(p);
            update_smooth_graph_pacer();
            show_toast(i18n::tr_utf8(lang_, p ? i18n::S::ToastPaused : i18n::S::ToastResumed));
            return;
        }
        if (chord == hotkeys_[static_cast<size_t>(HotkeyAction::ToggleRail)] && summary_mode_ == SummaryMode::None) {
            toggle_rail_collapsed();
            return;
        }
        if (chord == hotkeys_[static_cast<size_t>(HotkeyAction::ToggleOverview)] && page_ == NavPage::Performance) {
            set_summary_mode(summary_mode_ == SummaryMode::None ? SummaryMode::Overview : SummaryMode::None);
            return;
        }
        if (chord == hotkeys_[static_cast<size_t>(HotkeyAction::ToggleGraph)] && page_ == NavPage::Performance) {
            set_summary_mode(summary_mode_ == SummaryMode::Graph ? SummaryMode::None : SummaryMode::Graph);
            return;
        }
        if (chord == hotkeys_[static_cast<size_t>(HotkeyAction::ToggleAnim)] && summary_mode_ == SummaryMode::None) {
            animations_enabled_ = !animations_enabled_;
            i18n::save_pref_u32(L"Animations", animations_enabled_ ? 1u : 0u);
            if (!animations_enabled_) {
                rail_anim_active_ = false;
                finish_page_transition();
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (vk == VK_DELETE && summary_mode_ == SummaryMode::None && selected_pid_ > 0 &&
            (page_ == NavPage::Processes || page_ == NavPage::Details || page_ == NavPage::Users)) {
            on_command(is_selected_explorer() ? CmdRestartExplorer : CmdEndTask);
            return;
        }
        if (mods == 0 && vk >= '1' && vk <= '8') {
            switch_page(static_cast<NavPage>(vk - '1'));
            return;
        }
        if (mods == 0 && vk == 'G' && page_ == NavPage::Performance && perf_sel_.kind == PerfKind::Cpu) {
            cpu_logical_grid_ = !cpu_logical_grid_;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (mods == 0 && vk == 'T') {
            set_theme_id(theme::next_theme(theme_id_));
            return;
        }
    }
}

void AppWindow::on_char(wchar_t ch) {
    if (!search_focused_ || summary_mode_ != SummaryMode::None) return;
    if (ch == L'\b') {
        if (!query_.search_text.empty()) {
            query_.search_text.pop_back();
            scroll_offset_ = 0.0f;
            rebuild_model();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }
    if (ch >= 32 && ch < 127 && query_.search_text.size() < 48) {
        query_.search_text.push_back(static_cast<char>(ch));
        scroll_offset_ = 0.0f;
        rebuild_model();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void AppWindow::draw_vertical_scrollbar(const theme::SemanticTheme& t, RectF track, float content_h, float view_h) {
    max_scroll_y_ = std::max(0.0f, content_h - view_h);
    scroll_offset_ = std::clamp(scroll_offset_, 0.0f, max_scroll_y_);
    vscroll_track_ = track;
    if (max_scroll_y_ <= 0.5f) return;

    renderer_.fill_rect(track, theme::blend_over(theme::with_alpha(t.surface_subtle, 0.45f), t.surface_card));
    const float th = track.height();
    const float thumb_h = std::clamp(th * (view_h / std::max(1.0f, content_h)), 26.0f, th);
    const float ty = track.top + (scroll_offset_ / max_scroll_y_) * (th - thumb_h);
    const RectF thumb = make_rect(track.left + 2.0f, ty + 1.0f, track.right - 2.0f, ty + thumb_h - 1.0f);
    const bool active = (drag_kind_ == DragKind::VScrollThumb) || point_in_rect(hover_x_, hover_y_, thumb);
    renderer_.fill_rounded_rect(thumb, 3.0f, active ? t.accent : t.text_muted);
    add_hit(make_rect(track.left - 2.0f, thumb.top, track.right + 2.0f, thumb.bottom), HitVScrollThumb);
}

void AppWindow::draw_horizontal_scrollbar(const theme::SemanticTheme& t, RectF track, float content_w, float view_w) {
    max_scroll_x_ = std::max(0.0f, content_w - view_w);
    horiz_scroll_ = std::clamp(horiz_scroll_, 0.0f, max_scroll_x_);
    hscroll_track_ = track;
    if (max_scroll_x_ <= 0.5f) return;

    renderer_.fill_rect(track, theme::blend_over(theme::with_alpha(t.surface_subtle, 0.45f), t.surface_card));
    const float tw = track.width();
    const float thumb_w = std::clamp(tw * (view_w / std::max(1.0f, content_w)), 32.0f, tw);
    const float tx = track.left + (horiz_scroll_ / max_scroll_x_) * (tw - thumb_w);
    const RectF thumb = make_rect(tx + 1.0f, track.top + 2.0f, tx + thumb_w - 1.0f, track.bottom - 2.0f);
    const bool active = (drag_kind_ == DragKind::HScrollThumb) || point_in_rect(hover_x_, hover_y_, thumb);
    renderer_.fill_rounded_rect(thumb, 3.0f, active ? t.accent : t.text_muted);
    add_hit(make_rect(thumb.left, track.top - 2.0f, thumb.right, track.bottom + 2.0f), HitHScrollThumb);
}

void AppWindow::on_paint(HDC hdc, bool full_present) {
    full_paint_pending_.store(false, std::memory_order_release);
    const auto t = current_render_theme();

    // Fast animation frame path (frames 2..N) for NavPage & PerfHardware smooth crossfade+slide:
    // ZERO full-window clear, ZERO text/table redraw, single-pass runtime-AVX2 blend!
    if (summary_mode_ == SummaryMode::None && anim_active_ && !rail_anim_active_ &&
        !anim_need_to_capture_ && renderer_.has_transition_buffers()) {
        if (renderer_.begin_animation_frame()) {
            const RectF region = anim_region_;
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            const float t_lin = std::clamp(
                static_cast<float>((static_cast<double>(now.QuadPart - anim_start_qpc_) / anim_qpc_freq_ms_) / anim_duration_ms_),
                0.0f, 1.0f);
            const float eased_raw = Renderer::eval_cubic_bezier(0.23f, 1.0f, 0.32f, 1.0f, t_lin);
            const bool done = (t_lin >= 0.999f || eased_raw >= 0.996f);
            const float eased_content = done ? 1.0f : eased_raw;

            if (anim_kind_ == TransitionKind::NavPage) {
                const float eased_pill = done ? 1.0f : Renderer::eval_cubic_bezier(0.32f, 0.72f, 0.0f, 1.0f, t_lin);
                anim_pill_cur_y_ = anim_pill_from_y_ + (anim_pill_to_y_ - anim_pill_from_y_) * eased_pill;
                renderer_.restore_transition_rail_strip();
                if (done) {
                    renderer_.fill_rounded_rect(
                        make_rect(9.0f, anim_pill_to_y_ + 8.0f, 12.0f, anim_pill_to_y_ + 28.0f), 2.0f, t.accent);
                } else {
                    renderer_.fill_rounded_rect(
                        make_rect(9.0f, anim_pill_cur_y_ + 7.0f, 12.2f, anim_pill_cur_y_ + 29.0f), 2.0f, t.accent);
                }
            }

            renderer_.composite_page_transition(region, eased_content, anim_direction_, t, done);
            renderer_.end_animation_frame(hdc, region, full_present);
            if (done) {
                // Pixel-perfect final frame already blitted; VirtualFree temporary buffers immediately -> 0 KB idle RAM!
                anim_active_ = false;
                anim_need_to_capture_ = false;
                anim_kind_ = TransitionKind::None;
                renderer_.release_transition_buffers();
                update_anim_timer();
                update_smooth_graph_pacer();
                if (pending_perf_trim_ && page_ != NavPage::Performance) {
                    pending_perf_trim_ = false;
                    core::NtEngine::trim_self_working_set();
                }
                if (page_ == NavPage::Performance || summary_mode_ != SummaryMode::None || snapshot_deferred_during_anim_) {
                    snapshot_deferred_during_anim_ = false;
                    full_paint_pending_.store(true, std::memory_order_release);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return;
        }
    }

    const bool want_gpu_charts = !full_present && smooth_graphs_enabled_ && !anim_active_ && !rail_anim_active_ &&
                                 (page_ == NavPage::Performance || summary_mode_ != SummaryMode::None);
    renderer_.set_gpu_graphs_wanted(want_gpu_charts);
    renderer_.set_smooth_graph_state(smooth_graphs_enabled_, current_smooth_frac(), smooth_seq_);

    if (!renderer_.begin_draw(t)) return;

    hits_.clear();
    list_viewport_ = RectF{0, 0, 0, 0};
    search_rect_ = RectF{0, 0, 0, 0};
    summary_btn1_rect_ = RectF{0, 0, 0, 0};
    summary_btn2_rect_ = RectF{0, 0, 0, 0};
    max_scroll_y_ = 0.0f;
    max_scroll_x_ = 0.0f;

    const float w = renderer_.width();
    const float h = renderer_.height();

    if (summary_mode_ != SummaryMode::None) {
        draw_summary_view(t, w, h);
    } else {
        const float rw = current_rail_width();
        const RectF content = make_rect(rw + 12.0f, kTitleBarHeight + 8.0f, w - 12.0f, h - 10.0f);

        float eased_content = 1.0f;
        if (anim_active_) {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            const float t_lin = std::clamp(
                static_cast<float>((static_cast<double>(now.QuadPart - anim_start_qpc_) / anim_qpc_freq_ms_) / anim_duration_ms_),
                0.0f, 1.0f);
            // Smooth ease-out cubic-bezier(0.23, 1, 0.32, 1) for simultaneous crossfade + subtle directional slide
            eased_content = Renderer::eval_cubic_bezier(0.23f, 1.0f, 0.32f, 1.0f, t_lin);
            if (anim_kind_ == TransitionKind::NavPage) {
                const float eased_pill = Renderer::eval_cubic_bezier(0.32f, 0.72f, 0.0f, 1.0f, t_lin);
                anim_pill_cur_y_ = anim_pill_from_y_ + (anim_pill_to_y_ - anim_pill_from_y_) * eased_pill;
            }
        }

        draw_titlebar(t, w);
        draw_nav_rail(t, rw, h);

        auto render_active_page = [&]() {
            switch (page_) {
                case NavPage::Processes: draw_processes_page(t, content); break;
                case NavPage::Performance: draw_performance_page(t, content); break;
                case NavPage::AppHistory: draw_app_history_page(t, content); break;
                case NavPage::Startup: draw_startup_page(t, content); break;
                case NavPage::Users: draw_users_page(t, content); break;
                case NavPage::Details: draw_details_page(t, content); break;
                case NavPage::Services: draw_services_page(t, content); break;
                case NavPage::Settings: draw_settings_page(t, content); break;
            }
        };

        if (anim_active_ && !rail_anim_active_) {
            const RectF region = (anim_kind_ == TransitionKind::PerfHardware) ? perf_right_pane_rect(w, h) : content;
            anim_region_ = region;
            if (anim_need_to_capture_) {
                if (anim_kind_ == TransitionKind::NavPage) {
                    renderer_.capture_transition_rail_strip(make_rect(7.0f, kTitleBarHeight + 40.0f, 15.0f, h - 8.0f));
                }
                render_active_page();
                renderer_.capture_transition_to(region);
                anim_need_to_capture_ = false;
                // Re-anchor animation clock AFTER first-frame layout/capture so frame 1 never skips ahead!
                LARGE_INTEGER now_t{};
                QueryPerformanceCounter(&now_t);
                anim_start_qpc_ = now_t.QuadPart;
                eased_content = 0.0f;
                if (anim_kind_ == TransitionKind::NavPage) {
                    anim_pill_cur_y_ = anim_pill_from_y_;
                }
            }
            if (anim_kind_ == TransitionKind::NavPage) {
                renderer_.fill_rounded_rect(
                    make_rect(9.0f, anim_pill_cur_y_ + 7.0f, 12.2f, anim_pill_cur_y_ + 29.0f), 2.0f, t.accent);
            }
            if (renderer_.has_transition_buffers()) {
                renderer_.composite_page_transition(region, eased_content, anim_direction_, t, false);
            } else {
                render_active_page();
            }
        } else {
            render_active_page();
        }
    }

    if (!toast_text_.empty() && GetTickCount64() < toast_expire_tick_) {
        const float tw = std::min(380.0f, w - 24.0f);
        const RectF tr = make_rect(w - tw - 12.0f, h - 42.0f, w - 12.0f, h - 12.0f);
        renderer_.fill_rounded_rect(tr, 8.0f, t.surface_elevated);
        renderer_.stroke_rounded_rect(tr, 8.0f, toast_is_error_ ? t.danger : t.accent, 1.2f);
        renderer_.draw_text_utf8(toast_text_, make_rect(tr.left + 12.0f, tr.top, tr.right - 12.0f, tr.bottom),
                                 toast_is_error_ ? t.danger : t.text_primary, FontStyle::SmallBold);
    }

    renderer_.end_draw(hdc, full_present);
    first_paint_completed_ = true;

    if (bench_mode_) {
        if (bench_first_paint_qpc_ == 0 && !snapshot_.processes.empty()) {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            bench_first_paint_qpc_ = now.QuadPart;
        }
        maybe_finish_startup_bench();
    }
}

// =================================================================================================
// UNIFIED WIN11 NATIVE TITLEBAR (Custom Branded Icon + Search + Caption Buttons)
// =================================================================================================
void AppWindow::draw_titlebar(const theme::SemanticTheme& t, float w) {
    renderer_.fill_rect(make_rect(0, 0, w, kTitleBarHeight), t.rail_bg);
    renderer_.draw_line(0, kTitleBarHeight - 1.0f, w, kTitleBarHeight - 1.0f, t.border_subtle, 1.0f);

    if (app_icon_small_) {
        renderer_.draw_hicon(app_icon_small_, make_rect(12.0f, 10.0f, 32.0f, 30.0f));
    } else {
        renderer_.draw_icon(theme::lucide::IconId::Activity, make_rect(14.0f, 13.0f, 30.0f, 29.0f), t.accent, 1.85f);
    }
    const wchar_t* app_title = L(i18n::S::AppTitle);
    const float title_w = std::ceil(renderer_.measure_text_width(app_title, FontStyle::BodyMedium));
    const float title_left = 40.0f;
    const float title_right = title_left + title_w + 4.0f;
    renderer_.draw_text(app_title, make_rect(title_left, 0.0f, title_right, kTitleBarHeight), t.text_primary, FontStyle::BodyMedium);

    float left_end_x = title_right;
    if (is_admin_) {
        const wchar_t* badge_txt = L(i18n::S::AdminBadge);
        const float badge_w = std::ceil(renderer_.measure_text_width(badge_txt, FontStyle::SmallBold)) + 16.0f;
        const float bx = title_right + 6.0f;
        renderer_.draw_pill(make_rect(bx, 11.0f, bx + badge_w, kTitleBarHeight - 11.0f),
                            badge_txt, theme::with_alpha(t.accent, 0.16f), t.accent, FontStyle::SmallBold);
        left_end_x = bx + badge_w;
    }

    const float bw = 46.0f;
    cap_close_rect_ = make_rect(w - bw, 0.0f, w, kTitleBarHeight - 1.0f);
    cap_max_rect_ = make_rect(w - bw * 2.0f, 0.0f, w - bw, kTitleBarHeight - 1.0f);
    cap_min_rect_ = make_rect(w - bw * 3.0f, 0.0f, w - bw * 2.0f, kTitleBarHeight - 1.0f);
    cap_pin_rect_ = make_rect(w - bw * 4.0f, 0.0f, w - bw * 3.0f, kTitleBarHeight - 1.0f);

    const bool hov_pin = point_in_rect(hover_x_, hover_y_, cap_pin_rect_);
    const bool hov_min = point_in_rect(hover_x_, hover_y_, cap_min_rect_);
    const bool hov_max = point_in_rect(hover_x_, hover_y_, cap_max_rect_);
    const bool hov_cls = point_in_rect(hover_x_, hover_y_, cap_close_rect_);
    const bool prs_pin = is_pressed(HitCapPin);
    const bool prs_min = is_pressed(HitCapMin);
    const bool prs_max = is_pressed(HitCapMax);
    const bool prs_cls = is_pressed(HitCapClose);

    if (prs_pin) renderer_.fill_rect(cap_pin_rect_, t.surface_selected);
    else if (hov_pin) renderer_.fill_rect(cap_pin_rect_, t.surface_hover);
    else if (always_on_top_) renderer_.fill_rect(cap_pin_rect_, theme::with_alpha(t.accent, 0.16f));
    if (prs_min) renderer_.fill_rect(cap_min_rect_, t.surface_selected);
    else if (hov_min) renderer_.fill_rect(cap_min_rect_, t.surface_hover);
    if (prs_max) renderer_.fill_rect(cap_max_rect_, t.surface_selected);
    else if (hov_max) renderer_.fill_rect(cap_max_rect_, t.surface_hover);
    if (prs_cls) renderer_.fill_rect(cap_close_rect_, theme::Color{0.62f, 0.12f, 0.08f, 1.0f});
    else if (hov_cls) renderer_.fill_rect(cap_close_rect_, theme::Color{0.77f, 0.17f, 0.11f, 1.0f});

    const float cy = kTitleBarHeight * 0.5f;
    const float pcx = (cap_pin_rect_.left + cap_pin_rect_.right) * 0.5f;
    const theme::Color pin_col = always_on_top_ ? t.accent : (hov_pin ? t.text_primary : t.text_secondary);
    renderer_.draw_icon(theme::lucide::IconId::Pin, make_rect(pcx - 7.0f, cy - 7.0f, pcx + 7.0f, cy + 7.0f), pin_col, 1.5f);
    if (always_on_top_) {
        renderer_.fill_rect(make_rect(cap_pin_rect_.left + 12.0f, cap_pin_rect_.bottom - 2.0f, cap_pin_rect_.right - 12.0f, cap_pin_rect_.bottom), t.accent);
    }
    renderer_.draw_line(cap_min_rect_.left + 18.0f, cy, cap_min_rect_.right - 18.0f, cy, t.text_primary, 1.15f);
    const float mx = cap_max_rect_.left + 18.0f;
    if (IsZoomed(hwnd_)) {
        renderer_.stroke_rounded_rect(make_rect(mx + 2.0f, cy - 6.0f, mx + 10.0f, cy + 2.0f), 1.0f, t.text_secondary, 1.0f);
        renderer_.fill_rect(make_rect(mx, cy - 4.0f, mx + 8.0f, cy + 4.0f), hov_max ? t.surface_hover : t.rail_bg);
        renderer_.stroke_rounded_rect(make_rect(mx, cy - 4.0f, mx + 8.0f, cy + 4.0f), 1.0f, t.text_primary, 1.0f);
    } else {
        renderer_.stroke_rounded_rect(make_rect(mx, cy - 5.0f, mx + 10.0f, cy + 5.0f), 1.0f, t.text_primary, 1.0f);
    }
    const float cx = cap_close_rect_.left + 18.0f;
    const theme::Color x_col = hov_cls ? theme::Color{1.0f, 1.0f, 1.0f, 1.0f} : t.text_primary;
    renderer_.draw_line(cx, cy - 5.0f, cx + 10.0f, cy + 5.0f, x_col, 1.25f);
    renderer_.draw_line(cx + 10.0f, cy - 5.0f, cx, cy + 5.0f, x_col, 1.25f);

    add_hit(cap_pin_rect_, HitCapPin);
    add_hit(cap_min_rect_, HitCapMin);
    add_hit(cap_max_rect_, HitCapMax);
    add_hit(cap_close_rect_, HitCapClose);

    const float max_search_right = cap_pin_rect_.left - 18.0f;
    const float min_search_left = std::max(current_rail_width() + 12.0f, left_end_x + 12.0f);
    const float avail_w = max_search_right - min_search_left;
    if (avail_w >= 200.0f && page_ != NavPage::Settings && page_ != NavPage::Performance) {
        const float search_w = std::clamp(w * 0.36f, 200.0f, std::min(440.0f, avail_w));
        const float search_x = std::clamp((w - search_w) * 0.5f, min_search_left, max_search_right - search_w);
        search_rect_ = make_rect(search_x, 6.0f, search_x + search_w, kTitleBarHeight - 7.0f);

        renderer_.fill_rounded_rect(search_rect_, 6.0f, t.input_bg);
        renderer_.stroke_rounded_rect(search_rect_, 6.0f, search_focused_ ? t.border_strong : t.border_subtle, search_focused_ ? 1.5f : 1.0f);
        renderer_.draw_icon(theme::lucide::IconId::Search,
                            make_rect(search_rect_.left + 9.0f, search_rect_.top + 8.0f, search_rect_.left + 21.0f, search_rect_.top + 20.0f),
                            search_focused_ ? t.accent : t.text_muted, 1.65f);
        if (query_.search_text.empty()) {
            renderer_.draw_text(search_focused_ ? L(i18n::S::SearchHintActive) : L(i18n::S::SearchHint),
                                make_rect(search_rect_.left + 28.0f, search_rect_.top, search_rect_.right - 10.0f, search_rect_.bottom),
                                t.text_muted, FontStyle::Small);
        } else {
            std::string shown = query_.search_text + (search_focused_ ? "|" : "");
            renderer_.draw_text_utf8(shown, make_rect(search_rect_.left + 28.0f, search_rect_.top, search_rect_.right - 26.0f, search_rect_.bottom),
                                     t.text_primary, FontStyle::Body);
            const RectF clr = make_rect(search_rect_.right - 22.0f, search_rect_.top + 6.0f, search_rect_.right - 6.0f, search_rect_.bottom - 6.0f);
            const bool clr_hov = point_in_rect(hover_x_, hover_y_, clr);
            const bool clr_prs = is_pressed(HitSearchClear);
            if (clr_hov || clr_prs) {
                renderer_.fill_rounded_rect(clr, 8.0f, clr_prs ? t.surface_selected : t.surface_hover);
            }
            renderer_.draw_icon(theme::lucide::IconId::CircleX, clr, (clr_hov || clr_prs) ? t.text_primary : t.text_muted, 1.6f);
            add_hit(clr, HitSearchClear);
        }
        add_hit(search_rect_, HitSearchBox);
    }
}

// =================================================================================================
// COLLAPSIBLE LEFT NAVIGATION RAIL (Full Mode <-> Icon-Only 52 DIP Mode!)
// =================================================================================================
void AppWindow::draw_nav_rail(const theme::SemanticTheme& t, float w, float h) {
    renderer_.fill_rect(make_rect(0, kTitleBarHeight, w, h), t.rail_bg);
    renderer_.draw_line(w, kTitleBarHeight, w, h, t.border_subtle, 1.0f);
    add_hit(make_rect(w - 4.0f, kTitleBarHeight, w + 4.0f, h), HitRailSplitter);

    // Top Win11 Hamburger toggle button with soft hover + pressed visual feedback
    const RectF ham = make_rect(8.0f, kTitleBarHeight + 6.0f, 44.0f, kTitleBarHeight + 36.0f);
    const bool ham_hov = point_in_rect(hover_x_, hover_y_, ham);
    const bool ham_prs = is_pressed(HitRailToggle);
    if (ham_prs) {
        renderer_.fill_rounded_rect(ham, 6.0f, theme::blend_over(theme::with_alpha(t.text_primary, 0.08f), t.rail_bg));
        renderer_.stroke_rounded_rect(ham, 6.0f, theme::blend_over(theme::with_alpha(t.accent, 0.45f), t.border_subtle), 1.0f);
    } else if (ham_hov) {
        renderer_.fill_rounded_rect(ham, 6.0f, theme::blend_over(t.surface_hover, t.rail_bg));
    }
    const float hcx = (ham.left + ham.right) * 0.5f;
    const float hcy = (ham.top + ham.bottom) * 0.5f;
    renderer_.draw_icon(theme::lucide::IconId::Menu, make_rect(hcx - 8.0f, hcy - 8.0f, hcx + 8.0f, hcy + 8.0f),
                        (ham_hov || ham_prs) ? t.text_primary : t.text_secondary, 1.75f);
    add_hit(ham, HitRailToggle);

    const bool show_labels = (w >= 76.0f);
    const float label_alpha = std::clamp((w - 72.0f) / 48.0f, 0.0f, 1.0f);
    const bool gliding_nav_pill = (anim_active_ && anim_kind_ == TransitionKind::NavPage && !rail_anim_active_);

    struct NavDef {
        NavPage page;
        theme::lucide::IconId icon;
        const wchar_t* label;
    };
    const NavDef items[] = {
        {NavPage::Processes, theme::lucide::IconId::Layers, L(i18n::S::NavProcesses)},
        {NavPage::Performance, theme::lucide::IconId::Activity, L(i18n::S::NavPerformance)},
        {NavPage::AppHistory, theme::lucide::IconId::Clock, L(i18n::S::NavAppHistory)},
        {NavPage::Startup, theme::lucide::IconId::Rocket, L(i18n::S::NavStartup)},
        {NavPage::Users, theme::lucide::IconId::Users, L(i18n::S::NavUsers)},
        {NavPage::Details, theme::lucide::IconId::List, L(i18n::S::NavDetails)},
        {NavPage::Services, theme::lucide::IconId::Cog, L(i18n::S::NavServices)},
    };

    renderer_.push_clip(make_rect(0.0f, kTitleBarHeight + 38.0f, w - 2.0f, h));

    float y = kTitleBarHeight + 42.0f;
    for (const auto& item : items) {
        const RectF r = make_rect(7.0f, y, w - 7.0f, y + 36.0f);
        const bool active = (page_ == item.page);
        const bool hov = point_in_rect(hover_x_, hover_y_, r);
        const bool prs = is_pressed(HitNavPage, static_cast<int>(item.page));

        const theme::Color nav_sel_bg = theme::blend_over(t.surface_selected, t.rail_bg);
        const theme::Color nav_hov_bg = theme::blend_over(t.surface_hover, t.rail_bg);
        const theme::Color nav_prs_bg = theme::blend_over(theme::with_alpha(t.text_primary, 0.06f), nav_sel_bg);

        if (active) {
            renderer_.fill_rounded_rect(r, 6.0f, prs ? nav_prs_bg : nav_sel_bg);
            if (!gliding_nav_pill) {
                renderer_.fill_rounded_rect(make_rect(r.left + 2.0f, r.top + 8.0f, r.left + 5.0f, r.bottom - 8.0f), 2.0f, t.accent);
            }
        } else if (prs) {
            renderer_.fill_rounded_rect(r, 6.0f, nav_prs_bg);
        } else if (hov) {
            renderer_.fill_rounded_rect(r, 6.0f, nav_hov_bg);
        }

        // Icon stays anchored at x = 18 DIP across both compact (52 DIP) & expanded (184 DIP) modes -> zero jitter!
        renderer_.draw_icon(item.icon, make_rect(r.left + 11.0f, r.top + 10.0f, r.left + 27.0f, r.top + 26.0f),
                            active ? t.accent : (hov ? t.text_primary : t.text_secondary), 1.75f);

        if (show_labels) {
            const theme::Color lbl_c = theme::blend_over(
                theme::with_alpha(active ? t.text_primary : t.text_secondary, label_alpha),
                active ? t.surface_selected : (hov ? t.surface_hover : t.rail_bg));
            char cbuf[16]{};
            if (w >= 140.0f) {
                if (item.page == NavPage::Processes) ht::win::fmt_a(cbuf, sizeof(cbuf), "%u", snapshot_.sys.process_count);
                else if (item.page == NavPage::Performance) {
                    const auto pct = std::lround(rail_percent(rail_metric_.load(), snapshot_.sys, hw_specs_));
                    if (pct >= 0) ht::win::fmt_a(cbuf, sizeof(cbuf), "%ld%%", std::min(100L, pct));
                    else ht::win::fmt_a(cbuf, sizeof(cbuf), "—");
                }
                else if (item.page == NavPage::Services && !services_.empty()) ht::win::fmt_a(cbuf, sizeof(cbuf), "%u", static_cast<unsigned>(services_.size()));
                else if (item.page == NavPage::Startup && !startup_apps_.empty()) ht::win::fmt_a(cbuf, sizeof(cbuf), "%u", static_cast<unsigned>(startup_apps_.size()));
            }
            const float lbl_right = cbuf[0] ? std::max(r.left + 40.0f, r.right - 36.0f) : std::max(r.left + 40.0f, r.right - 8.0f);
            renderer_.draw_text(item.label, make_rect(r.left + 36.0f, r.top, lbl_right, r.bottom),
                                lbl_c, active ? FontStyle::BodyMedium : FontStyle::Body);
            if (cbuf[0]) {
                renderer_.draw_text_utf8(cbuf, make_rect(r.right - 38.0f, r.top, r.right - 7.0f, r.bottom),
                                         active ? t.accent : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            }
        }
        add_hit(r, HitNavPage, static_cast<int>(item.page));
        y += 40.0f;
    }

    // Bottom pinned Settings button
    renderer_.draw_line(8.0f, h - 54.0f, w - 8.0f, h - 54.0f, t.border_subtle, 1.0f);
    const RectF sr = make_rect(7.0f, h - 46.0f, w - 7.0f, h - 10.0f);
    const bool s_act = (page_ == NavPage::Settings);
    const bool s_hov = point_in_rect(hover_x_, hover_y_, sr);
    const bool s_prs = is_pressed(HitNavPage, static_cast<int>(NavPage::Settings));
    if (s_act) {
        renderer_.fill_rounded_rect(sr, 6.0f, t.surface_selected);
        if (!gliding_nav_pill) {
            renderer_.fill_rounded_rect(make_rect(sr.left + 2.0f, sr.top + 8.0f, sr.left + 5.0f, sr.bottom - 8.0f), 2.0f, t.accent);
        }
    } else if (s_prs) {
        renderer_.fill_rounded_rect(sr, 6.0f, t.surface_selected);
    } else if (s_hov) {
        renderer_.fill_rounded_rect(sr, 6.0f, t.surface_hover);
    }
    renderer_.draw_icon(theme::lucide::IconId::Settings, make_rect(sr.left + 11.0f, sr.top + 10.0f, sr.left + 27.0f, sr.top + 26.0f),
                        s_act ? t.accent : (s_hov ? t.text_primary : t.text_secondary), 1.75f);
    if (show_labels) {
        const theme::Color lbl_c = theme::blend_over(
            theme::with_alpha(s_act ? t.text_primary : t.text_secondary, label_alpha),
            s_act ? t.surface_selected : (s_hov ? t.surface_hover : t.rail_bg));
        renderer_.draw_text(L(i18n::S::NavSettings), make_rect(sr.left + 36.0f, sr.top, sr.right - 8.0f, sr.bottom),
                            lbl_c, s_act ? FontStyle::BodyMedium : FontStyle::Body);
    }
    add_hit(sr, HitNavPage, static_cast<int>(NavPage::Settings));

    renderer_.pop_clip();
}

// =================================================================================================
// DUAL PERFORMANCE SUMMARY VIEW (Overview Cards OR Single-Hardware Live Graph!)
// =================================================================================================
void AppWindow::draw_summary_view(const theme::SemanticTheme& t, float w, float h) {
    renderer_.fill_rect(make_rect(0, 0, w, kSummaryBarHeight), t.rail_bg);
    renderer_.draw_line(0, kSummaryBarHeight - 1.0f, w, kSummaryBarHeight - 1.0f, t.border_subtle, 1.0f);

    if (app_icon_small_) {
        renderer_.draw_hicon(app_icon_small_, make_rect(8.0f, 6.0f, 24.0f, 22.0f));
    } else {
        renderer_.draw_icon(theme::lucide::IconId::Activity, make_rect(9.0f, 8.0f, 23.0f, 22.0f), t.accent, 1.75f);
    }

    const wchar_t* b1_lbl = summary_mode_ == SummaryMode::Overview ? L(i18n::S::PerfBtnGraph) : L(i18n::S::PerfBtnOverview);
    const wchar_t* b2_lbl = L(i18n::S::PerfBtnFullView);
    const float b2_w = std::ceil(renderer_.measure_text_width(b2_lbl, FontStyle::Small)) + 16.0f;
    const float b1_w = std::ceil(renderer_.measure_text_width(b1_lbl, FontStyle::SmallBold)) + 16.0f;
    cap_close_rect_ = make_rect(w - 34.0f, 0.0f, w, kSummaryBarHeight - 1.0f);
    summary_btn2_rect_ = make_rect(cap_close_rect_.left - 4.0f - b2_w, 4.0f, cap_close_rect_.left - 4.0f, kSummaryBarHeight - 4.0f);
    summary_btn1_rect_ = make_rect(summary_btn2_rect_.left - 4.0f - b1_w, 4.0f, summary_btn2_rect_.left - 4.0f, kSummaryBarHeight - 4.0f);

    const wchar_t* mode_title = (summary_mode_ == SummaryMode::Overview) ? L(i18n::S::PerfSummaryOverview) : L(i18n::S::PerfSummaryGraph);
    renderer_.draw_text(mode_title, make_rect(28.0f, 0.0f, summary_btn1_rect_.left - 6.0f, kSummaryBarHeight), t.text_primary, FontStyle::SmallBold);

    cap_pin_rect_ = make_rect(0, 0, 0, 0);
    cap_min_rect_ = make_rect(0, 0, 0, 0);
    cap_max_rect_ = make_rect(0, 0, 0, 0);

    const bool hov_b1 = point_in_rect(hover_x_, hover_y_, summary_btn1_rect_);
    const bool hov_b2 = point_in_rect(hover_x_, hover_y_, summary_btn2_rect_);
    const bool prs_b1 = is_pressed(HitSummarySwitchMode);
    const bool prs_b2 = is_pressed(HitSummaryRestore);
    const bool hov_cls = point_in_rect(hover_x_, hover_y_, cap_close_rect_);

    renderer_.fill_rounded_rect(summary_btn1_rect_, 4.0f, prs_b1 ? t.surface_selected : (hov_b1 ? t.surface_hover : t.surface_card));
    renderer_.stroke_rounded_rect(summary_btn1_rect_, 4.0f, (hov_b1 || prs_b1) ? t.accent : t.border_subtle, 1.0f);
    renderer_.draw_text(summary_mode_ == SummaryMode::Overview ? L(i18n::S::PerfBtnGraph) : L(i18n::S::PerfBtnOverview),
                        summary_btn1_rect_, t.accent, FontStyle::SmallBold, TextAlign::Center);
    add_hit(summary_btn1_rect_, HitSummarySwitchMode);

    renderer_.fill_rounded_rect(summary_btn2_rect_, 4.0f, prs_b2 ? t.surface_selected : (hov_b2 ? t.surface_hover : t.surface_card));
    renderer_.stroke_rounded_rect(summary_btn2_rect_, 4.0f, (hov_b2 || prs_b2) ? t.accent : t.border_subtle, 1.0f);
    renderer_.draw_text(L(i18n::S::PerfBtnFullView), summary_btn2_rect_, (hov_b2 || prs_b2) ? t.text_primary : t.text_secondary, FontStyle::Small, TextAlign::Center);
    add_hit(summary_btn2_rect_, HitSummaryRestore);

    if (hov_cls) renderer_.fill_rect(cap_close_rect_, theme::Color{0.77f, 0.17f, 0.11f, 1.0f});
    const float cx = cap_close_rect_.left + 12.0f;
    const float cy = kSummaryBarHeight * 0.5f;
    const theme::Color xcol = hov_cls ? theme::Color{1, 1, 1, 1} : t.text_primary;
    renderer_.draw_line(cx, cy - 4.5f, cx + 9.0f, cy + 4.5f, xcol, 1.25f);
    renderer_.draw_line(cx + 9.0f, cy - 4.5f, cx, cy + 4.5f, xcol, 1.25f);
    add_hit(cap_close_rect_, HitCapClose);

    const RectF body = make_rect(8.0f, kSummaryBarHeight + 8.0f, w - 8.0f, h - 8.0f);
    if (summary_mode_ == SummaryMode::Overview) {
        draw_perf_left_cards(t, body);
    } else {
        renderer_.draw_card(body, t, 8.0f);
        add_hit(body, HitPerfPaneArea);
        const RectF inner = make_rect(body.left + 12.0f, body.top + 8.0f, body.right - 12.0f, body.bottom - 8.0f);
        switch (perf_sel_.kind) {
            case PerfKind::Cpu: draw_perf_cpu(t, inner, true, perf_sel_.index); break;
            case PerfKind::Memory: draw_perf_memory(t, inner, true); break;
            case PerfKind::Disk: draw_perf_disk(t, inner, true, perf_sel_.index); break;
            case PerfKind::Network: draw_perf_network(t, inner, true, perf_sel_.index); break;
            case PerfKind::Gpu: draw_perf_gpu(t, inner, true, perf_sel_.index); break;
            case PerfKind::Npu: draw_perf_npu(t, inner, true); break;
        }
    }
}

// =================================================================================================
// PAGE 1: PROCESSES (Win11 Merged Collapsible Groups + Per-PID GPU% + Independent Resize + Reorder)
// =================================================================================================
void AppWindow::draw_processes_page(const theme::SemanticTheme& t, RectF area) {
    float y = area.top;
    const wchar_t* proc_title = L(i18n::S::NavProcesses);
    const float pt_w = std::ceil(renderer_.measure_text_width(proc_title, FontStyle::Title));
    renderer_.draw_text(proc_title, make_rect(area.left, y, area.left + pt_w + 6.0f, y + 30.0f), t.text_primary, FontStyle::Title);

    const SegItem proc_modes[2] = {
        {L(i18n::S::ModeGrouped), static_cast<int>(ProcessViewMode::Grouped), proc_view_mode_ == ProcessViewMode::Grouped},
        {L(i18n::S::ModeFlat), static_cast<int>(ProcessViewMode::Flat), proc_view_mode_ == ProcessViewMode::Flat},
    };
    const float pm0_w = std::max(70.0f, std::ceil(renderer_.measure_text_width(proc_modes[0].lbl, FontStyle::SmallBold)) + 20.0f);
    const float pm1_w = std::max(70.0f, std::ceil(renderer_.measure_text_width(proc_modes[1].lbl, FontStyle::SmallBold)) + 20.0f);
    const float pm_track_w = pm0_w + pm1_w + 9.0f;
    float mx = area.left + pt_w + 14.0f;
    {
        const float lx[2] = {3.0f, 3.0f + pm0_w + 3.0f};
        const float ly[2] = {3.0f, 3.0f};
        const float sw[2] = {pm0_w, pm1_w};
        draw_segmented_track(t, SegProcView, make_rect(mx, y, mx + pm_track_w, y + 30.0f),
                             proc_modes, 2, lx, ly, sw, 24.0f, HitProcViewMode);
    }
    mx += pm_track_w + 8.0f;

    const bool has_sel = (selected_pid_ > 0);
    const bool sel_explorer = is_selected_explorer();
    float rx_cur = area.right;
    auto push_right_act = [&](theme::lucide::IconId ic, const wchar_t* lbl, theme::Color col, int kind, bool enabled) {
        const float bw = measure_button_w(ic, lbl, 68.0f);
        if (rx_cur - bw < mx + 6.0f) return;
        draw_action_button(t, make_rect(rx_cur - bw, y + 1.0f, rx_cur, y + 30.0f), ic, lbl, col, kind, enabled, 0, false);
        rx_cur -= bw + 6.0f;
    };

    push_right_act(theme::lucide::IconId::Plus, L(i18n::S::BtnRunNewTask), t.accent, HitRunNewTask, true);
    if (sel_explorer) {
        push_right_act(theme::lucide::IconId::RefreshCw, L(i18n::S::BtnRestart), t.warn, HitActionRestartExplorer, true);
    } else {
        push_right_act(theme::lucide::IconId::CircleX, L(i18n::S::BtnEndTask), t.danger, HitActionEndTask, has_sel);
    }
    push_right_act(theme::lucide::IconId::Leaf, L(i18n::S::BtnEcoMode), t.ok, HitActionEcoMode, has_sel);
    push_right_act(theme::lucide::IconId::FolderOpen, L(i18n::S::BtnOpenPath), t.text_secondary, HitActionOpenFolder, has_sel);

    y += 36.0f;

    // Dismissible non-admin banner when kernel ETW per-process network/disk telemetry is unavailable
    if (hw_specs_.pid_net_requires_admin && !net_admin_banner_dismissed_) {
        const RectF br = make_rect(area.left, y, area.right, y + 30.0f);
        const float btn_top = br.top + 4.0f;
        const float btn_bot = br.bottom - 4.0f;
        const RectF x_r = make_rect(br.right - 26.0f, btn_top, br.right - 4.0f, btn_bot);

        // Prioritize primary action ("Open Settings") + close button on narrow windows; drop "Don't show again" first
        const wchar_t* dont_lbl = L(i18n::S::BtnDontShowAgain);
        const float dont_w = std::ceil(renderer_.measure_text_width(dont_lbl, FontStyle::Small)) + 16.0f;
        const wchar_t* cfg_lbl = L(i18n::S::BtnOpenAdminSettings);
        const float cfg_w = std::ceil(renderer_.measure_text_width(cfg_lbl, FontStyle::SmallBold)) + 18.0f;

        const bool show_dont = (x_r.left - 10.0f - dont_w - cfg_w > br.left + 120.0f);
        const RectF dont_r = make_rect(x_r.left - 4.0f - dont_w, btn_top, x_r.left - 4.0f, btn_bot);
        const float cfg_right = show_dont ? (dont_r.left - 6.0f) : (x_r.left - 6.0f);
        const RectF cfg_r = make_rect(cfg_right - cfg_w, btn_top, cfg_right, btn_bot);
        const bool show_cfg = (cfg_r.left > br.left + 72.0f);
        const float text_right = show_cfg ? (cfg_r.left - 8.0f) : (x_r.left - 6.0f);

        const bool x_hov = point_in_rect(hover_x_, hover_y_, x_r);
        const bool dont_hov = show_dont && !x_hov && point_in_rect(hover_x_, hover_y_, dont_r);
        const bool cfg_hov = show_cfg && !x_hov && !dont_hov && point_in_rect(hover_x_, hover_y_, cfg_r);
        const bool bhov = !x_hov && !dont_hov && !cfg_hov && point_in_rect(hover_x_, hover_y_, br);

        const theme::Color bbg = theme::blend_over(theme::with_alpha(t.accent, bhov ? 0.16f : 0.10f), t.surface_card);
        const theme::Color bbd = theme::blend_over(theme::with_alpha(t.accent, bhov ? 0.65f : 0.35f), t.border_subtle);
        renderer_.fill_rounded_rect(br, 6.0f, bbg);
        renderer_.stroke_rounded_rect(br, 6.0f, bbd, 1.0f);
        renderer_.draw_icon(theme::lucide::IconId::Shield, make_rect(br.left + 8.0f, br.top + 8.0f, br.left + 22.0f, br.top + 22.0f), t.accent, 1.6f);
        renderer_.draw_text(L(i18n::S::NetAdminBanner), make_rect(br.left + 28.0f, br.top, std::max(br.left + 40.0f, text_right), br.bottom),
                            t.text_primary, FontStyle::SmallBold);
        add_hit(make_rect(br.left, br.top, std::max(br.left, text_right + 4.0f), br.bottom), HitOpenAdminSettings);

        if (show_cfg) {
            const theme::Color cbg = cfg_hov
                                         ? theme::blend_over(theme::with_alpha(t.accent, 0.22f), t.surface_card)
                                         : theme::blend_over(theme::with_alpha(t.surface_card, 0.85f), bbg);
            const theme::Color cbd = cfg_hov ? t.accent : theme::blend_over(theme::with_alpha(t.accent, 0.40f), t.border_subtle);
            renderer_.fill_rounded_rect(cfg_r, 4.0f, cbg);
            renderer_.stroke_rounded_rect(cfg_r, 4.0f, cbd, 1.0f);
            renderer_.draw_text(cfg_lbl, cfg_r, t.accent, FontStyle::SmallBold, TextAlign::Center);
            add_hit(cfg_r, HitOpenAdminSettings);
        }
        if (show_dont) {
            if (dont_hov) {
                renderer_.fill_rounded_rect(dont_r, 4.0f, theme::blend_over(t.surface_hover, bbg));
            }
            renderer_.draw_text(dont_lbl, dont_r, dont_hov ? t.text_primary : t.text_secondary, FontStyle::Small, TextAlign::Center);
            add_hit(dont_r, HitHideNetBannerForever);
        }
        if (x_hov) {
            renderer_.fill_rounded_rect(x_r, 4.0f, theme::blend_over(t.surface_hover, bbg));
        }
        const float cx = (x_r.left + x_r.right) * 0.5f;
        const float cy = (x_r.top + x_r.bottom) * 0.5f;
        const theme::Color xc = x_hov ? t.text_primary : t.text_muted;
        renderer_.draw_line(cx - 3.5f, cy - 3.5f, cx + 3.5f, cy + 3.5f, xc, 1.25f);
        renderer_.draw_line(cx + 3.5f, cy - 3.5f, cx - 3.5f, cy + 3.5f, xc, 1.25f);
        add_hit(x_r, HitDismissNetBanner);
        y += 36.0f;
    }

    const float footer_h = has_sel ? 30.0f : 0.0f;
    const RectF card = make_rect(area.left, y, area.right, area.bottom - (has_sel ? footer_h + 6.0f : 0.0f));
    renderer_.draw_card(card, t, 8.0f);

    // Compute total explicit column width for Win11 independent resizing & horizontal scrollbar
    float total_cols_w = 0.0f;
    for (int s = 0; s < kProcColCount; ++s) {
        const int cid = proc_col_order_[s];
        if (proc_col_vis_[cid]) total_cols_w += proc_col_px_[cid];
    }
    const float view_w = std::max(100.0f, card.width() - kScrollbarThickness - 2.0f);
    const bool need_hscroll = (total_cols_w > view_w + 1.0f);
    const float hscroll_h = need_hscroll ? kScrollbarThickness : 0.0f;
    horiz_scroll_ = std::clamp(horiz_scroll_, 0.0f, std::max(0.0f, total_cols_w - view_w));

    const float hdr_h = 46.0f;
    const RectF hdr_clip = make_rect(card.left + 1.0f, card.top + 1.0f, card.right - kScrollbarThickness - 1.0f, card.top + hdr_h);
    renderer_.fill_rect(make_rect(card.left + 1.0f, card.top + 1.0f, card.right - 1.0f, card.top + hdr_h), t.surface_subtle);
    renderer_.draw_line(card.left, hdr_clip.bottom, card.right, hdr_clip.bottom, t.border_subtle, 1.0f);

    char tot_cpu[24], tot_mem[24], tot_disk[24], tot_net[24], tot_gpu[24];
    ht::win::fmt_a(tot_cpu, sizeof(tot_cpu), "%.1f%%", snapshot_.sys.total_cpu_percent);
    ht::win::fmt_a(tot_mem, sizeof(tot_mem), "%.0f%%", snapshot_.sys.mem_load_percent);
    core::ProcessModel::format_rate(snapshot_.sys.disk_read_bps + snapshot_.sys.disk_write_bps, tot_disk, sizeof(tot_disk));
    format_mbps(snapshot_.sys.net_recv_bps + snapshot_.sys.net_send_bps, tot_net, sizeof(tot_net));
    ht::win::fmt_a(tot_gpu, sizeof(tot_gpu), "%.0f%%", hw_specs_.gpu.util_overall);

    struct ColSpec { const wchar_t* title; const char* top; core::SortColumn sc; TextAlign al; theme::Color col; };
    const ColSpec cols[kProcColCount] = {
        {L(i18n::S::ColName), nullptr, core::SortColumn::Name, TextAlign::Left, t.text_primary},
        {L(i18n::S::ColStatus), nullptr, core::SortColumn::Status, TextAlign::Center, t.text_secondary},
        {L(i18n::S::ColCpu), tot_cpu, core::SortColumn::Cpu, TextAlign::Right, t.cpu_color},
        {L(i18n::S::ColMemory), tot_mem, core::SortColumn::Memory, TextAlign::Right, t.mem_color},
        {L(i18n::S::ColDisk), tot_disk, core::SortColumn::DiskIo, TextAlign::Right, t.disk_color},
        {L(i18n::S::ColNetwork), tot_net, core::SortColumn::Network, TextAlign::Right, t.net_color},
        {L(i18n::S::ColGpu), tot_gpu, core::SortColumn::Gpu, TextAlign::Right, t.gpu_color},
        {L(i18n::S::ColPid), nullptr, core::SortColumn::Pid, TextAlign::Right, t.text_secondary},
        {L(i18n::S::ColThreads), nullptr, core::SortColumn::Threads, TextAlign::Right, t.text_secondary},
    };

    float col_left[kProcColCount]{};
    float col_right[kProcColCount]{};
    float cx = card.left + 1.0f - horiz_scroll_;
    renderer_.push_clip(hdr_clip);
    for (int s = 0; s < kProcColCount; ++s) {
        const int cid = proc_col_order_[s];
        if (!proc_col_vis_[cid]) continue;
        const float cw = proc_col_px_[cid];
        col_left[cid] = cx;
        col_right[cid] = cx + cw;
        const RectF cr = make_rect(cx, hdr_clip.top, cx + cw, hdr_clip.bottom);

        if (drag_kind_ == DragKind::ProcColReorder && drag_moved_ && drag_order_slot_ == s) {
            renderer_.fill_rect(cr, theme::blend_over(theme::with_alpha(t.accent, 0.22f), t.surface_subtle));
        }
        if (s > 0) renderer_.draw_line(cx, hdr_clip.top + 6.0f, cx, hdr_clip.bottom - 6.0f, t.border_subtle, 1.0f);

        const bool sorted = (query_.sort_column == cols[cid].sc);
        std::wstring lbl = cols[cid].title;
        if (sorted) lbl += query_.sort_descending ? L" \u25BC" : L" \u25B2";
        if (cols[cid].top) {
            renderer_.draw_text_utf8(cols[cid].top, make_rect(cr.left + 5.0f, cr.top + 3.0f, cr.right - 8.0f, cr.top + 24.0f),
                                     cols[cid].col, FontStyle::Heading, cols[cid].al);
            renderer_.draw_text(lbl, make_rect(cr.left + 5.0f, cr.top + 24.0f, cr.right - 8.0f, cr.bottom - 3.0f),
                                sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, cols[cid].al);
        } else {
            renderer_.draw_text(lbl, make_rect(cr.left + 8.0f, cr.top + 10.0f, cr.right - 8.0f, cr.bottom - 4.0f),
                                sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, cols[cid].al);
        }

        const RectF vis_cr = make_rect(std::max(cr.left, hdr_clip.left), cr.top, std::min(cr.right, hdr_clip.right), cr.bottom);
        if (vis_cr.width() > 6.0f) {
            add_hit(vis_cr, HitColumnHeader, cid, static_cast<uint32_t>(s));
        }
        // Right edge of EVERY visible column independently resizes THAT column!
        if (cr.right >= hdr_clip.left && cr.right <= hdr_clip.right + 4.0f) {
            add_hit(make_rect(cr.right - 4.0f, hdr_clip.top, cr.right + 4.0f, hdr_clip.bottom), HitColDivider, cid, 0);
        }
        if (drag_kind_ == DragKind::ProcColReorder && drag_moved_ && drag_drop_slot_ == s) {
            renderer_.fill_rect(make_rect(cx - 1.5f, hdr_clip.top + 2.0f, cx + 1.5f, hdr_clip.bottom - 2.0f), t.accent);
        }
        cx += cw;
    }
    renderer_.pop_clip();

    list_viewport_ = make_rect(card.left + 1.0f, hdr_clip.bottom + 1.0f, card.right - kScrollbarThickness - 1.0f, card.bottom - hscroll_h - 1.0f);
    const float view_h = std::max(1.0f, list_viewport_.height());
    // Both Grouped and Flat modes use collapsible grouped_rows_ (Flat simply omits the 3 category headers!)
    const size_t total_rows = grouped_rows_.size();
    const uint64_t total_ram = std::max<uint64_t>(1, snapshot_.sys.mem_total_bytes);
    const uint64_t total_disk = std::max<uint64_t>(1, snapshot_.sys.disk_read_bps + snapshot_.sys.disk_write_bps);
    const uint64_t total_net = std::max<uint64_t>(1, snapshot_.sys.net_recv_bps + snapshot_.sys.net_send_bps);
    const theme::Color zebra_bg = theme::blend_over(theme::with_alpha(t.surface_subtle, 0.30f), t.surface_card);

    renderer_.push_clip(list_viewport_);
    size_t exp_start = total_rows;
    size_t exp_cnt = 0;
    float exp_shift = 0.0f;
    float exp_clip_top = 0.0f;
    float exp_clip_bot = 0.0f;
    if (list_expand_.active && (list_expand_.kind == 0 || list_expand_.kind == 1)) {
        for (size_t i = 0; i < total_rows; ++i) {
            const auto& g = grouped_rows_[i];
            const bool match = (list_expand_.kind == 0)
                                   ? (g.kind == ProcRowKind::GroupParent && g.group_key == list_expand_.key)
                                   : (g.kind == ProcRowKind::CategoryHeader && static_cast<uint32_t>(g.category) == list_expand_.id);
            if (match) {
                exp_start = i;
                for (size_t j = i + 1; j < total_rows; ++j) {
                    const auto& c = grouped_rows_[j];
                    if (list_expand_.kind == 0 ? (c.depth == 0) : (c.kind == ProcRowKind::CategoryHeader)) break;
                    ++exp_cnt;
                }
                const float full_h = static_cast<float>(exp_cnt) * kRowHeight;
                const float vis_h = full_h * list_expand_.p;
                exp_shift = full_h - vis_h;
                exp_clip_top = list_viewport_.top + static_cast<float>(i + 1) * kRowHeight - scroll_offset_;
                exp_clip_bot = exp_clip_top + vis_h;
                break;
            }
        }
    }

    const size_t first_idx = static_cast<size_t>(std::max(0.0f, scroll_offset_ / kRowHeight));
    const size_t end_idx = std::min(total_rows, first_idx + static_cast<size_t>((view_h + exp_shift) / kRowHeight) + 2);
    // Zero disk/MUI I/O on frame 1 so TTFP stays <35ms & UI thread never stalls >10ms; icons fill in smoothly at 4/frame (16ms ticks)!
    int icon_probe_budget = first_paint_completed_ ? 4 : 0;
    bool icon_more_pending = false;

    for (size_t i = first_idx; i < end_idx; ++i) {
        const bool is_exp_child = (exp_cnt > 0 && i > exp_start && i <= exp_start + exp_cnt);
        const float y_shift = (exp_cnt > 0 && i > exp_start + exp_cnt) ? exp_shift : 0.0f;
        const float ry = list_viewport_.top + static_cast<float>(i) * kRowHeight - scroll_offset_ - y_shift;
        if (is_exp_child && ry >= exp_clip_bot) continue;
        if (ry + kRowHeight < list_viewport_.top || ry > list_viewport_.bottom) continue;
        if (is_exp_child) {
            renderer_.push_clip(make_rect(list_viewport_.left, std::max(list_viewport_.top, exp_clip_top),
                                          list_viewport_.right, std::min(list_viewport_.bottom, exp_clip_bot)));
        }
        const RectF row_r = make_rect(list_viewport_.left, ry, list_viewport_.right, ry + kRowHeight);
        const auto& gr = grouped_rows_[i];

        if (gr.kind == ProcRowKind::CategoryHeader) {
            const int gidx = static_cast<int>(gr.category);
            renderer_.fill_rect(row_r, t.surface_elevated);
            renderer_.draw_line(row_r.left, row_r.bottom, row_r.right, row_r.bottom, t.border_subtle, 1.0f);
            const RectF cat_chev = make_rect(row_r.left + 8.0f, ry + 4.0f, row_r.left + 30.0f, ry + kRowHeight - 4.0f);
            const float cat_p = (i == exp_start && list_expand_.kind == 1) ? list_expand_.p : (!group_collapsed_[gidx] ? 1.0f : 0.0f);
            renderer_.draw_chevron_p(cat_chev, cat_p, t.accent, 2.0f);
            const wchar_t* gname = (gidx == 0) ? L(i18n::S::CatApps) : (gidx == 1 ? L(i18n::S::CatBackground) : L(i18n::S::CatWindows));
            wchar_t hdr_txt[64];
            ht::win::fmt_w(hdr_txt, 64, L"%ls (%u)", gname, gr.group_count);
            renderer_.draw_text(hdr_txt, make_rect(row_r.left + 32.0f, ry, row_r.right - 12.0f, ry + kRowHeight),
                                t.accent, FontStyle::BodyMedium);
            add_hit(row_r, HitCategoryHeader, gidx);
            if (is_exp_child) renderer_.pop_clip();
            continue;
        }

        const uint32_t rec_idx = gr.record_index;
        const bool is_group_parent = (gr.kind == ProcRowKind::GroupParent);
        const bool is_expanded = gr.expanded;
        const uint32_t child_cnt = gr.group_count;
        const uint16_t depth = gr.depth;
        const float disp_cpu = gr.agg_cpu;
        const float disp_gpu = gr.agg_gpu;
        const uint64_t disp_mem = gr.agg_mem;
        const uint64_t io_bps = gr.agg_disk_bps;
        const uint64_t disp_net = gr.agg_net_bps;
        const uint32_t disp_threads = gr.agg_threads;
        const std::string& title_hint = gr.display_title;

        if (rec_idx >= snapshot_.processes.size()) continue;
        const auto& p = snapshot_.processes[rec_idx];

        const bool is_sel = (p.pid == selected_pid_);
        theme::Color row_bg = t.surface_card;
        if (is_sel) {
            row_bg = theme::blend_over(t.surface_selected, t.surface_card);
            renderer_.fill_rect(row_r, row_bg);
            renderer_.fill_rect(make_rect(row_r.left, row_r.top + 3.0f, row_r.left + 3.0f, row_r.bottom - 3.0f), t.accent);
        } else if (static_cast<int>(i) == hovered_row_) {
            row_bg = theme::blend_over(t.surface_hover, t.surface_card);
            renderer_.fill_rect(row_r, row_bg);
        } else if (i % 2 == 1) {
            row_bg = zebra_bg;
            renderer_.fill_rect(row_r, row_bg);
        }

        if (!is_sel) {
            if (proc_col_vis_[2]) {
                const theme::Color hcol = win11_cell_heat(disp_cpu / 25.0f, t);
                if (hcol.a > 0.01f) renderer_.fill_rect(make_rect(col_left[2] + 1, ry + 1, col_right[2] - 1, ry + kRowHeight - 1), theme::blend_over(hcol, row_bg));
            }
            if (proc_col_vis_[3]) {
                const theme::Color hcol = win11_cell_heat(static_cast<float>(disp_mem) / static_cast<float>(total_ram) * 6.0f, t);
                if (hcol.a > 0.01f) renderer_.fill_rect(make_rect(col_left[3] + 1, ry + 1, col_right[3] - 1, ry + kRowHeight - 1), theme::blend_over(hcol, row_bg));
            }
            if (proc_col_vis_[4] && io_bps > 100ULL * 1024ULL) {
                const theme::Color hcol = win11_cell_heat(static_cast<float>(io_bps) / (15.0f * 1024.0f * 1024.0f), t);
                if (hcol.a > 0.01f) renderer_.fill_rect(make_rect(col_left[4] + 1, ry + 1, col_right[4] - 1, ry + kRowHeight - 1), theme::blend_over(hcol, row_bg));
            }
            if (proc_col_vis_[5] && disp_net >= 16ULL * 1024ULL) {
                const theme::Color hcol = win11_cell_heat(static_cast<float>(disp_net) / (5.0f * 1024.0f * 1024.0f), t);
                if (hcol.a > 0.01f) renderer_.fill_rect(make_rect(col_left[5] + 1, ry + 1, col_right[5] - 1, ry + kRowHeight - 1), theme::blend_over(hcol, row_bg));
            }
            if (proc_col_vis_[6] && disp_gpu >= 0.5f) {
                const theme::Color hcol = win11_cell_heat(disp_gpu / 30.0f, t);
                if (hcol.a > 0.01f) renderer_.fill_rect(make_rect(col_left[6] + 1, ry + 1, col_right[6] - 1, ry + kRowHeight - 1), theme::blend_over(hcol, row_bg));
            }
        }

        add_hit(row_r, HitProcessRow, static_cast<int>(i), p.pid);

        // Col 0: Enlarged Crisp Vector Chevron + Native 16x16 App Icon + Friendly Display Name FIRST!
        float nx = col_left[0] + (depth > 0 ? 34.0f : 6.0f);
        if (is_group_parent) {
            const RectF chev = make_rect(nx, ry + 4.0f, nx + 22.0f, ry + kRowHeight - 4.0f);
            const bool chev_hov = point_in_rect(hover_x_, hover_y_, chev);
            if (chev_hov) {
                renderer_.fill_rounded_rect(chev, 5.0f, theme::blend_over(t.surface_hover, row_bg));
            }
            renderer_.draw_chevron_p(chev, (i == exp_start && list_expand_.kind == 0) ? list_expand_.p : (is_expanded ? 1.0f : 0.0f),
                                     chev_hov ? t.accent : t.text_primary, 2.0f);
            add_hit(chev, HitProcGroupChevron, static_cast<int>(i), p.pid);
            nx += 24.0f;
        } else if (depth == 0) {
            nx += 24.0f;
        }

        std::string raw_exe(p.name, p.name_len);
        std::string exe_key = to_lower_ascii(raw_exe);
        std::string win_title = title_hint;
        if (win_title.empty() && depth > 0) {
            const auto& meta = meta_cache_.get_or_probe(p, false);
            if (!meta.window_title.empty()) win_title = meta.window_title;
        }

        HICON row_icon = nullptr;
        std::string friendly;
        resolve_row_identity(exe_key, p.pid, raw_exe, win_title, (!is_group_parent && !win_title.empty()),
                             icon_probe_budget, icon_more_pending, row_icon, friendly);

        const float icy = ry + (kRowHeight - 16.0f) * 0.5f;
        const RectF ic_r = make_rect(nx, icy, nx + 16.0f, icy + 16.0f);
        if (row_icon) {
            renderer_.draw_hicon(row_icon, ic_r);
        } else {
            const auto cat = gr.category;
            const auto fb_ic = (cat == core::ProcessCategory::App)
                                   ? theme::lucide::IconId::Layers
                                   : (cat == core::ProcessCategory::Windows ? theme::lucide::IconId::Cpu : theme::lucide::IconId::Cog);
            renderer_.draw_icon(fb_ic, make_rect(nx + 1.0f, icy + 1.0f, nx + 15.0f, icy + 15.0f),
                                cat == core::ProcessCategory::App ? t.accent : t.text_muted, 1.55f);
        }
        nx += 22.0f;

        if (is_group_parent) {
            friendly += " (" + std::to_string(child_cnt) + ")";
        }
        renderer_.draw_text_utf8(friendly, make_rect(nx, ry, col_right[0] - 6.0f, ry + kRowHeight),
                                 depth > 0 ? t.text_secondary : t.text_primary,
                                 (is_sel || is_group_parent) ? FontStyle::BodyMedium : FontStyle::Body);

        // Col 1: Status
        if (proc_col_vis_[1]) {
            if (p.status == core::ProcessStatus::Efficiency) {
                const RectF pr = make_rect(col_left[1] + 5.0f, ry + 5.0f, col_right[1] - 5.0f, ry + kRowHeight - 5.0f);
                renderer_.fill_rounded_rect(pr, 9.0f, theme::with_alpha(t.ok, 0.16f));
                renderer_.draw_icon(theme::lucide::IconId::Leaf, make_rect(pr.left + 4.0f, pr.top + 4.0f, pr.left + 16.0f, pr.top + 16.0f), t.ok, 1.6f);
                renderer_.draw_text(L(i18n::S::StatusEfficiency), make_rect(pr.left + 16.0f, pr.top, pr.right - 2.0f, pr.bottom), t.ok, FontStyle::SmallBold, TextAlign::Center);
            } else if (p.status == core::ProcessStatus::Suspended) {
                renderer_.draw_pill(make_rect(col_left[1] + 5.0f, ry + 5.0f, col_right[1] - 5.0f, ry + kRowHeight - 5.0f),
                                    L(i18n::S::StatusSuspended), theme::with_alpha(t.suspended, 0.18f), t.suspended, FontStyle::SmallBold);
            } else if (p.status == core::ProcessStatus::HighUsage) {
                renderer_.draw_pill(make_rect(col_left[1] + 5.0f, ry + 5.0f, col_right[1] - 5.0f, ry + kRowHeight - 5.0f),
                                    L(i18n::S::StatusHighUsage), theme::with_alpha(t.danger, 0.18f), t.danger, FontStyle::SmallBold);
            } else if (p.status == core::ProcessStatus::System) {
                renderer_.draw_pill(make_rect(col_left[1] + 5.0f, ry + 5.0f, col_right[1] - 5.0f, ry + kRowHeight - 5.0f),
                                    L(i18n::S::StatusSystem), theme::with_alpha(t.text_muted, 0.16f), t.text_muted, FontStyle::SmallBold);
            }
        }

        char cell[48];
        if (proc_col_vis_[2]) {
            ht::win::fmt_a(cell, sizeof(cell), "%.1f%%", disp_cpu);
            renderer_.draw_text_utf8(cell, make_rect(col_left[2] + 4.0f, ry, col_right[2] - 8.0f, ry + kRowHeight),
                                     disp_cpu >= 0.1f ? t.text_primary : t.text_muted, FontStyle::Mono, TextAlign::Right);
        }
        if (proc_col_vis_[3]) {
            if (mem_as_percent_) {
                ht::win::fmt_a(cell, sizeof(cell), "%.1f%%", static_cast<double>(disp_mem) * 100.0 / static_cast<double>(total_ram));
            } else {
                core::ProcessModel::format_bytes(disp_mem, cell, sizeof(cell));
            }
            renderer_.draw_text_utf8(cell, make_rect(col_left[3] + 4.0f, ry, col_right[3] - 8.0f, ry + kRowHeight),
                                     t.text_primary, FontStyle::Mono, TextAlign::Right);
        }
        if (proc_col_vis_[4]) {
            if (disk_as_percent_) {
                const double dp = io_bps > 0 ? std::min(100.0, static_cast<double>(io_bps) * 100.0 / static_cast<double>(total_disk)) : 0.0;
                ht::win::fmt_a(cell, sizeof(cell), "%.1f%%", dp);
                renderer_.draw_text_utf8(cell, make_rect(col_left[4] + 4.0f, ry, col_right[4] - 8.0f, ry + kRowHeight),
                                         io_bps > 0 ? t.text_primary : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            } else if (io_bps > 0) {
                core::ProcessModel::format_rate(io_bps, cell, sizeof(cell));
                renderer_.draw_text_utf8(cell, make_rect(col_left[4] + 4.0f, ry, col_right[4] - 8.0f, ry + kRowHeight),
                                         t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
            } else {
                renderer_.draw_text(L"0 MB/s", make_rect(col_left[4] + 4.0f, ry, col_right[4] - 8.0f, ry + kRowHeight),
                                    t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            }
        }
        if (proc_col_vis_[5]) {
            const bool net_admin_blocked = hw_specs_.pid_net_requires_admin && disp_net == 0;
            if (net_admin_blocked && gr.agg_net_conns > 0) {
                ht::win::fmt_a(cell, sizeof(cell), i18n::tr_utf8(lang_, i18n::S::NetConnShortFmt), gr.agg_net_conns);
                renderer_.draw_text_utf8(cell, make_rect(col_left[5] + 4.0f, ry, col_right[5] - 8.0f, ry + kRowHeight),
                                         theme::blend_over(theme::with_alpha(t.net_color, 0.72f), row_bg), FontStyle::MonoSmall, TextAlign::Right);
            } else if (net_admin_blocked && (snapshot_.sys.net_recv_bps + snapshot_.sys.net_send_bps) >= 1024ULL) {
                renderer_.draw_text(L"—", make_rect(col_left[5] + 4.0f, ry, col_right[5] - 8.0f, ry + kRowHeight),
                                    t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            } else if (net_as_percent_) {
                const double np = disp_net > 0 ? std::min(100.0, static_cast<double>(disp_net) * 100.0 / static_cast<double>(total_net)) : 0.0;
                ht::win::fmt_a(cell, sizeof(cell), "%.1f%%", np);
                renderer_.draw_text_utf8(cell, make_rect(col_left[5] + 4.0f, ry, col_right[5] - 8.0f, ry + kRowHeight),
                                         disp_net > 0 ? t.net_color : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            } else if (disp_net > 0) {
                format_mbps(disp_net, cell, sizeof(cell));
                renderer_.draw_text_utf8(cell, make_rect(col_left[5] + 4.0f, ry, col_right[5] - 8.0f, ry + kRowHeight),
                                         t.net_color, FontStyle::MonoSmall, TextAlign::Right);
            } else {
                renderer_.draw_text(L"0 Mbps", make_rect(col_left[5] + 4.0f, ry, col_right[5] - 8.0f, ry + kRowHeight),
                                    t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            }
        }
        if (proc_col_vis_[6]) {
            ht::win::fmt_a(cell, sizeof(cell), "%.1f%%", disp_gpu);
            renderer_.draw_text_utf8(cell, make_rect(col_left[6] + 4.0f, ry, col_right[6] - 8.0f, ry + kRowHeight),
                                     disp_gpu >= 0.1f ? t.gpu_color : t.text_muted, FontStyle::Mono, TextAlign::Right);
        }
        if (proc_col_vis_[7]) {
            ht::win::fmt_a(cell, sizeof(cell), "%u", p.pid);
            renderer_.draw_text_utf8(cell, make_rect(col_left[7] + 4.0f, ry, col_right[7] - 8.0f, ry + kRowHeight),
                                     t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (proc_col_vis_[8]) {
            ht::win::fmt_a(cell, sizeof(cell), "%u", disp_threads);
            renderer_.draw_text_utf8(cell, make_rect(col_left[8] + 4.0f, ry, col_right[8] - 8.0f, ry + kRowHeight),
                                     t.text_secondary, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (is_exp_child) renderer_.pop_clip();
    }
    renderer_.pop_clip();
    if (icon_more_pending) schedule_icon_probe_followup();

    draw_vertical_scrollbar(t, make_rect(card.right - kScrollbarThickness, list_viewport_.top, card.right - 1.0f, list_viewport_.bottom),
                            std::max(0.0f, static_cast<float>(total_rows) * kRowHeight - exp_shift), view_h);
    if (need_hscroll) {
        draw_horizontal_scrollbar(t, make_rect(card.left + 1.0f, card.bottom - kScrollbarThickness, card.right - kScrollbarThickness, card.bottom - 1.0f),
                                  total_cols_w, view_w);
    }

    if (has_sel) {
        const RectF fb = make_rect(area.left, card.bottom + 6.0f, area.right, area.bottom);
        renderer_.draw_card(fb, t, 6.0f, true);
        char info[440];
        const char* det_fmt = i18n::tr_utf8(lang_, i18n::S::DetailBarFmt);
        const char* prot_path = i18n::tr_utf8(lang_, i18n::S::ProtectedSysProc);
        ht::win::fmt_a(info, sizeof(info), det_fmt,
                      selected_pid_,
                      selected_details_.company_name.empty() ? "—" : selected_details_.company_name.c_str(),
                      selected_details_.file_description.empty() ? "—" : selected_details_.file_description.c_str(),
                      core::priority_to_string(selected_details_.priority),
                      selected_details_.full_path.empty() ? prot_path : selected_details_.full_path.c_str());
        renderer_.draw_text_utf8(info, make_rect(fb.left + 12.0f, fb.top, fb.right - 12.0f, fb.bottom),
                                 t.text_secondary, FontStyle::Small);
    }
}

// =================================================================================================
// PAGE 2: PERFORMANCE (3-Line Cards + Zero-Void Detail Pane + GPU Engine Dropdowns)
// =================================================================================================
void AppWindow::draw_perf_left_cards(const theme::SemanticTheme& t, RectF left_pane) {
    perf_left_pane_rect_ = left_pane;

    const int cpu_cards = std::max(1, static_cast<int>(hw_specs_.cpu.socket_list.size()));
    const int disk_cards = std::max(1, static_cast<int>(hw_specs_.disks.size()));
    const int nic_cards = std::max(1, static_cast<int>(hw_specs_.nics.size()));
    const int gpu_cards = static_cast<int>(hw_specs_.gpus.size());
    const int card_count = cpu_cards + 1 + disk_cards + nic_cards + gpu_cards + (hw_specs_.npu.available ? 1 : 0);

    const float gap = std::clamp(left_pane.height() * 0.009f, 4.0f, 7.0f);
    // Keep cards readable and enable smooth vertical scrolling when many disks/NICs/GPUs/CPUs exist
    const float raw_fit_h = (left_pane.height() - gap * static_cast<float>(std::max(1, card_count - 1))) /
                            static_cast<float>(std::max(1, card_count));
    const float card_h = std::clamp(raw_fit_h, 58.0f, 72.0f);
    const float total_h = static_cast<float>(card_count) * card_h + static_cast<float>(std::max(0, card_count - 1)) * gap;
    perf_cards_max_scroll_ = std::max(0.0f, total_h - left_pane.height());
    perf_cards_scroll_y_ = std::clamp(perf_cards_scroll_y_, 0.0f, perf_cards_max_scroll_);

    const bool has_scroll = (perf_cards_max_scroll_ > 1.0f);
    const float card_right = has_scroll ? (left_pane.right - 7.0f) : left_pane.right;
    const float mg_w = std::clamp((card_right - left_pane.left) * 0.21f, 38.0f, 54.0f);
    const float mg_pad_y = std::clamp(card_h * 0.13f, 7.0f, 10.0f);
    float y = left_pane.top - perf_cards_scroll_y_;

    renderer_.push_clip(left_pane);

    auto draw_res_card = [&](PerfSelection sel, const wchar_t* line1_type, const char* line2_model, const char* line3_metric,
                             const core::RingBuffer<float, core::kHistoryCapacity>& hist, float max_v, theme::Color col) {
        if (y + card_h >= left_pane.top - 2.0f && y <= left_pane.bottom + 2.0f) {
            const RectF r = make_rect(left_pane.left, y, card_right, y + card_h);
            const int packed = pack_perf_sel(sel);
            const bool active = (perf_sel_ == sel);
            const bool hov = point_in_rect(hover_x_, hover_y_, left_pane) && point_in_rect(hover_x_, hover_y_, r);
            const bool prs = is_pressed(HitPerfSelect, packed);

            const theme::Color sel_bg = theme::blend_over(t.surface_selected, t.surface_card);
            const theme::Color hov_bg = theme::blend_over(t.surface_hover, t.surface_card);
            const theme::Color prs_bg = theme::blend_over(theme::with_alpha(col, 0.12f), t.surface_card);
            const theme::Color card_bg = prs ? prs_bg : (active ? sel_bg : (hov ? hov_bg : t.surface_card));

            renderer_.fill_rounded_rect(r, 8.0f, card_bg);
            renderer_.stroke_rounded_rect(r, 8.0f, (active || prs) ? col : (hov ? theme::blend_over(theme::with_alpha(col, 0.42f), t.border_subtle) : t.border_subtle), (active || prs) ? 1.35f : 1.0f);
            if (active) {
                renderer_.fill_rounded_rect(make_rect(r.left + 2.0f, r.top + 10.0f, r.left + 5.2f, r.bottom - 10.0f), 2.0f, col);
            }

            const RectF mg = make_rect(r.left + 9.0f, r.top + mg_pad_y, r.left + 9.0f + mg_w, r.bottom - mg_pad_y);
            renderer_.draw_sparkline(mg, hist, max_v, col);

            const float tx = mg.right + 7.0f;
            const float tr = r.right - 6.0f;
            const float l1_h = card_h * 0.31f;
            const float l2_h = card_h * 0.28f;
            renderer_.draw_text(line1_type, make_rect(tx, r.top + 4.0f, tr, r.top + 4.0f + l1_h), t.text_primary, FontStyle::BodyMedium);
            renderer_.draw_text_utf8(line2_model, make_rect(tx, r.top + 4.0f + l1_h, tr, r.top + 4.0f + l1_h + l2_h), t.text_secondary, FontStyle::Small);
            renderer_.draw_text_utf8(line3_metric, make_rect(tx, r.top + 4.0f + l1_h + l2_h, tr, r.bottom - 3.0f), t.text_muted, FontStyle::MonoSmall);

            const RectF hit_r = make_rect(r.left, std::max(r.top, left_pane.top), r.right, std::min(r.bottom, left_pane.bottom));
            add_hit(hit_r, HitPerfSelect, packed);
        }
        y += card_h + gap;
    };

    char m2[96], m3[96];
    wchar_t tbuf[96];

    // 1. CPU(s)
    if (hw_specs_.cpu.socket_list.size() > 1) {
        for (size_t si = 0; si < hw_specs_.cpu.socket_list.size(); ++si) {
            const auto& sock = hw_specs_.cpu.socket_list[si];
            ht::win::fmt_w(tbuf, 96, L"CPU %u", sock.socket_index);
            ht::win::fmt_a(m3, sizeof(m3), "%.0f%%  %.2f GHz", sock.util_percent, static_cast<double>(sock.current_mhz) / 1000.0);
            draw_res_card({PerfKind::Cpu, static_cast<int>(si)}, tbuf,
                          sock.short_name.empty() ? sock.brand_name.c_str() : sock.short_name.c_str(),
                          m3, sock.util_history, 100.0f, t.cpu_color);
        }
    } else {
        ht::win::fmt_a(m3, sizeof(m3), "%.0f%%  %.2f GHz", snapshot_.sys.total_cpu_percent,
                      static_cast<double>(hw_specs_.cpu.current_mhz) / 1000.0);
        draw_res_card({PerfKind::Cpu, 0}, L"CPU",
                      hw_specs_.cpu.short_name.empty() ? hw_specs_.cpu.brand_name.c_str() : hw_specs_.cpu.short_name.c_str(),
                      m3, snapshot_.cpu_history, 100.0f, t.cpu_color);
    }

    // 2. Memory
    const double u_gb = static_cast<double>(snapshot_.sys.mem_used_bytes) / (1024.0 * 1024.0 * 1024.0);
    const double t_gb = std::max(0.1, static_cast<double>(snapshot_.sys.mem_total_bytes) / (1024.0 * 1024.0 * 1024.0));
    const char* mem_lbl = i18n::tr_utf8(lang_, i18n::S::PerfMemory);
    const char* phys_mem_lbl = i18n::tr_utf8(lang_, i18n::S::PerfPhysicalMem);
    if (hw_specs_.ram_hw.speed_mts > 0) {
        ht::win::fmt_a(m2, sizeof(m2), "%s · %u MT/s",
                      hw_specs_.ram_hw.mem_type.empty() ? mem_lbl : hw_specs_.ram_hw.mem_type.c_str(),
                      hw_specs_.ram_hw.speed_mts);
    } else {
        ht::win::fmt_a(m2, sizeof(m2), "%s", hw_specs_.ram_hw.mem_type.empty() ? phys_mem_lbl : hw_specs_.ram_hw.mem_type.c_str());
    }
    ht::win::fmt_a(m3, sizeof(m3), "%.1f/%.1f GB (%.0f%%)", u_gb, t_gb, snapshot_.sys.mem_load_percent);
    draw_res_card({PerfKind::Memory, 0}, L(i18n::S::PerfMemory), m2, m3, snapshot_.mem_history, 100.0f, t.mem_color);

    // 3. Disk(s) with real dynamic drive letters per physical drive!
    const size_t dcnt = std::max<size_t>(1, hw_specs_.disks.size());
    for (size_t di = 0; di < dcnt; ++di) {
        const auto& d = hw_specs_.disks.empty() ? hw_specs_.disk_hw : hw_specs_.disks[di];
        wchar_t wletters[64]{};
        if (!d.drive_letters.empty()) {
            MultiByteToWideChar(CP_UTF8, 0, d.drive_letters.c_str(), -1, wletters, 64);
            ht::win::fmt_w(tbuf, 96, L"%ls %u (%ls)", L(i18n::S::PerfDisk), d.disk_index, wletters);
        } else {
            ht::win::fmt_w(tbuf, 96, L"%ls %u", L(i18n::S::PerfDisk), d.disk_index);
        }
        char rb[24], wb[24];
        const uint64_t disk_r = d.has_ioctl_rates ? d.read_bps : snapshot_.sys.disk_read_bps;
        const uint64_t disk_w = d.has_ioctl_rates ? d.write_bps : snapshot_.sys.disk_write_bps;
        core::ProcessModel::format_rate(disk_r, rb, sizeof(rb));
        core::ProcessModel::format_rate(disk_w, wb, sizeof(wb));
        ht::win::fmt_a(m3, sizeof(m3), "%.0f%%  %s/%s", d.active_percent, rb, wb);
        const auto& dhist = hw_specs_.disks.empty() ? hw_specs_.disk_active_history : d.active_history;
        draw_res_card({PerfKind::Disk, static_cast<int>(di)}, tbuf,
                      d.media_type.empty() ? i18n::tr_utf8(lang_, i18n::S::PerfDiskLocal) : d.media_type.c_str(),
                      m3, dhist, 100.0f, t.disk_color);
    }

    // 4. Network Adapter(s)
    int wifi_seen = 0, eth_seen = 0;
    const size_t ncnt = std::max<size_t>(1, hw_specs_.nics.size());
    for (size_t ni = 0; ni < ncnt; ++ni) {
        const auto& n = hw_specs_.nics.empty() ? hw_specs_.net : hw_specs_.nics[ni];
        const bool is_wifi = (n.type_label == "Wi-Fi");
        if (is_wifi) {
            ++wifi_seen;
            if (wifi_seen == 1) ht::win::fmt_w(tbuf, 96, L"WLAN");
            else ht::win::fmt_w(tbuf, 96, L"WLAN %d", wifi_seen);
        } else {
            ++eth_seen;
            if (eth_seen == 1) ht::win::fmt_w(tbuf, 96, L"%ls", L(i18n::S::PerfEthernet));
            else ht::win::fmt_w(tbuf, 96, L"%ls %d", L(i18n::S::PerfEthernet), eth_seen);
        }
        const auto& rx_h = hw_specs_.nics.empty() ? hw_specs_.net_rx_bps_history : n.rx_bits_history;
        const auto& tx_h = hw_specs_.nics.empty() ? hw_specs_.net_tx_bps_history : n.tx_bits_history;
        const auto n_scale = auto_scale_net_bps(rx_h, tx_h);
        const uint64_t rxb = hw_specs_.nics.empty() ? snapshot_.sys.net_recv_bps : (n.luid_value ? n.rx_bps : snapshot_.sys.net_recv_bps);
        const uint64_t txb = hw_specs_.nics.empty() ? snapshot_.sys.net_send_bps : (n.luid_value ? n.tx_bps : snapshot_.sys.net_send_bps);
        char rx[24], tx[24];
        format_mbps(rxb, rx, sizeof(rx));
        format_mbps(txb, tx, sizeof(tx));
        const char* no_nic = i18n::tr_utf8(lang_, i18n::S::PerfNoActiveNic);
        const char* net_line2 = (!n.ssid.empty()) ? n.ssid.c_str()
                                                  : (!n.name.empty() ? n.name.c_str() : (n.luid_value == 0 ? no_nic : "—"));
        const char* rs = i18n::tr_utf8(lang_, i18n::S::PerfNetRecvShort);
        const char* ss = i18n::tr_utf8(lang_, i18n::S::PerfNetSendShort);
        ht::win::fmt_a(m3, sizeof(m3), "%s %s  %s %s", rs, rx, ss, tx);
        draw_res_card({PerfKind::Network, static_cast<int>(ni)}, tbuf, net_line2, m3, rx_h, n_scale.ceiling, t.net_color);
    }

    // 5. GPU(s)
    for (size_t gi = 0; gi < hw_specs_.gpus.size(); ++gi) {
        const auto& g = hw_specs_.gpus[gi];
        ht::win::fmt_w(tbuf, 96, L"GPU %u", g.gpu_index);
        const double vram_gb = static_cast<double>(g.dedicated_used_bytes + g.shared_used_bytes) / (1024.0 * 1024.0 * 1024.0);
        const char* vram_s = i18n::tr_utf8(lang_, i18n::S::PerfVramShort);
        ht::win::fmt_a(m3, sizeof(m3), "%.0f%%  (%s %.1f GB)", g.util_overall, vram_s, vram_gb);
        draw_res_card({PerfKind::Gpu, static_cast<int>(gi)}, tbuf, g.name.c_str(), m3, g.util_history, 100.0f, t.gpu_color);
    }

    // 6. NPU
    if (hw_specs_.npu.available) {
        const auto& n = hw_specs_.npu;
        const double sh_mb = static_cast<double>(n.shared_used_bytes) / (1024.0 * 1024.0);
        if (sh_mb >= 1024.0) ht::win::fmt_a(m3, sizeof(m3), "%.0f%%  (%.1f GB)", n.util_percent, sh_mb / 1024.0);
        else ht::win::fmt_a(m3, sizeof(m3), "%.0f%%  (%.0f MB)", n.util_percent, sh_mb);
        draw_res_card({PerfKind::Npu, 0}, L"NPU 0", n.name.c_str(), m3, n.util_history, 100.0f, t.npu_color);
    }

    renderer_.pop_clip();

    if (has_scroll) {
        const float track_h = left_pane.height();
        const float thumb_h = std::max(24.0f, track_h * (track_h / total_h));
        const float thumb_y = left_pane.top + (track_h - thumb_h) * (perf_cards_scroll_y_ / perf_cards_max_scroll_);
        renderer_.fill_rounded_rect(make_rect(left_pane.right - 3.5f, thumb_y, left_pane.right - 0.5f, thumb_y + thumb_h),
                                    2.0f, theme::with_alpha(t.text_muted, 0.45f));
    }
}

void AppWindow::draw_performance_page(const theme::SemanticTheme& t, RectF area) {
    const float lw = std::clamp(perf_left_width_, 182.0f, std::min(340.0f, area.width() * 0.37f));
    const RectF left_pane = make_rect(area.left, area.top, area.left + lw, area.bottom);
    const RectF right_pane = make_rect(left_pane.right + 10.0f, area.top, area.right, area.bottom);

    draw_perf_left_cards(t, left_pane);
    add_hit(make_rect(left_pane.right + 1.0f, area.top, right_pane.left - 1.0f, area.bottom), HitPerfSplitter);

    renderer_.draw_card(right_pane, t, 10.0f);
    add_hit(right_pane, HitPerfPaneArea);

    const float pad_x = std::clamp(right_pane.width() * 0.024f, 10.0f, 18.0f);
    const float pad_y = std::clamp(right_pane.height() * 0.018f, 8.0f, 12.0f);
    const RectF inner = make_rect(right_pane.left + pad_x, right_pane.top + pad_y, right_pane.right - pad_x, right_pane.bottom - pad_y);
    switch (perf_sel_.kind) {
        case PerfKind::Cpu: draw_perf_cpu(t, inner, false, perf_sel_.index); break;
        case PerfKind::Memory: draw_perf_memory(t, inner, false); break;
        case PerfKind::Disk: draw_perf_disk(t, inner, false, perf_sel_.index); break;
        case PerfKind::Network: draw_perf_network(t, inner, false, perf_sel_.index); break;
        case PerfKind::Gpu: draw_perf_gpu(t, inner, false, perf_sel_.index); break;
        case PerfKind::Npu: draw_perf_npu(t, inner, false); break;
    }
}

void AppWindow::draw_perf_cpu(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only, int socket_idx) {
    const bool multi_sock = (hw_specs_.cpu.socket_list.size() > 1);
    const size_t si = multi_sock ? std::clamp<size_t>(static_cast<size_t>(std::max(0, socket_idx)), 0, hw_specs_.cpu.socket_list.size() - 1) : 0;
    const auto* sock = multi_sock ? &hw_specs_.cpu.socket_list[si] : nullptr;
    const float disp_util = sock ? sock->util_percent : snapshot_.sys.total_cpu_percent;
    const float disp_kern = sock ? sock->kernel_percent : snapshot_.sys.kernel_cpu_percent;
    const uint32_t disp_mhz = sock ? sock->current_mhz : hw_specs_.cpu.current_mhz;
    const std::string& disp_brand = sock ? sock->brand_name : hw_specs_.cpu.brand_name;
    const auto& disp_hist = sock ? sock->util_history : snapshot_.cpu_history;
    const auto& disp_khist = sock ? sock->kernel_history : snapshot_.kernel_history;

    wchar_t cpu_title[32];
    if (multi_sock) ht::win::fmt_w(cpu_title, 32, L"CPU %u", sock->socket_index);
    else ht::win::fmt_w(cpu_title, 32, L"CPU");

    char sub[64];
    ht::win::fmt_a(sub, sizeof(sub), "%.1f%%  %.2f GHz", disp_util, static_cast<double>(disp_mhz) / 1000.0);
    renderer_.draw_text(cpu_title, make_rect(pane.left, pane.top, pane.left + 84.0f, pane.top + 26.0f),
                        t.text_primary, compact_graph_only ? FontStyle::Heading : FontStyle::Title);
    if (compact_graph_only) {
        renderer_.draw_text_utf8(sub, make_rect(pane.left + 72.0f, pane.top + 2.0f, pane.right, pane.top + 24.0f),
                                 t.cpu_color, FontStyle::Heading, TextAlign::Right);
    } else {
        const SegItem cpu_modes[2] = {
            {L(i18n::S::PerfToggleOverall), 0, !cpu_logical_grid_},
            {L(i18n::S::PerfToggleLogical), 1, cpu_logical_grid_},
        };
        const float cm0_w = std::max(76.0f, std::ceil(renderer_.measure_text_width(cpu_modes[0].lbl, FontStyle::SmallBold)) + 18.0f);
        const float cm1_w = std::max(76.0f, std::ceil(renderer_.measure_text_width(cpu_modes[1].lbl, FontStyle::SmallBold)) + 18.0f);
        const float cm_track_w = cm0_w + cm1_w + 9.0f;
        const float brand_right = pane.right - cm_track_w - 10.0f;
        if (brand_right > pane.left + 96.0f) {
            renderer_.draw_text_utf8(disp_brand, make_rect(pane.left + 86.0f, pane.top + 4.0f, brand_right, pane.top + 26.0f),
                                     t.text_secondary, FontStyle::Heading, TextAlign::Right);
        }
        const float lx[2] = {3.0f, 3.0f + cm0_w + 3.0f};
        const float ly[2] = {3.0f, 3.0f};
        const float sw[2] = {cm0_w, cm1_w};
        draw_segmented_track(t, SegCpuGraph, make_rect(pane.right - cm_track_w, pane.top, pane.right, pane.top + 28.0f),
                             cpu_modes, 2, lx, ly, sw, 22.0f, HitCpuGraphToggle);
    }

    const float bot_y = compact_graph_only ? pane.bottom : std::max(pane.top + 180.0f, pane.bottom - 166.0f);
    const RectF chart_r = make_rect(pane.left, pane.top + 30.0f, pane.right, compact_graph_only ? pane.bottom : (bot_y - 10.0f));

    const float tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
    if (!cpu_logical_grid_) {
        Renderer::ChartHoverSpec hv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::Percent, 1.0f, L(i18n::S::PerfUtilization), L(i18n::S::PerfKernelTime)};
        renderer_.draw_text(L(i18n::S::PerfCpuChartTitle),
                            make_rect(chart_r.left, chart_r.top, chart_r.right - 46.0f, chart_r.top + 16.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_area_chart(chart_r, disp_hist, &disp_khist, 100.0f,
                                  t.cpu_color, t.cpu_kernel_color, t, true, L"100%", true, &hv);
    } else {
        std::vector<uint32_t> show_cores;
        if (sock && !sock->core_indices.empty()) {
            for (uint32_t ci : sock->core_indices) {
                if (ci < static_cast<uint32_t>(core::HardwareSpecs::kTrackedCores) && ci < snapshot_.sys.logical_cores) {
                    show_cores.push_back(ci);
                }
            }
        } else {
            const uint32_t cores = std::min<uint32_t>(snapshot_.sys.logical_cores, static_cast<uint32_t>(core::HardwareSpecs::kTrackedCores));
            for (uint32_t c = 0; c < cores; ++c) show_cores.push_back(c);
        }
        const uint32_t ncores = std::max<uint32_t>(1, static_cast<uint32_t>(show_cores.size()));
        const uint32_t cols = (ncores <= 4) ? 2 : ((ncores <= 16) ? 4 : 8);
        const uint32_t rows = (ncores + cols - 1) / cols;
        const float gap = 6.0f;
        const float cw = (chart_r.width() - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        const float ch = (chart_r.height() - gap * static_cast<float>(rows - 1)) / static_cast<float>(rows);
        Renderer::ChartHoverSpec hv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::Percent, 1.0f, nullptr, nullptr};
        for (uint32_t k = 0; k < show_cores.size(); ++k) {
            const uint32_t c = show_cores[k];
            const float x0 = chart_r.left + static_cast<float>(k % cols) * (cw + gap);
            const float y0 = chart_r.top + static_cast<float>(k / cols) * (ch + gap);
            const RectF cell = make_rect(x0, y0, x0 + cw, y0 + ch);
            renderer_.draw_mini_core_graph(cell, hw_specs_.core_histories[c], t.cpu_color, t, &hv);
            char lbl[24];
            ht::win::fmt_a(lbl, sizeof(lbl), "CPU %u  %.0f%%", c, snapshot_.sys.core_cpu_percent[c]);
            renderer_.draw_text_utf8(lbl, make_rect(cell.left + 6.0f, cell.top + 3.0f, cell.right - 6.0f, cell.top + 17.0f),
                                     t.text_secondary, FontStyle::MonoSmall);
        }
    }

    if (compact_graph_only) return;

    const float split_x = pane.left + pane.width() * 0.56f;
    const float col_step = (split_x - pane.left - 10.0f) / 3.0f;
    const float row_step = std::clamp((pane.bottom - bot_y) / 3.0f, 44.0f, 54.0f);
    const FontStyle mfont = (col_step < 110.0f) ? FontStyle::HeroCompact : FontStyle::HeroMetric;
    auto draw_metric = [&](float mx, float my, const wchar_t* label, const char* val, theme::Color col) {
        renderer_.draw_text(label, make_rect(mx, my, mx + col_step - 4.0f, my + 15.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(val, make_rect(mx, my + 15.0f, mx + col_step - 4.0f, my + 40.0f), col, mfont);
    };

    char b[48];
    ht::win::fmt_a(b, sizeof(b), "%.1f%%", disp_util); draw_metric(pane.left, bot_y, L(i18n::S::PerfUtilization), b, t.cpu_color);
    ht::win::fmt_a(b, sizeof(b), "%.2f GHz", static_cast<double>(disp_mhz) / 1000.0); draw_metric(pane.left + col_step, bot_y, L(i18n::S::PerfSpeed), b, t.text_primary);
    ht::win::fmt_a(b, sizeof(b), "%.1f%%", disp_kern); draw_metric(pane.left + col_step * 2.0f, bot_y, L(i18n::S::PerfKernelTime), b, t.cpu_kernel_color);
    ht::win::fmt_a(b, sizeof(b), "%u", snapshot_.sys.process_count); draw_metric(pane.left, bot_y + row_step, L(i18n::S::PerfProcesses), b, t.text_primary);
    ht::win::fmt_a(b, sizeof(b), "%u", snapshot_.sys.thread_count); draw_metric(pane.left + col_step, bot_y + row_step, L(i18n::S::PerfThreads), b, t.text_primary);
    ht::win::fmt_a(b, sizeof(b), "%u", snapshot_.sys.handle_count); draw_metric(pane.left + col_step * 2.0f, bot_y + row_step, L(i18n::S::PerfHandles), b, t.text_primary);
    core::ProcessModel::format_uptime(snapshot_.sys.uptime_seconds, b, sizeof(b));
    renderer_.draw_text(L(i18n::S::PerfUptime), make_rect(pane.left, bot_y + row_step * 2.0f, pane.left + 160.0f, bot_y + row_step * 2.0f + 15.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(b, make_rect(pane.left, bot_y + row_step * 2.0f + 15.0f, split_x - 12.0f, bot_y + row_step * 2.0f + 40.0f), t.text_primary, mfont);

    renderer_.draw_line(split_x - 8.0f, bot_y, split_x - 8.0f, pane.bottom, t.border_subtle, 1.0f);
    const float spec_x = split_x + 4.0f;
    const float spec_w = std::max(100.0f, pane.right - spec_x);
    const float spec_step = std::clamp((pane.bottom - bot_y) / (hw_specs_.cpu.numa_nodes > 1 ? 9.0f : 8.0f), 16.0f, 20.5f);
    float sy = bot_y;
    auto draw_spec = [&](const wchar_t* k, const char* v) {
        if (sy + 16.0f > pane.bottom + 2.0f) return;
        renderer_.draw_text(k, make_rect(spec_x, sy, spec_x + spec_w * 0.56f, sy + 16.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(spec_x + spec_w * 0.36f, sy, pane.right, sy + 16.0f), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        sy += spec_step;
    };
    ht::win::fmt_a(b, sizeof(b), "%.2f GHz", static_cast<double>(sock ? sock->base_mhz : hw_specs_.cpu.base_mhz) / 1000.0); draw_spec(L(i18n::S::PerfBaseSpeed), b);
    ht::win::fmt_a(b, sizeof(b), "%u", hw_specs_.cpu.sockets); draw_spec(L(i18n::S::PerfSockets), b);
    if (hw_specs_.cpu.numa_nodes > 1) {
        ht::win::fmt_a(b, sizeof(b), "%u", hw_specs_.cpu.numa_nodes); draw_spec(L"NUMA:", b);
    }
    ht::win::fmt_a(b, sizeof(b), "%u", sock ? sock->physical_cores : hw_specs_.cpu.physical_cores); draw_spec(L(i18n::S::PerfCores), b);
    ht::win::fmt_a(b, sizeof(b), "%u", sock ? sock->logical_cores : hw_specs_.cpu.logical_cores); draw_spec(L(i18n::S::PerfLogicalProcs), b);
    draw_spec(L(i18n::S::PerfVirtualization),
              i18n::tr_utf8(lang_, hw_specs_.cpu.virtualization_enabled ? i18n::S::StateEnabled : i18n::S::StateDisabled));
    format_cache_kb(hw_specs_.cpu.l1_cache_bytes, b, sizeof(b)); draw_spec(L(i18n::S::PerfL1Cache), b);
    format_cache_kb(hw_specs_.cpu.l2_cache_bytes, b, sizeof(b)); draw_spec(L(i18n::S::PerfL2Cache), b);
    format_cache_kb(hw_specs_.cpu.l3_cache_bytes, b, sizeof(b)); draw_spec(L(i18n::S::PerfL3Cache), b);
}

void AppWindow::draw_perf_memory(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only) {
    renderer_.draw_text(L(i18n::S::PerfMemory), make_rect(pane.left, pane.top, pane.left + 110.0f, pane.top + 26.0f),
                        t.text_primary, compact_graph_only ? FontStyle::Heading : FontStyle::Title);
    char hdr_r[96];
    if (compact_graph_only) {
        ht::win::fmt_a(hdr_r, sizeof(hdr_r), "%.1f / %.1f GB (%.0f%%)",
                      static_cast<double>(snapshot_.sys.mem_used_bytes) / (1024.0 * 1024.0 * 1024.0),
                      static_cast<double>(snapshot_.sys.mem_total_bytes) / (1024.0 * 1024.0 * 1024.0),
                      snapshot_.sys.mem_load_percent);
    } else {
        const char* phys_mem_lbl = i18n::tr_utf8(lang_, i18n::S::PerfPhysicalMem);
        ht::win::fmt_a(hdr_r, sizeof(hdr_r), "%.1f GB %s",
                      static_cast<double>(hw_specs_.installed_ram_bytes) / (1024.0 * 1024.0 * 1024.0),
                      hw_specs_.ram_hw.mem_type.empty() ? phys_mem_lbl : hw_specs_.ram_hw.mem_type.c_str());
    }
    renderer_.draw_text_utf8(hdr_r, make_rect(pane.left + 84.0f, pane.top + 2.0f, pane.right, pane.top + 26.0f),
                             compact_graph_only ? t.mem_color : t.text_secondary, FontStyle::Heading, TextAlign::Right);

    const float bot_y = compact_graph_only ? pane.bottom : std::max(pane.top + 220.0f, pane.bottom - 162.0f);
    const float comp_top = bot_y - 46.0f;
    const RectF chart_r = make_rect(pane.left, pane.top + 30.0f, pane.right, compact_graph_only ? pane.bottom : (comp_top - 8.0f));

    const float tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
    const float tot_gb = static_cast<float>(static_cast<double>(snapshot_.sys.mem_total_bytes) / (1024.0 * 1024.0 * 1024.0));
    Renderer::ChartHoverSpec mem_hv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::MemoryGb, tot_gb, L(i18n::S::PerfMemInUse), nullptr};
    wchar_t max_ram_lbl[32];
    ht::win::fmt_w(max_ram_lbl, 32, L"%.1f GB", static_cast<double>(tot_gb));
    renderer_.draw_text(L(i18n::S::PerfMemUsageTitle), make_rect(chart_r.left, chart_r.top, chart_r.left + 160.0f, chart_r.top + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_area_chart(chart_r, snapshot_.mem_history, nullptr, 100.0f, t.mem_color, t.mem_color, t, true, max_ram_lbl, true, &mem_hv);

    if (compact_graph_only) return;

    renderer_.draw_text(L(i18n::S::PerfMemCompTitle),
                        make_rect(pane.left, comp_top, pane.right, comp_top + 16.0f), t.text_muted, FontStyle::Small);
    const RectF bar = make_rect(pane.left, comp_top + 18.0f, pane.right, comp_top + 36.0f);
    const float bw = bar.width();
    const double tot = std::max<double>(1.0, static_cast<double>(snapshot_.sys.mem_total_bytes));
    const float r_used = static_cast<float>(std::clamp(snapshot_.sys.mem_used_bytes / tot, 0.0, 1.0));
    const float r_cache = static_cast<float>(std::clamp(snapshot_.sys.mem_cached_bytes / tot, 0.0, 1.0 - r_used));
    renderer_.fill_rounded_rect(bar, 4.0f, t.surface_subtle);
    if (r_used > 0.005f) renderer_.fill_rounded_rect(make_rect(bar.left, bar.top, bar.left + bw * r_used, bar.bottom), 4.0f, t.mem_color);
    if (r_cache > 0.005f) renderer_.fill_rect(make_rect(bar.left + bw * r_used, bar.top, bar.left + bw * (r_used + r_cache), bar.bottom), theme::with_alpha(t.accent, 0.65f));
    renderer_.stroke_rounded_rect(bar, 4.0f, t.border_subtle, 1.0f);

    const float split_x = pane.left + pane.width() * 0.57f;
    const float left_area_w = split_x - pane.left - 8.0f;
    const float col0_w = left_area_w * 0.56f;
    const float col1_w = left_area_w - col0_w;
    const float row_step = std::clamp((pane.bottom - bot_y) / 3.0f, 44.0f, 54.0f);
    auto draw_m = [&](float mx, float my, float mw, const wchar_t* lbl, const char* v, theme::Color col, bool wide_val = false) {
        FontStyle vf = FontStyle::HeroMetric;
        if (wide_val && mw < 120.0f) vf = FontStyle::BodyMedium;
        else if (mw < 125.0f || (wide_val && mw < 165.0f)) vf = FontStyle::HeroCompact;
        renderer_.draw_text(lbl, make_rect(mx, my, mx + mw - 4.0f, my + 15.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(mx, my + 15.0f, mx + mw - 2.0f, my + 40.0f), col, vf);
    };

    char b1[48], b2[48], b3[64];
    core::ProcessModel::format_bytes(snapshot_.sys.mem_used_bytes, b1, sizeof(b1)); draw_m(pane.left, bot_y, col0_w, L(i18n::S::PerfMemInUse), b1, t.mem_color);
    core::ProcessModel::format_bytes(snapshot_.sys.mem_available_bytes, b1, sizeof(b1)); draw_m(pane.left + col0_w, bot_y, col1_w, L(i18n::S::PerfMemAvailable), b1, t.text_primary);
    if (snapshot_.sys.mem_commit_limit_bytes >= (1ULL << 30)) {
        const double cu = static_cast<double>(snapshot_.sys.mem_commit_used_bytes) / (1024.0 * 1024.0 * 1024.0);
        const double cl = static_cast<double>(snapshot_.sys.mem_commit_limit_bytes) / (1024.0 * 1024.0 * 1024.0);
        ht::win::fmt_a(b3, sizeof(b3), "%.1f/%.1f GB", cu, cl);
    } else {
        core::ProcessModel::format_bytes(snapshot_.sys.mem_commit_used_bytes, b1, sizeof(b1));
        core::ProcessModel::format_bytes(snapshot_.sys.mem_commit_limit_bytes, b2, sizeof(b2));
        ht::win::fmt_a(b3, sizeof(b3), "%s/%s", b1, b2);
    }
    draw_m(pane.left, bot_y + row_step, col0_w, L(i18n::S::PerfMemCommitted), b3, t.text_primary, true);
    core::ProcessModel::format_bytes(snapshot_.sys.mem_cached_bytes, b1, sizeof(b1)); draw_m(pane.left + col0_w, bot_y + row_step, col1_w, L(i18n::S::PerfMemCached), b1, t.accent);
    core::ProcessModel::format_bytes(snapshot_.sys.mem_paged_pool_bytes, b1, sizeof(b1)); draw_m(pane.left, bot_y + row_step * 2.0f, col0_w, L(i18n::S::PerfMemPagedPool), b1, t.text_secondary);
    core::ProcessModel::format_bytes(snapshot_.sys.mem_nonpaged_pool_bytes, b1, sizeof(b1)); draw_m(pane.left + col0_w, bot_y + row_step * 2.0f, col1_w, L(i18n::S::PerfMemNonPagedPool), b1, t.text_secondary);

    renderer_.draw_line(split_x - 8.0f, bot_y, split_x - 8.0f, pane.bottom, t.border_subtle, 1.0f);
    const float spec_x = split_x + 4.0f;
    const float spec_w = std::max(100.0f, pane.right - spec_x);
    const float spec_step = std::clamp((pane.bottom - bot_y) / 6.0f, 19.0f, 23.0f);
    float sy = bot_y;
    auto spec = [&](const wchar_t* k, const char* v) {
        if (sy + 18.0f > pane.bottom + 2.0f) return;
        renderer_.draw_text(k, make_rect(spec_x, sy, spec_x + spec_w * 0.62f, sy + 18.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(spec_x + spec_w * 0.34f, sy, pane.right, sy + 18.0f), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        sy += spec_step;
    };
    if (hw_specs_.ram_hw.speed_mts > 0) {
        ht::win::fmt_a(b1, sizeof(b1), "%u MT/s", hw_specs_.ram_hw.speed_mts);
        spec(L(i18n::S::PerfMemSpeed), b1);
    }
    if (hw_specs_.ram_hw.slots_total > 0) {
        ht::win::fmt_a(b1, sizeof(b1), "%u / %u", hw_specs_.ram_hw.slots_used, hw_specs_.ram_hw.slots_total);
        spec(L(i18n::S::PerfMemSlots), b1);
    }
    if (!hw_specs_.ram_hw.form_factor.empty()) {
        const char* ff = hw_specs_.ram_hw.form_factor.c_str();
        if (hw_specs_.ram_hw.form_factor == "On-board") ff = i18n::tr_utf8(lang_, i18n::S::PerfRamOnBoard);
        else if (hw_specs_.ram_hw.form_factor == "Module") ff = i18n::tr_utf8(lang_, i18n::S::PerfRamModule);
        spec(L(i18n::S::PerfMemFormFactor), ff);
    }
    core::ProcessModel::format_bytes(hw_specs_.hardware_reserved_bytes, b1, sizeof(b1)); spec(L(i18n::S::PerfMemHwReserved), b1);
    core::ProcessModel::format_bytes(hw_specs_.installed_ram_bytes, b1, sizeof(b1)); spec(L(i18n::S::PerfMemInstalled), b1);
    ht::win::fmt_a(b1, sizeof(b1), "%u KB", hw_specs_.page_size_bytes / 1024u); spec(L(i18n::S::PerfMemPageSize), b1);
}

void AppWindow::draw_perf_disk(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only, int disk_idx) {
    const size_t di = hw_specs_.disks.empty() ? 0 : std::clamp<size_t>(static_cast<size_t>(std::max(0, disk_idx)), 0, hw_specs_.disks.size() - 1);
    const auto& d = hw_specs_.disks.empty() ? hw_specs_.disk_hw : hw_specs_.disks[di];
    const auto& dvols = hw_specs_.disks.empty() ? hw_specs_.volumes : d.volumes;
    const auto& act_h = hw_specs_.disks.empty() ? hw_specs_.disk_active_history : d.active_history;
    const auto& rd_h = hw_specs_.disks.empty() ? hw_specs_.disk_read_bps_history : d.read_bps_history;
    const auto& wr_h = hw_specs_.disks.empty() ? hw_specs_.disk_write_bps_history : d.write_bps_history;

    wchar_t title_w[96];
    if (!d.drive_letters.empty()) {
        wchar_t wl[64]{};
        MultiByteToWideChar(CP_UTF8, 0, d.drive_letters.c_str(), -1, wl, 64);
        ht::win::fmt_w(title_w, 96, L"%ls %u (%ls)", L(i18n::S::PerfDisk), d.disk_index, wl);
    } else {
        ht::win::fmt_w(title_w, 96, L"%ls %u", L(i18n::S::PerfDisk), d.disk_index);
    }
    const float title_w_px = std::min(pane.width() * 0.52f, std::max(150.0f, std::ceil(renderer_.measure_text_width(title_w, compact_graph_only ? FontStyle::Heading : FontStyle::Title)) + 8.0f));
    renderer_.draw_text(title_w, make_rect(pane.left, pane.top, pane.left + title_w_px, pane.top + 26.0f),
                        t.text_primary, compact_graph_only ? FontStyle::Heading : FontStyle::Title);
    char rb[32], wb[32], actb[32], respb[32];
    const uint64_t disk_r = d.has_ioctl_rates ? d.read_bps : snapshot_.sys.disk_read_bps;
    const uint64_t disk_w = d.has_ioctl_rates ? d.write_bps : snapshot_.sys.disk_write_bps;
    core::ProcessModel::format_rate(disk_r, rb, sizeof(rb));
    core::ProcessModel::format_rate(disk_w, wb, sizeof(wb));
    ht::win::fmt_a(actb, sizeof(actb), "%.0f%%", d.active_percent);
    ht::win::fmt_a(respb, sizeof(respb), "%.1f ms", d.avg_response_ms);

    const char* disk_media = d.media_type.empty() ? i18n::tr_utf8(lang_, i18n::S::PerfDiskLocal) : d.media_type.c_str();
    if (compact_graph_only) {
        char sub[80];
        ht::win::fmt_a(sub, sizeof(sub), "%.0f%%  ·  %s / %s", d.active_percent, rb, wb);
        renderer_.draw_text_utf8(sub, make_rect(pane.left + title_w_px, pane.top + 2.0f, pane.right, pane.top + 26.0f),
                                 t.disk_color, FontStyle::Mono, TextAlign::Right);
    } else {
        std::string right_hdr = d.model;
        if (right_hdr.empty()) {
            char vbuf[64];
            ht::win::fmt_a(vbuf, sizeof(vbuf), i18n::tr_utf8(lang_, i18n::S::PerfVolumeCountFmt), static_cast<unsigned>(dvols.size()));
            right_hdr = std::string(disk_media) + " · " + (dvols.empty() ? i18n::tr_utf8(lang_, i18n::S::PerfDiskFixed) : vbuf);
        }
        renderer_.draw_text_utf8(right_hdr, make_rect(pane.left + title_w_px + 4.0f, pane.top + 4.0f, pane.right, pane.top + 26.0f),
                                 t.text_secondary, FontStyle::Heading, TextAlign::Right);
    }

    const float tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
    const float bot_y = compact_graph_only ? pane.bottom : std::max(pane.top + 220.0f, pane.bottom - 148.0f);
    const float charts_top = pane.top + 30.0f;
    const float charts_h = std::max(120.0f, (compact_graph_only ? pane.bottom : (bot_y - 10.0f)) - charts_top);

    const float main_h = charts_h * 0.56f;
    const RectF main_r = make_rect(pane.left, charts_top, pane.right, charts_top + main_h);
    Renderer::ChartHoverSpec act_hv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::Percent, 1.0f, L(i18n::S::PerfDiskActiveTime), nullptr};
    renderer_.draw_text(L(i18n::S::PerfDiskActiveTime),
                        make_rect(main_r.left, main_r.top, main_r.right - 56.0f, main_r.top + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_area_chart(main_r, act_h, nullptr, 100.0f,
                              t.disk_color, t.disk_color, t, true, L"100%", true, &act_hv);

    const float sub_top = charts_top + main_h + 6.0f;
    const RectF sub_r = make_rect(pane.left, sub_top, pane.right, charts_top + charts_h);
    const auto scale = auto_scale_disk_bps(rd_h, wr_h);
    Renderer::ChartHoverSpec rate_hv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::DiskBytesPerSec, 1.0f, L(i18n::S::PerfDiskRead), L(i18n::S::PerfDiskWrite)};
    renderer_.draw_text(L(i18n::S::PerfDiskTransferRate),
                        make_rect(sub_r.left, sub_r.top, sub_r.right - 74.0f, sub_r.top + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_area_chart(sub_r, rd_h, &wr_h,
                              scale.ceiling, t.disk_color, t.warn, t, true, scale.label, true, &rate_hv);

    if (compact_graph_only) return;

    const float split_x = pane.left + pane.width() * 0.50f;
    const float col_w = (split_x - pane.left - 10.0f) * 0.5f;
    const float row_step = std::clamp((pane.bottom - bot_y) * 0.5f, 52.0f, 68.0f);
    const FontStyle mfont = (col_w < 130.0f) ? FontStyle::HeroCompact : FontStyle::HeroMetric;
    auto draw_dm = [&](float mx, float my, const wchar_t* lbl, const char* v, theme::Color col) {
        renderer_.draw_text(lbl, make_rect(mx, my, mx + col_w - 4.0f, my + 16.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(mx, my + 16.0f, mx + col_w - 4.0f, my + 44.0f), col, mfont);
    };
    draw_dm(pane.left, bot_y, L(i18n::S::PerfDiskActiveTime), actb, t.disk_color);
    draw_dm(pane.left + col_w, bot_y, L(i18n::S::PerfDiskAvgResp), respb, t.text_primary);
    draw_dm(pane.left, bot_y + row_step, L(i18n::S::PerfDiskRead), rb, t.disk_color);
    draw_dm(pane.left + col_w, bot_y + row_step, L(i18n::S::PerfDiskWrite), wb, t.warn);

    renderer_.draw_line(split_x - 8.0f, bot_y, split_x - 8.0f, pane.bottom, t.border_subtle, 1.0f);
    char hdr_vol[96];
    if (d.capacity_bytes > 0) {
        char capb[24];
        core::ProcessModel::format_bytes(d.capacity_bytes, capb, sizeof(capb));
        ht::win::fmt_a(hdr_vol, sizeof(hdr_vol), "%s  ·  %s", disk_media, capb);
    } else {
        ht::win::fmt_a(hdr_vol, sizeof(hdr_vol), "%s  ·  %s", disk_media, i18n::tr_utf8(lang_, i18n::S::PerfVolumesLabel));
    }
    renderer_.draw_text_utf8(hdr_vol, make_rect(split_x + 6.0f, bot_y, pane.right, bot_y + 19.0f), t.text_secondary, FontStyle::BodyMedium);
    float vy = bot_y + 24.0f;
    for (const auto& v : dvols) {
        if (vy + 34.0f > pane.bottom + 2.0f) break;
        const float ratio = v.total_bytes > 0 ? static_cast<float>(v.used_bytes) / static_cast<float>(v.total_bytes) : 0.0f;
        char u[24], tot[24], fr[24], line[128];
        core::ProcessModel::format_bytes(v.used_bytes, u, sizeof(u));
        core::ProcessModel::format_bytes(v.total_bytes, tot, sizeof(tot));
        core::ProcessModel::format_bytes(v.free_bytes, fr, sizeof(fr));
        ht::win::fmt_a(line, sizeof(line), "%s %s (%s)  ·  %s / %s",
                      v.root.c_str(), v.label.empty() ? i18n::tr_utf8(lang_, i18n::S::VolumeNoLabel) : v.label.c_str(), v.fs_name.c_str(), u, tot);
        renderer_.draw_text_utf8(line, make_rect(split_x + 6.0f, vy, pane.right, vy + 17.0f), t.text_primary, FontStyle::MonoSmall);
        renderer_.draw_bar(make_rect(split_x + 6.0f, vy + 20.0f, pane.right, vy + 28.0f),
                           ratio, t.surface_subtle, ratio > 0.88f ? t.danger : t.disk_color, 4.0f);
        vy += 36.0f;
    }
}

void AppWindow::draw_perf_network(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only, int nic_idx) {
    const size_t ni = hw_specs_.nics.empty() ? 0 : std::clamp<size_t>(static_cast<size_t>(std::max(0, nic_idx)), 0, hw_specs_.nics.size() - 1);
    const auto& n = hw_specs_.nics.empty() ? hw_specs_.net : hw_specs_.nics[ni];
    const auto& rx_h = hw_specs_.nics.empty() ? hw_specs_.net_rx_bps_history : n.rx_bits_history;
    const auto& tx_h = hw_specs_.nics.empty() ? hw_specs_.net_tx_bps_history : n.tx_bits_history;
    const uint64_t rxb = hw_specs_.nics.empty() ? snapshot_.sys.net_recv_bps : (n.luid_value ? n.rx_bps : snapshot_.sys.net_recv_bps);
    const uint64_t txb = hw_specs_.nics.empty() ? snapshot_.sys.net_send_bps : (n.luid_value ? n.tx_bps : snapshot_.sys.net_send_bps);

    int same_ord = 0;
    for (size_t i = 0; i <= ni && i < hw_specs_.nics.size(); ++i) {
        if ((hw_specs_.nics[i].type_label == "Wi-Fi") == (n.type_label == "Wi-Fi")) ++same_ord;
    }
    wchar_t ntitle[64];
    if (n.type_label == "Wi-Fi") {
        if (same_ord <= 1) ht::win::fmt_w(ntitle, 64, L"WLAN");
        else ht::win::fmt_w(ntitle, 64, L"WLAN %d", same_ord);
    } else {
        if (same_ord <= 1) ht::win::fmt_w(ntitle, 64, L"%ls", L(i18n::S::PerfEthernet));
        else ht::win::fmt_w(ntitle, 64, L"%ls %d", L(i18n::S::PerfEthernet), same_ord);
    }
    renderer_.draw_text(ntitle, make_rect(pane.left, pane.top, pane.left + 130.0f, pane.top + 26.0f),
                        t.text_primary, compact_graph_only ? FontStyle::Heading : FontStyle::Title);
    char rx[32], tx[32];
    format_mbps(rxb, rx, sizeof(rx));
    format_mbps(txb, tx, sizeof(tx));

    const char* nic_disp_name = (!n.name.empty()) ? n.name.c_str() : (n.luid_value == 0 ? i18n::tr_utf8(lang_, i18n::S::PerfNoActiveNic) : "—");
    if (compact_graph_only) {
        char sub[64];
        const char* rs = i18n::tr_utf8(lang_, i18n::S::PerfNetRecvShort);
        const char* ss = i18n::tr_utf8(lang_, i18n::S::PerfNetSendShort);
        ht::win::fmt_a(sub, sizeof(sub), "%s %s · %s %s", rs, rx, ss, tx);
        renderer_.draw_text_utf8(sub, make_rect(pane.left + 110.0f, pane.top + 2.0f, pane.right, pane.top + 26.0f),
                                 t.net_color, FontStyle::Mono, TextAlign::Right);
    } else {
        renderer_.draw_text_utf8(nic_disp_name, make_rect(pane.left + 125.0f, pane.top + 4.0f, pane.right, pane.top + 26.0f),
                                 t.text_secondary, FontStyle::Heading, TextAlign::Right);
    }

    const float bot_y = compact_graph_only ? pane.bottom : std::max(pane.top + 180.0f, pane.bottom - 152.0f);
    const RectF chart_r = make_rect(pane.left, pane.top + 30.0f, pane.right, compact_graph_only ? pane.bottom : (bot_y - 10.0f));

    const float tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
    const auto scale = auto_scale_net_bps(rx_h, tx_h);
    Renderer::ChartHoverSpec net_hv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::NetBitsPerSec, 1.0f, L(i18n::S::PerfNetRecv), L(i18n::S::PerfNetSend)};
    renderer_.draw_text(L(i18n::S::PerfNetChartTitle),
                        make_rect(chart_r.left, chart_r.top, chart_r.right - 74.0f, chart_r.top + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_area_chart(chart_r, rx_h, &tx_h,
                              scale.ceiling, t.net_color, t.accent, t, true, scale.label, true, &net_hv);

    if (compact_graph_only) return;

    const float split_x = pane.left + pane.width() * 0.44f;
    char trx[32], ttx[32];
    core::ProcessModel::format_bytes(n.total_rx_bytes, trx, sizeof(trx));
    core::ProcessModel::format_bytes(n.total_tx_bytes, ttx, sizeof(ttx));

    renderer_.draw_text(L(i18n::S::PerfNetRecv), make_rect(pane.left, bot_y, split_x, bot_y + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(rx, make_rect(pane.left, bot_y + 16.0f, split_x, bot_y + 43.0f), t.net_color, FontStyle::HeroMetric);
    renderer_.draw_text(L(i18n::S::PerfNetSend), make_rect(pane.left, bot_y + 62.0f, split_x, bot_y + 78.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(tx, make_rect(pane.left, bot_y + 78.0f, split_x, bot_y + 105.0f), t.accent, FontStyle::HeroMetric);

    renderer_.draw_line(split_x - 8.0f, bot_y, split_x - 8.0f, pane.bottom, t.border_subtle, 1.0f);
    const float spec_x = split_x + 4.0f;
    const float spec_w = std::max(100.0f, pane.right - spec_x);
    const int spec_rows = 5 + (!n.ssid.empty() ? 1 : 0) + (!n.ipv6.empty() ? 1 : 0);
    const float spec_step = std::clamp((pane.bottom - bot_y) / static_cast<float>(spec_rows), 16.5f, 21.5f);
    float sy = bot_y;
    auto spec = [&](const wchar_t* k, const char* v) {
        if (sy + 16.0f > pane.bottom + 2.0f) return;
        renderer_.draw_text(k, make_rect(spec_x, sy, spec_x + spec_w * 0.44f, sy + 16.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(spec_x + spec_w * 0.30f, sy, pane.right, sy + 16.0f), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        sy += spec_step;
    };
    if (!n.ssid.empty()) spec(L"SSID:", n.ssid.c_str());
    spec(L(i18n::S::PerfNetAdapterName), nic_disp_name);
    spec(L(i18n::S::PerfNetConnType), n.type_label.c_str());
    char spd[32];
    if (n.link_speed_bps >= 1'000'000'000ULL) ht::win::fmt_a(spd, sizeof(spd), "%.1f Gbps", static_cast<double>(n.link_speed_bps) / 1e9);
    else if (n.link_speed_bps > 0) ht::win::fmt_a(spd, sizeof(spd), "%.0f Mbps", static_cast<double>(n.link_speed_bps) / 1e6);
    else ht::win::fmt_a(spd, sizeof(spd), "—");
    spec(L(i18n::S::PerfNetLinkSpeed), spd);
    spec(L(i18n::S::PerfNetIpv4), n.ipv4.c_str());
    if (!n.ipv6.empty()) spec(L(i18n::S::PerfNetIpv6), n.ipv6.c_str());
    char tot_rxtx[72]; ht::win::fmt_a(tot_rxtx, sizeof(tot_rxtx), "%s / %s", trx, ttx); spec(L(i18n::S::PerfNetTotalRxTx), tot_rxtx);
}

void AppWindow::draw_perf_gpu(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only, int gpu_idx) {
    if (hw_specs_.gpus.empty() && !hw_specs_.gpu.available) {
        renderer_.draw_text(L(i18n::S::PerfNoGpu), pane, t.text_muted, FontStyle::Heading, TextAlign::Center);
        return;
    }
    const size_t gi = hw_specs_.gpus.empty() ? 0 : std::clamp<size_t>(static_cast<size_t>(std::max(0, gpu_idx)), 0, hw_specs_.gpus.size() - 1);
    const auto& g = hw_specs_.gpus.empty() ? hw_specs_.gpu : hw_specs_.gpus[gi];
    const size_t gs = std::min<size_t>(gi, gpu_quad_slots_.size() - 1);

    wchar_t gtitle[32];
    ht::win::fmt_w(gtitle, 32, L"GPU %u", g.gpu_index);
    renderer_.draw_text(gtitle, make_rect(pane.left, pane.top, pane.left + 84.0f, pane.top + 26.0f),
                        t.text_primary, compact_graph_only ? FontStyle::Heading : FontStyle::Title);
    if (compact_graph_only) {
        char sub[48];
        const char* vram_s = i18n::tr_utf8(lang_, i18n::S::PerfVramShort);
        ht::win::fmt_a(sub, sizeof(sub), "%.0f%%  (%s %.1f GB)", g.util_overall, vram_s,
                      static_cast<double>(g.dedicated_used_bytes + g.shared_used_bytes) / (1024.0 * 1024.0 * 1024.0));
        renderer_.draw_text_utf8(sub, make_rect(pane.left + 84.0f, pane.top + 2.0f, pane.right, pane.top + 26.0f),
                                 t.gpu_color, FontStyle::Mono, TextAlign::Right);
    } else {
        renderer_.draw_text_utf8(g.name, make_rect(pane.left + 90.0f, pane.top + 4.0f, pane.right, pane.top + 26.0f),
                                 t.text_secondary, FontStyle::Heading, TextAlign::Right);
    }

    const float bot_y = compact_graph_only ? pane.bottom : std::max(pane.top + 260.0f, pane.bottom - 128.0f);
    const float charts_top = pane.top + 30.0f;
    const float charts_h = std::max(140.0f, (compact_graph_only ? pane.bottom : (bot_y - 10.0f)) - charts_top);
    const float quad_h = compact_graph_only ? charts_h : (charts_h * 0.58f);

    const float qgap_x = 12.0f;
    const float qgap_y = 8.0f;
    const float qw = (pane.width() - qgap_x) * 0.5f;
    const float qh = (quad_h - qgap_y) * 0.5f;

    for (int i = 0; i < 4; ++i) {
        const float x0 = pane.left + (i % 2) * (qw + qgap_x);
        const float y0 = charts_top + (i / 2) * (qh + qgap_y);

        const core::RingBuffer<float, core::kHistoryCapacity>* hist_ptr = &g.eng_3d_history;
        std::string label = (i == 0) ? "3D" : (i == 1 ? "Copy" : (i == 2 ? "Video Decode" : "Video Processing"));
        float val = (i == 0) ? g.util_3d : (i == 1 ? g.util_copy : (i == 2 ? g.util_video_decode : g.util_video_proc));

        if (!g.engines.empty()) {
            const int slot_idx = std::clamp(gpu_quad_slots_[gs][static_cast<size_t>(i)], 0, static_cast<int>(g.engines.size()) - 1);
            const auto& eng = g.engines[static_cast<size_t>(slot_idx)];
            label = eng.label;
            val = eng.util_percent;
            hist_ptr = &eng.history;
        }

        const RectF dd_rect = make_rect(x0, y0, std::min(x0 + qw - 44.0f, x0 + 185.0f), y0 + 18.0f);
        const bool dd_hov = point_in_rect(hover_x_, hover_y_, dd_rect);
        if (dd_hov) {
            renderer_.fill_rounded_rect(dd_rect, 4.0f, t.surface_hover);
        }
        char lbl[80];
        ht::win::fmt_a(lbl, sizeof(lbl), "%s \xE2\x96\xBE  (%.0f%%)", label.c_str(), val);
        renderer_.draw_text_utf8(lbl, make_rect(dd_rect.left + 2.0f, dd_rect.top, dd_rect.right, dd_rect.bottom),
                                 dd_hov ? t.accent : t.text_secondary, FontStyle::SmallBold);
        add_hit(dd_rect, HitGpuEngineDropdown, i);

        const float tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
        wchar_t weng[48]{};
        MultiByteToWideChar(CP_UTF8, 0, label.c_str(), -1, weng, 48);
        Renderer::ChartHoverSpec ghv{hover_x_, hover_y_, tick_sec, Renderer::ChartValueUnit::Percent, 1.0f, weng, nullptr};
        renderer_.draw_text(L"100%", make_rect(x0 + qw - 42.0f, y0, x0 + qw, y0 + 18.0f), t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        renderer_.draw_area_chart(make_rect(x0, y0 + 19.0f, x0 + qw, y0 + qh),
                                  *hist_ptr, nullptr, 100.0f, t.gpu_color, t.gpu_color, t, true, L"", false, &ghv);
    }

    if (compact_graph_only) return;

    const float mem_top = charts_top + quad_h + 10.0f;
    const float mem_bot = bot_y - 10.0f;

    const bool use_dedicated = (g.dedicated_total_bytes >= 512ULL * 1024ULL * 1024ULL) &&
                               (g.dedicated_used_bytes > 32ULL * 1024ULL * 1024ULL || g.shared_used_bytes == 0);
    const uint64_t mem_ceil = use_dedicated ? g.dedicated_total_bytes : g.shared_total_bytes;
    char mem_ceil_utf8[32];
    core::ProcessModel::format_bytes(mem_ceil, mem_ceil_utf8, sizeof(mem_ceil_utf8));
    wchar_t mem_ceil_w[32];
    MultiByteToWideChar(CP_UTF8, 0, mem_ceil_utf8, -1, mem_ceil_w, 32);

    const float gmem_gb = static_cast<float>(static_cast<double>(mem_ceil) / (1024.0 * 1024.0 * 1024.0));
    const float g_tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
    Renderer::ChartHoverSpec gmem_hv{hover_x_, hover_y_, g_tick_sec, Renderer::ChartValueUnit::MemoryGb, gmem_gb, L"VRAM", nullptr};
    renderer_.draw_text(L(use_dedicated ? i18n::S::PerfGpuDedMemChart : i18n::S::PerfGpuShrMemChart),
                        make_rect(pane.left, mem_top, pane.left + 260.0f, mem_top + 16.0f), t.text_secondary, FontStyle::SmallBold);
    renderer_.draw_area_chart(make_rect(pane.left, mem_top, pane.right, mem_bot),
                              g.mem_history, nullptr, 100.0f, t.gpu_color, t.gpu_color, t, true, mem_ceil_w, true, &gmem_hv);

    const float split_x = pane.left + pane.width() * 0.54f;
    const float cs = (split_x - pane.left) * 0.5f;
    char b1[32], b2[32], line[64];

    ht::win::fmt_a(b1, sizeof(b1), "%.0f%%", g.util_overall);
    renderer_.draw_text(L(i18n::S::PerfUtilization), make_rect(pane.left, bot_y, pane.left + cs, bot_y + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(b1, make_rect(pane.left, bot_y + 16.0f, pane.left + cs, bot_y + 43.0f), t.gpu_color, FontStyle::HeroMetric);

    core::ProcessModel::format_bytes(g.dedicated_used_bytes, b1, sizeof(b1));
    core::ProcessModel::format_bytes(g.dedicated_total_bytes, b2, sizeof(b2));
    ht::win::fmt_a(line, sizeof(line), "%s / %s", b1, b2);
    renderer_.draw_text(L(i18n::S::PerfGpuDedicated), make_rect(pane.left + cs, bot_y, split_x - 10.0f, bot_y + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(line, make_rect(pane.left + cs, bot_y + 16.0f, split_x - 10.0f, bot_y + 43.0f), t.text_primary, FontStyle::Heading);

    core::ProcessModel::format_bytes(g.shared_used_bytes, b1, sizeof(b1));
    core::ProcessModel::format_bytes(g.shared_total_bytes, b2, sizeof(b2));
    ht::win::fmt_a(line, sizeof(line), "%s / %s", b1, b2);
    renderer_.draw_text(L(i18n::S::PerfGpuShared), make_rect(pane.left, bot_y + 62.0f, split_x - 10.0f, bot_y + 78.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(line, make_rect(pane.left, bot_y + 78.0f, split_x - 10.0f, bot_y + 106.0f), t.accent, FontStyle::HeroMetric);

    renderer_.draw_line(split_x - 8.0f, bot_y, split_x - 8.0f, pane.bottom, t.border_subtle, 1.0f);
    const float spec_x = split_x + 4.0f;
    const float spec_w = std::max(100.0f, pane.right - spec_x);
    const float spec_step = std::clamp((pane.bottom - bot_y) / 5.0f, 19.0f, 23.0f);
    float sy = bot_y;
    auto spec = [&](const wchar_t* k, const char* v) {
        if (sy + 18.0f > pane.bottom + 2.0f) return;
        renderer_.draw_text(k, make_rect(spec_x, sy, spec_x + spec_w * 0.48f, sy + 18.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(spec_x + spec_w * 0.36f, sy, pane.right, sy + 18.0f), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        sy += spec_step;
    };
    spec(L(i18n::S::PerfGpuDriverVer), g.driver_version.empty() ? "—" : g.driver_version.c_str());
    spec(L(i18n::S::PerfGpuDriverDate), g.driver_date.empty() ? "—" : g.driver_date.c_str());
    spec(L(i18n::S::PerfGpuDxVer), g.directx_version.c_str());
    const char* pci_loc = g.pcie_location.empty() ? i18n::tr_utf8(lang_, i18n::S::PerfGpuPciBus0) : g.pcie_location.c_str();
    spec(L(i18n::S::PerfGpuLocation), pci_loc);
    spec(L(i18n::S::PerfGpuArch), i18n::tr_utf8(lang_, use_dedicated ? i18n::S::PerfGpuArchDedicated : i18n::S::PerfGpuArchUma));
}

void AppWindow::draw_perf_npu(const theme::SemanticTheme& t, RectF pane, bool compact_graph_only) {
    if (!hw_specs_.npu.available) {
        renderer_.draw_text(L(i18n::S::PerfNoNpu), pane, t.text_muted, FontStyle::Heading, TextAlign::Center);
        return;
    }
    const auto& n = hw_specs_.npu;
    renderer_.draw_text(L"NPU 0", make_rect(pane.left, pane.top, pane.left + 84.0f, pane.top + 26.0f),
                        t.text_primary, compact_graph_only ? FontStyle::Heading : FontStyle::Title);
    renderer_.draw_text_utf8(n.name, make_rect(pane.left + 86.0f, pane.top + 2.0f, pane.right, pane.top + 26.0f),
                             compact_graph_only ? t.npu_color : t.text_secondary, FontStyle::Heading, TextAlign::Right);

    const float bot_y = compact_graph_only ? pane.bottom : std::max(pane.top + 220.0f, pane.bottom - 114.0f);
    const float charts_top = pane.top + 30.0f;
    const float charts_h = std::max(120.0f, (compact_graph_only ? pane.bottom : (bot_y - 10.0f)) - charts_top);
    const float u_h = compact_graph_only ? charts_h : (charts_h * 0.56f);

    const float n_tick_sec = std::max(0.25f, static_cast<float>(refresh_ms_.load(std::memory_order_relaxed)) / 1000.0f);
    Renderer::ChartHoverSpec nu_hv{hover_x_, hover_y_, n_tick_sec, Renderer::ChartValueUnit::Percent, 1.0f, L"NPU", nullptr};
    renderer_.draw_text(L(i18n::S::PerfNpuUtilChart), make_rect(pane.left, charts_top, pane.left + 260.0f, charts_top + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_area_chart(make_rect(pane.left, charts_top, pane.right, charts_top + u_h),
                              n.util_history, nullptr, 100.0f, t.npu_color, t.npu_color, t, true, L"100%", true, &nu_hv);

    if (compact_graph_only) return;

    const float mem_top = charts_top + u_h + 10.0f;
    char mem_ceil_utf8[32];
    core::ProcessModel::format_bytes(n.shared_total_bytes, mem_ceil_utf8, sizeof(mem_ceil_utf8));
    wchar_t mem_ceil_w[32];
    MultiByteToWideChar(CP_UTF8, 0, mem_ceil_utf8, -1, mem_ceil_w, 32);

    const float nmem_gb = static_cast<float>(static_cast<double>(n.shared_total_bytes) / (1024.0 * 1024.0 * 1024.0));
    Renderer::ChartHoverSpec nm_hv{hover_x_, hover_y_, n_tick_sec, Renderer::ChartValueUnit::MemoryGb, nmem_gb, L(i18n::S::NpuShared), nullptr};
    renderer_.draw_text(L(i18n::S::PerfNpuMemChart), make_rect(pane.left, mem_top, pane.left + 260.0f, mem_top + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_area_chart(make_rect(pane.left, mem_top, pane.right, bot_y - 10.0f),
                              n.mem_history, nullptr, 100.0f, t.npu_color, t.npu_color, t, true, mem_ceil_w, true, &nm_hv);

    const float split_x = pane.left + pane.width() * 0.48f;
    char b1[32], b2[32], line[64];
    ht::win::fmt_a(b1, sizeof(b1), "%.0f%%", n.util_percent);
    renderer_.draw_text(L(i18n::S::PerfUtilization), make_rect(pane.left, bot_y, split_x, bot_y + 16.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(b1, make_rect(pane.left, bot_y + 16.0f, split_x, bot_y + 43.0f), t.npu_color, FontStyle::HeroMetric);

    core::ProcessModel::format_bytes(n.shared_used_bytes, b1, sizeof(b1));
    core::ProcessModel::format_bytes(n.shared_total_bytes, b2, sizeof(b2));
    ht::win::fmt_a(line, sizeof(line), "%s / %s", b1, b2);
    renderer_.draw_text(L(i18n::S::NpuShared), make_rect(pane.left, bot_y + 56.0f, split_x, bot_y + 72.0f), t.text_muted, FontStyle::Small);
    renderer_.draw_text_utf8(line, make_rect(pane.left, bot_y + 72.0f, split_x, bot_y + 100.0f), t.accent, FontStyle::HeroMetric);

    renderer_.draw_line(split_x - 8.0f, bot_y, split_x - 8.0f, pane.bottom, t.border_subtle, 1.0f);
    const float spec_x = split_x + 4.0f;
    const float spec_w = std::max(100.0f, pane.right - spec_x);
    const float spec_step = std::clamp((pane.bottom - bot_y) / 4.0f, 19.0f, 24.0f);
    float sy = bot_y;
    auto spec = [&](const wchar_t* k, const char* v) {
        if (sy + 18.0f > pane.bottom + 2.0f) return;
        renderer_.draw_text(k, make_rect(spec_x, sy, spec_x + spec_w * 0.48f, sy + 18.0f), t.text_muted, FontStyle::Small);
        renderer_.draw_text_utf8(v, make_rect(spec_x + spec_w * 0.36f, sy, pane.right, sy + 18.0f), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        sy += spec_step;
    };
    spec(L"NPU:", n.name.c_str());
    spec(L(i18n::S::PerfGpuDriverVer), n.driver_version.empty() ? "—" : n.driver_version.c_str());
    spec(L(i18n::S::PerfGpuDriverDate), n.driver_date.empty() ? "—" : n.driver_date.c_str());
}

// =================================================================================================
// PAGE 3: APP HISTORY (With Scrollbar!)
// =================================================================================================
void AppWindow::draw_app_history_page(const theme::SemanticTheme& t, RectF area) {
    float y = area.top;
    const wchar_t* rst_lbl = L(i18n::S::BtnDeleteHistory);
    const float rst_w = measure_button_w(theme::lucide::IconId::Count, rst_lbl, 110.0f);
    renderer_.draw_text(L(i18n::S::NavAppHistory), make_rect(area.left, y, area.right - rst_w - 12.0f, y + 30.0f), t.text_primary, FontStyle::Title);

    const RectF rst = make_rect(area.right - rst_w, y + 1.0f, area.right, y + 30.0f);
    draw_action_button(t, rst, theme::lucide::IconId::Count, rst_lbl, t.accent, HitHistoryReset, true, 0, false);

    y += 36.0f;
    const RectF card = make_rect(area.left, y, area.right, area.bottom);
    renderer_.draw_card(card, t, 8.0f);

    const float tw = card.width() - kScrollbarThickness - 2.0f;
    const float cw[6] = {tw * 0.34f, tw * 0.14f, tw * 0.14f, tw * 0.14f, tw * 0.14f, tw * 0.10f};
    float cx[7]; cx[0] = card.left + 1.0f;
    for (int i = 0; i < 6; ++i) cx[i + 1] = cx[i] + cw[i];

    const RectF hdr = make_rect(card.left + 1, card.top + 1, card.right - 1, card.top + 32.0f);
    renderer_.fill_rect(hdr, t.surface_subtle);
    renderer_.draw_line(card.left, hdr.bottom, card.right, hdr.bottom, t.border_subtle, 1.0f);
    const wchar_t* lbls[6] = {L(i18n::S::ColAppName), L(i18n::S::ColCpuTime), L(i18n::S::ColDiskReadTotal),
                              L(i18n::S::ColDiskWriteTotal), L(i18n::S::ColPeakMem), L(i18n::S::ColInstances)};
    for (int c = 0; c < 6; ++c) {
        const RectF cr = make_rect(cx[c], hdr.top, cx[c + 1], hdr.bottom);
        if (c > 0) renderer_.draw_line(cx[c], hdr.top + 5.0f, cx[c], hdr.bottom - 5.0f, t.border_subtle, 1.0f);
        const bool sorted = (history_sort_col_ == c);
        std::wstring txt = lbls[c];
        if (sorted) txt += history_sort_desc_ ? L" \u25BC" : L" \u25B2";
        renderer_.draw_text(txt, make_rect(cx[c] + 10.0f, hdr.top, cx[c + 1] - 10.0f, hdr.bottom),
                            sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, c == 0 ? TextAlign::Left : TextAlign::Right);
        add_hit(cr, HitTabColHeader, c);
    }

    list_viewport_ = make_rect(card.left + 1, hdr.bottom + 1, card.right - kScrollbarThickness - 1, card.bottom - 2);
    const float vh = std::max(1.0f, list_viewport_.height());
    const auto& ents = app_history_.entries();
    const theme::Color zebra_bg = theme::blend_over(theme::with_alpha(t.surface_subtle, 0.30f), t.surface_card);
    renderer_.push_clip(list_viewport_);
    const size_t first = static_cast<size_t>(std::max(0.0f, scroll_offset_ / kRowHeight));
    const size_t end = std::min(filtered_history_idx_.size(), first + static_cast<size_t>(vh / kRowHeight) + 2);
    int probe_budget = 6;
    bool more_pending = false;
    for (size_t i = first; i < end; ++i) {
        const auto& e = ents[filtered_history_idx_[i]];
        const float ry = list_viewport_.top + static_cast<float>(i) * kRowHeight - scroll_offset_;
        const RectF rr = make_rect(list_viewport_.left, ry, list_viewport_.right, ry + kRowHeight);
        if (static_cast<int>(i) == hovered_row_) renderer_.fill_rect(rr, theme::blend_over(t.surface_hover, t.surface_card));
        else if (i % 2 == 1) renderer_.fill_rect(rr, zebra_bg);

        // Friendly name FIRST + real 16x16 app icon!
        const std::string key = to_lower_ascii(e.app_name);
        uint32_t sample_pid = 0;
        if (!id_cache_.find(key)) {
            for (const auto& sp : snapshot_.processes) {
                if (_stricmp(sp.name, e.app_name.c_str()) == 0) { sample_pid = sp.pid; break; }
            }
        }
        HICON ic = nullptr;
        std::string friendly;
        resolve_row_identity(key, sample_pid, e.app_name, {}, false, probe_budget, more_pending, ic, friendly);
        const float icy = ry + (kRowHeight - 16.0f) * 0.5f;
        if (ic) renderer_.draw_hicon(ic, make_rect(cx[0] + 10.0f, icy, cx[0] + 26.0f, icy + 16.0f));
        else renderer_.draw_icon(theme::lucide::IconId::Clock, make_rect(cx[0] + 11.0f, icy + 1.0f, cx[0] + 25.0f, icy + 15.0f), t.text_muted, 1.55f);

        renderer_.draw_text_utf8(friendly, make_rect(cx[0] + 32.0f, ry, cx[1] - 6.0f, ry + kRowHeight), t.text_primary, FontStyle::BodyMedium);
        char b[32];
        core::format_cpu_time_100ns(e.cpu_time_100ns, b, sizeof(b));
        renderer_.draw_text_utf8(b, make_rect(cx[1] + 4.0f, ry, cx[2] - 10.0f, ry + kRowHeight), t.cpu_color, FontStyle::Mono, TextAlign::Right);
        core::ProcessModel::format_bytes(e.disk_read_bytes, b, sizeof(b));
        renderer_.draw_text_utf8(b, make_rect(cx[2] + 4.0f, ry, cx[3] - 10.0f, ry + kRowHeight), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        core::ProcessModel::format_bytes(e.disk_write_bytes, b, sizeof(b));
        renderer_.draw_text_utf8(b, make_rect(cx[3] + 4.0f, ry, cx[4] - 10.0f, ry + kRowHeight), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        core::ProcessModel::format_bytes(e.peak_mem_bytes, b, sizeof(b));
        renderer_.draw_text_utf8(b, make_rect(cx[4] + 4.0f, ry, cx[5] - 10.0f, ry + kRowHeight), t.mem_color, FontStyle::MonoSmall, TextAlign::Right);
        ht::win::fmt_a(b, sizeof(b), "%u", e.instances);
        renderer_.draw_text_utf8(b, make_rect(cx[5] + 4.0f, ry, cx[6] - 10.0f, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
    }
    renderer_.pop_clip();
    if (more_pending) schedule_icon_probe_followup();

    draw_vertical_scrollbar(t, make_rect(card.right - kScrollbarThickness, list_viewport_.top, card.right - 1.0f, list_viewport_.bottom),
                            static_cast<float>(filtered_history_idx_.size()) * kRowHeight, vh);
}

// =================================================================================================
// PAGE 4: STARTUP APPS (Native 16x16 App Icons + Friendly Names + Scrollbar!)
// =================================================================================================
void AppWindow::draw_startup_page(const theme::SemanticTheme& t, RectF area) {
    float y = area.top;
    const bool has_sel = (selected_startup_idx_ >= 0 && static_cast<size_t>(selected_startup_idx_) < startup_apps_.size());
    const wchar_t* tlbl = L(i18n::S::BtnEnableDisable);
    if (has_sel) tlbl = startup_apps_[static_cast<size_t>(selected_startup_idx_)].enabled ? L(i18n::S::BtnDisableSel) : L(i18n::S::BtnEnableSel);
    const wchar_t* rlbl = L(i18n::S::BtnRescan);
    const float rw_btn = measure_button_w(theme::lucide::IconId::Count, rlbl, 68.0f);
    const float tw_btn = measure_button_w(theme::lucide::IconId::Count, tlbl, 88.0f);

    renderer_.draw_text(L(i18n::S::NavStartup), make_rect(area.left, y, area.right - rw_btn - tw_btn - 18.0f, y + 30.0f), t.text_primary, FontStyle::Title);
    const RectF ref = make_rect(area.right - rw_btn, y + 1.0f, area.right, y + 30.0f);
    draw_action_button(t, ref, theme::lucide::IconId::Count, rlbl, t.text_primary, HitRefreshTab, true, 0, false);
    const RectF tog = make_rect(ref.left - 8.0f - tw_btn, y + 1.0f, ref.left - 8.0f, y + 30.0f);
    draw_action_button(t, tog, theme::lucide::IconId::Count, tlbl, t.accent, HitStartupToggle, has_sel, 0, has_sel);

    y += 36.0f;
    const RectF card = make_rect(area.left, y, area.right, area.bottom);
    renderer_.draw_card(card, t, 8.0f);

    const float tw = card.width() - kScrollbarThickness - 2.0f;
    const float cw[5] = {tw * 0.25f, tw * 0.16f, tw * 0.11f, tw * 0.10f, tw * 0.38f};
    float cx[6]; cx[0] = card.left + 1.0f;
    for (int i = 0; i < 5; ++i) cx[i + 1] = cx[i] + cw[i];

    const RectF hdr = make_rect(card.left + 1, card.top + 1, card.right - 1, card.top + 32.0f);
    renderer_.fill_rect(hdr, t.surface_subtle);
    renderer_.draw_line(card.left, hdr.bottom, card.right, hdr.bottom, t.border_subtle, 1.0f);
    const wchar_t* lbls[5] = {L(i18n::S::ColName), L(i18n::S::ColExecutable), L(i18n::S::ColScope), L(i18n::S::ColStatus), L(i18n::S::ColCommandLine)};
    for (int c = 0; c < 5; ++c) {
        const RectF cr = make_rect(cx[c], hdr.top, cx[c + 1], hdr.bottom);
        if (c > 0) renderer_.draw_line(cx[c], hdr.top + 5.0f, cx[c], hdr.bottom - 5.0f, t.border_subtle, 1.0f);
        const bool sorted = (startup_sort_col_ == c);
        std::wstring txt = lbls[c];
        if (sorted) txt += startup_sort_desc_ ? L" \u25BC" : L" \u25B2";
        renderer_.draw_text(txt, make_rect(cx[c] + 10.0f, hdr.top, cx[c + 1] - 8.0f, hdr.bottom),
                            sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, c == 3 ? TextAlign::Center : TextAlign::Left);
        add_hit(cr, HitTabColHeader, c);
    }

    list_viewport_ = make_rect(card.left + 1, hdr.bottom + 1, card.right - kScrollbarThickness - 1, card.bottom - 2);
    const float vh = std::max(1.0f, list_viewport_.height());
    const theme::Color zebra_bg = theme::blend_over(theme::with_alpha(t.surface_subtle, 0.30f), t.surface_card);
    renderer_.push_clip(list_viewport_);
    const size_t first = static_cast<size_t>(std::max(0.0f, scroll_offset_ / kRowHeight));
    const size_t end = std::min(filtered_startup_idx_.size(), first + static_cast<size_t>(vh / kRowHeight) + 2);
    int probe_budget = 6;
    bool more_pending = false;
    const int icon_px = std::max(16, static_cast<int>(std::lround(16.0f * renderer_.dpi_scale())));
    for (size_t i = first; i < end; ++i) {
        const size_t real_idx = filtered_startup_idx_[i];
        const auto& e = startup_apps_[real_idx];
        const float ry = list_viewport_.top + static_cast<float>(i) * kRowHeight - scroll_offset_;
        const RectF rr = make_rect(list_viewport_.left, ry, list_viewport_.right, ry + kRowHeight);
        if (static_cast<int>(real_idx) == selected_startup_idx_) renderer_.fill_rect(rr, theme::blend_over(t.surface_selected, t.surface_card));
        else if (static_cast<int>(i) == hovered_row_) renderer_.fill_rect(rr, theme::blend_over(t.surface_hover, t.surface_card));
        else if (i % 2 == 1) renderer_.fill_rect(rr, zebra_bg);
        add_hit(rr, HitStartupRow, static_cast<int>(real_idx));

        // Lazy native 16x16 icon + FileDescription friendly name FIRST!
        const std::string skey = "startup:" + to_lower_ascii(e.name);
        const core::AppIdentity* sid = id_cache_.find(skey);
        if (!sid) {
            if (probe_budget > 0) {
                --probe_budget;
                sid = &id_cache_.probe_command(skey, e.command, icon_px);
            } else {
                more_pending = true;
            }
        }
        const float icy = ry + (kRowHeight - 16.0f) * 0.5f;
        if (sid && sid->icon) {
            renderer_.draw_hicon(sid->icon, make_rect(cx[0] + 10.0f, icy, cx[0] + 26.0f, icy + 16.0f));
        } else {
            renderer_.draw_icon(theme::lucide::IconId::Rocket, make_rect(cx[0] + 11.0f, icy + 1.0f, cx[0] + 25.0f, icy + 15.0f), t.text_muted, 1.55f);
        }
        const std::string& disp_name = (sid && !sid->friendly_name.empty()) ? sid->friendly_name : e.name;

        renderer_.draw_text_utf8(disp_name, make_rect(cx[0] + 32.0f, ry, cx[1] - 6.0f, ry + kRowHeight), t.text_primary, FontStyle::BodyMedium);
        renderer_.draw_text_utf8(e.publisher_or_dir, make_rect(cx[1] + 10.0f, ry, cx[2] - 6.0f, ry + kRowHeight), t.text_secondary, FontStyle::MonoSmall);
        renderer_.draw_text(L(e.is_hkcu ? i18n::S::ScopeCurrentUser : i18n::S::ScopeAllUsers), make_rect(cx[2] + 10.0f, ry, cx[3] - 6.0f, ry + kRowHeight), t.text_muted, FontStyle::Small);
        renderer_.draw_pill(make_rect(cx[3] + 10.0f, ry + 6.0f, cx[4] - 10.0f, ry + kRowHeight - 6.0f),
                            e.enabled ? L(i18n::S::StateEnabled) : L(i18n::S::StateDisabled),
                            theme::with_alpha(e.enabled ? t.ok : t.text_muted, 0.18f),
                            e.enabled ? t.ok : t.text_muted, FontStyle::SmallBold);
        renderer_.draw_text_utf8(e.command, make_rect(cx[4] + 10.0f, ry, cx[5] - 10.0f, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall);
    }
    renderer_.pop_clip();
    if (more_pending) schedule_icon_probe_followup();

    draw_vertical_scrollbar(t, make_rect(card.right - kScrollbarThickness, list_viewport_.top, card.right - 1.0f, list_viewport_.bottom),
                            static_cast<float>(filtered_startup_idx_.size()) * kRowHeight, vh);
}

// =================================================================================================
// PAGE 5: USERS (Win11 Processes-Style Expandable User Tree with Sortable Columns & Heat Cells!)
// =================================================================================================
void AppWindow::draw_users_page(const theme::SemanticTheme& t, RectF area) {
    float y = area.top;
    const bool has_sel = (selected_pid_ > 0);
    const bool sel_explorer = is_selected_explorer();
    const wchar_t* act_lbl = sel_explorer ? L(i18n::S::BtnRestart) : L(i18n::S::BtnEndTask);
    const float act_w = measure_button_w(sel_explorer ? theme::lucide::IconId::RefreshCw : theme::lucide::IconId::CircleX, act_lbl, 82.0f);

    renderer_.draw_text(L(i18n::S::NavUsers), make_rect(area.left, y, area.right - act_w - 14.0f, y + 30.0f), t.text_primary, FontStyle::Title);
    draw_action_button(t, make_rect(area.right - act_w, y + 1.0f, area.right, y + 30.0f),
                       sel_explorer ? theme::lucide::IconId::RefreshCw : theme::lucide::IconId::CircleX,
                       act_lbl, sel_explorer ? t.warn : t.danger,
                       sel_explorer ? HitActionRestartExplorer : HitActionEndTask, has_sel, 0, false);
    y += 36.0f;

    const RectF card = make_rect(area.left, y, area.right, area.bottom);
    renderer_.draw_card(card, t, 8.0f);

    // Exact Processes-style 7-column table: User/Process | Status | CPU | Memory | Disk | Network | GPU
    const float tw = card.width() - kScrollbarThickness - 2.0f;
    const float cw[7] = {tw * 0.34f, tw * 0.11f, tw * 0.11f, tw * 0.12f, tw * 0.11f, tw * 0.11f, tw * 0.10f};
    float cx[8]; cx[0] = card.left + 1.0f;
    for (int i = 0; i < 7; ++i) cx[i + 1] = cx[i] + cw[i];

    const float hdr_h = 46.0f;
    const RectF hdr = make_rect(card.left + 1, card.top + 1, card.right - 1, card.top + hdr_h);
    renderer_.fill_rect(hdr, t.surface_subtle);
    renderer_.draw_line(card.left, hdr.bottom, card.right, hdr.bottom, t.border_subtle, 1.0f);

    char tot_cpu[24], tot_mem[24], tot_disk[24], tot_net[24], tot_gpu[24];
    ht::win::fmt_a(tot_cpu, sizeof(tot_cpu), "%.1f%%", snapshot_.sys.total_cpu_percent);
    ht::win::fmt_a(tot_mem, sizeof(tot_mem), "%.0f%%", snapshot_.sys.mem_load_percent);
    core::ProcessModel::format_rate(snapshot_.sys.disk_read_bps + snapshot_.sys.disk_write_bps, tot_disk, sizeof(tot_disk));
    format_mbps(snapshot_.sys.net_recv_bps + snapshot_.sys.net_send_bps, tot_net, sizeof(tot_net));
    ht::win::fmt_a(tot_gpu, sizeof(tot_gpu), "%.0f%%", hw_specs_.gpu.util_overall);

    struct UCol { const wchar_t* lbl; const char* top; TextAlign al; theme::Color col; };
    const UCol ucols[7] = {
        {L(i18n::S::ColUser), nullptr, TextAlign::Left, t.text_primary},
        {L(i18n::S::ColStatus), nullptr, TextAlign::Center, t.text_secondary},
        {L(i18n::S::ColCpu), tot_cpu, TextAlign::Right, t.cpu_color},
        {L(i18n::S::ColMemory), tot_mem, TextAlign::Right, t.mem_color},
        {L(i18n::S::ColDisk), tot_disk, TextAlign::Right, t.disk_color},
        {L(i18n::S::ColNetwork), tot_net, TextAlign::Right, t.net_color},
        {L(i18n::S::ColGpu), tot_gpu, TextAlign::Right, t.gpu_color},
    };
    for (int c = 0; c < 7; ++c) {
        const RectF cr = make_rect(cx[c], hdr.top, cx[c + 1], hdr.bottom);
        if (c > 0) renderer_.draw_line(cx[c], hdr.top + 6.0f, cx[c], hdr.bottom - 6.0f, t.border_subtle, 1.0f);
        const bool sorted = (users_sort_col_ == c);
        std::wstring txt = ucols[c].lbl;
        if (sorted) txt += users_sort_desc_ ? L" \u25BC" : L" \u25B2";
        if (ucols[c].top) {
            renderer_.draw_text_utf8(ucols[c].top, make_rect(cr.left + 4.0f, cr.top + 3.0f, cr.right - 8.0f, cr.top + 24.0f),
                                     ucols[c].col, FontStyle::Heading, ucols[c].al);
            renderer_.draw_text(txt, make_rect(cr.left + 4.0f, cr.top + 24.0f, cr.right - 8.0f, cr.bottom - 3.0f),
                                sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, ucols[c].al);
        } else {
            renderer_.draw_text(txt, make_rect(cr.left + 10.0f, cr.top + 10.0f, cr.right - 8.0f, cr.bottom - 4.0f),
                                sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, ucols[c].al);
        }
        add_hit(cr, HitTabColHeader, c);
    }

    list_viewport_ = make_rect(card.left + 1, hdr.bottom + 1, card.right - kScrollbarThickness - 1, card.bottom - 2);
    const float vh = std::max(1.0f, list_viewport_.height());
    const uint64_t total_ram = std::max<uint64_t>(1, snapshot_.sys.mem_total_bytes);
    const theme::Color zebra_bg = theme::blend_over(theme::with_alpha(t.surface_subtle, 0.30f), t.surface_card);

    float content_y = 0.0f;
    int probe_budget = 6;
    bool more_pending = false;
    renderer_.push_clip(list_viewport_);

    for (const auto& u : user_sessions_) {
        // Compute live user-level Net & GPU sums and gather all processes belonging to this user's session
        uint64_t u_net = 0;
        float u_gpu = 0.0f;
        std::vector<const core::ProcessRecord*> owned;
        owned.reserve(u.process_count + 8);
        for (const auto& p : snapshot_.processes) {
            if (p.session_id == u.session_id) {
                u_net += p.net_bps;
                u_gpu += p.gpu_percent;
                if (query_.search_text.empty() || icontains(std::string(p.name, p.name_len), query_.search_text)) {
                    owned.push_back(&p);
                }
            }
        }
        u_gpu = std::min(100.0f, u_gpu);

        const bool expanded = (expanded_user_sids_.find(u.session_id) != expanded_user_sids_.end());
        const bool user_anim = (list_expand_.active && list_expand_.kind == 2 && list_expand_.id == u.session_id);
        const float user_p = user_anim ? list_expand_.p : (expanded ? 1.0f : 0.0f);
        const float ry = list_viewport_.top + content_y - scroll_offset_;
        if (ry + 34.0f >= list_viewport_.top && ry <= list_viewport_.bottom) {
            const RectF rr = make_rect(list_viewport_.left, ry, list_viewport_.right, ry + 34.0f);
            const theme::Color row_bg = theme::blend_over(theme::with_alpha(t.surface_elevated, 0.82f), t.surface_card);
            renderer_.fill_rect(rr, row_bg);
            renderer_.draw_line(rr.left, rr.bottom, rr.right, rr.bottom, t.border_subtle, 1.0f);

            const RectF chev = make_rect(cx[0] + 6.0f, ry + 5.0f, cx[0] + 28.0f, ry + 29.0f);
            const bool chev_hov = point_in_rect(hover_x_, hover_y_, chev);
            if (chev_hov) renderer_.fill_rounded_rect(chev, 5.0f, theme::blend_over(t.surface_hover, row_bg));
            renderer_.draw_chevron_p(chev, user_p, chev_hov ? t.accent : t.text_primary, 2.0f);
            add_hit(rr, HitUserRow, static_cast<int>(u.session_id));
            add_hit(chev, HitUserChevron, static_cast<int>(u.session_id));

            renderer_.draw_icon(theme::lucide::IconId::Users, make_rect(cx[0] + 30.0f, ry + 9.0f, cx[0] + 46.0f, ry + 25.0f), t.accent, 1.65f);
            char uname_buf[128];
            ht::win::fmt_a(uname_buf, sizeof(uname_buf), "%s (%u)", u.user_name.c_str(), u.process_count);
            renderer_.draw_text_utf8(uname_buf, make_rect(cx[0] + 52.0f, ry, cx[1] - 6.0f, ry + 34.0f), t.text_primary, FontStyle::BodyMedium);

            renderer_.draw_pill(make_rect(cx[1] + 6.0f, ry + 7.0f, cx[2] - 6.0f, ry + 27.0f),
                                L(u.status == "Active" ? i18n::S::StateActive : u.status == "Connected" ? i18n::S::StateConnected :
                                  u.status == "Disconnected" ? i18n::S::StateDisconnected : i18n::S::StateUnknown),
                                theme::with_alpha(t.ok, 0.18f), t.ok, FontStyle::SmallBold);

            char b[32];
            ht::win::fmt_a(b, sizeof(b), "%.1f%%", u.cpu_percent);
            renderer_.draw_text_utf8(b, make_rect(cx[2] + 4.0f, ry, cx[3] - 8.0f, ry + 34.0f), t.cpu_color, FontStyle::Mono, TextAlign::Right);
            core::ProcessModel::format_bytes(u.memory_bytes, b, sizeof(b));
            renderer_.draw_text_utf8(b, make_rect(cx[3] + 4.0f, ry, cx[4] - 8.0f, ry + 34.0f), t.mem_color, FontStyle::Mono, TextAlign::Right);
            core::ProcessModel::format_rate(u.disk_bps, b, sizeof(b));
            renderer_.draw_text_utf8(b, make_rect(cx[4] + 4.0f, ry, cx[5] - 8.0f, ry + 34.0f), t.disk_color, FontStyle::MonoSmall, TextAlign::Right);
            format_mbps(u_net, b, sizeof(b));
            renderer_.draw_text_utf8(b, make_rect(cx[5] + 4.0f, ry, cx[6] - 8.0f, ry + 34.0f), u_net > 0 ? t.net_color : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
            ht::win::fmt_a(b, sizeof(b), "%.1f%%", u_gpu);
            renderer_.draw_text_utf8(b, make_rect(cx[6] + 4.0f, ry, cx[7] - 8.0f, ry + 34.0f), u_gpu >= 0.1f ? t.gpu_color : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        }
        content_y += 34.0f;

        if (expanded && user_p > 0.004f) {
            const float u_full_h = static_cast<float>(owned.size()) * kRowHeight;
            const float u_vis_h = u_full_h * user_p;
            const float u_clip_top = list_viewport_.top + content_y - scroll_offset_;
            const float u_clip_bot = u_clip_top + u_vis_h;
            if (user_anim) {
                renderer_.push_clip(make_rect(list_viewport_.left, std::max(list_viewport_.top, u_clip_top),
                                              list_viewport_.right, std::min(list_viewport_.bottom, u_clip_bot)));
            }
            // Sort user's owned processes by the active Users table sort column!
            const int ucol = users_sort_col_;
            const bool udesc = users_sort_desc_;
            std::sort(owned.begin(), owned.end(), [&](const core::ProcessRecord* a, const core::ProcessRecord* b) {
                int c = 0;
                switch (ucol) {
                    case 0: c = _stricmp(a->name, b->name); break;
                    case 1: c = static_cast<int>(a->status) - static_cast<int>(b->status); break;
                    case 2: c = (a->cpu_percent > b->cpu_percent) - (a->cpu_percent < b->cpu_percent); break;
                    case 3: c = (a->private_bytes > b->private_bytes) - (a->private_bytes < b->private_bytes); break;
                    case 4: {
                        const uint64_t da = a->io_read_bps + a->io_write_bps;
                        const uint64_t db = b->io_read_bps + b->io_write_bps;
                        c = (da > db) - (da < db);
                        break;
                    }
                    case 5: c = (a->net_bps > b->net_bps) - (a->net_bps < b->net_bps); break;
                    case 6: c = (a->gpu_percent > b->gpu_percent) - (a->gpu_percent < b->gpu_percent); break;
                    default: break;
                }
                if (c != 0) return udesc ? (c > 0) : (c < 0);
                return a->private_bytes > b->private_bytes;
            });

            char b[32];
            const float start_cy = content_y;
            for (size_t k = 0; k < owned.size(); ++k) {
                const float py = list_viewport_.top + content_y - scroll_offset_;
                if (user_anim && py >= u_clip_bot) { content_y += kRowHeight; continue; }
                if (py + kRowHeight >= list_viewport_.top && py <= list_viewport_.bottom) {
                    const auto* p = owned[k];
                    const RectF pr = make_rect(list_viewport_.left, py, list_viewport_.right, py + kRowHeight);
                    const bool is_sel = (p->pid == selected_pid_);
                    theme::Color row_bg = (k % 2 == 1) ? zebra_bg : t.surface_card;
                    if (is_sel) {
                        row_bg = theme::blend_over(t.surface_selected, t.surface_card);
                        renderer_.fill_rect(pr, row_bg);
                        renderer_.fill_rect(make_rect(pr.left, pr.top + 3.0f, pr.left + 3.0f, pr.bottom - 3.0f), t.accent);
                    } else if (k % 2 == 1) {
                        renderer_.fill_rect(pr, row_bg);
                    }

                    if (!is_sel) {
                        const theme::Color hc = win11_cell_heat(p->cpu_percent / 25.0f, t);
                        if (hc.a > 0.01f) renderer_.fill_rect(make_rect(cx[2] + 1, py + 1, cx[3] - 1, py + kRowHeight - 1), theme::blend_over(hc, row_bg));
                        const theme::Color hm = win11_cell_heat(static_cast<float>(p->private_bytes) / static_cast<float>(total_ram) * 6.0f, t);
                        if (hm.a > 0.01f) renderer_.fill_rect(make_rect(cx[3] + 1, py + 1, cx[4] - 1, py + kRowHeight - 1), theme::blend_over(hm, row_bg));
                    }
                    add_hit(pr, HitProcessRow, static_cast<int>(k), p->pid);

                    std::string raw(p->name, p->name_len);
                    HICON ic = nullptr;
                    std::string friendly;
                    resolve_row_identity(to_lower_ascii(raw), p->pid, raw, {}, false, probe_budget, more_pending, ic, friendly);
                    const float icy = py + (kRowHeight - 16.0f) * 0.5f;
                    if (ic) renderer_.draw_hicon(ic, make_rect(cx[0] + 30.0f, icy, cx[0] + 46.0f, icy + 16.0f));
                    else renderer_.draw_icon(theme::lucide::IconId::Layers, make_rect(cx[0] + 31.0f, icy + 1.0f, cx[0] + 45.0f, icy + 15.0f), t.text_muted, 1.45f);
                    renderer_.draw_text_utf8(friendly, make_rect(cx[0] + 52.0f, py, cx[1] - 6.0f, py + kRowHeight),
                                             t.text_primary, is_sel ? FontStyle::BodyMedium : FontStyle::Body);

                    if (p->status == core::ProcessStatus::Efficiency) {
                        renderer_.draw_pill(make_rect(cx[1] + 6.0f, py + 5.0f, cx[2] - 6.0f, py + kRowHeight - 5.0f),
                                            L(i18n::S::StatusEfficiency), theme::with_alpha(t.ok, 0.16f), t.ok, FontStyle::SmallBold);
                    } else if (p->status == core::ProcessStatus::Suspended) {
                        renderer_.draw_pill(make_rect(cx[1] + 6.0f, py + 5.0f, cx[2] - 6.0f, py + kRowHeight - 5.0f),
                                            L(i18n::S::StatusSuspended), theme::with_alpha(t.suspended, 0.18f), t.suspended, FontStyle::SmallBold);
                    }

                    ht::win::fmt_a(b, sizeof(b), "%.1f%%", p->cpu_percent);
                    renderer_.draw_text_utf8(b, make_rect(cx[2] + 4.0f, py, cx[3] - 8.0f, py + kRowHeight),
                                             p->cpu_percent >= 0.1f ? t.text_primary : t.text_muted, FontStyle::Mono, TextAlign::Right);
                    core::ProcessModel::format_bytes(p->private_bytes, b, sizeof(b));
                    renderer_.draw_text_utf8(b, make_rect(cx[3] + 4.0f, py, cx[4] - 8.0f, py + kRowHeight), t.text_primary, FontStyle::Mono, TextAlign::Right);
                    const uint64_t dio = p->io_read_bps + p->io_write_bps;
                    if (dio > 0) core::ProcessModel::format_rate(dio, b, sizeof(b));
                    else ht::win::fmt_a(b, sizeof(b), "0 MB/s");
                    renderer_.draw_text_utf8(b, make_rect(cx[4] + 4.0f, py, cx[5] - 8.0f, py + kRowHeight),
                                             dio > 0 ? t.text_primary : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
                    if (hw_specs_.pid_net_requires_admin && p->net_bps == 0 &&
                        (snapshot_.sys.net_recv_bps + snapshot_.sys.net_send_bps) >= 1024ULL) {
                        renderer_.draw_text(L"—", make_rect(cx[5] + 4.0f, py, cx[6] - 8.0f, py + kRowHeight),
                                            t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
                    } else {
                        format_mbps(p->net_bps, b, sizeof(b));
                        renderer_.draw_text_utf8(b, make_rect(cx[5] + 4.0f, py, cx[6] - 8.0f, py + kRowHeight),
                                                 p->net_bps > 0 ? t.net_color : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
                    }
                    ht::win::fmt_a(b, sizeof(b), "%.1f%%", p->gpu_percent);
                    renderer_.draw_text_utf8(b, make_rect(cx[6] + 4.0f, py, cx[7] - 8.0f, py + kRowHeight),
                                             p->gpu_percent >= 0.1f ? t.gpu_color : t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
                }
                content_y += kRowHeight;
            }
            if (user_anim) {
                renderer_.pop_clip();
                content_y = start_cy + u_vis_h;
            }
        }
    }
    renderer_.pop_clip();
    if (more_pending) schedule_icon_probe_followup();

    draw_vertical_scrollbar(t, make_rect(card.right - kScrollbarThickness, list_viewport_.top, card.right - 1.0f, list_viewport_.bottom),
                            content_y, vh);
}

// =================================================================================================
// PAGE 6: DETAILS (All 10 Columns Sortable + Independent Resize + Reorder + V & H Scrollbars!)
// =================================================================================================
void AppWindow::draw_details_page(const theme::SemanticTheme& t, RectF area) {
    float y = area.top;
    const wchar_t* d_title = L(i18n::S::NavDetails);
    const float dt_w = std::ceil(renderer_.measure_text_width(d_title, FontStyle::Title));
    renderer_.draw_text(d_title, make_rect(area.left, y, area.left + dt_w + 8.0f, y + 30.0f), t.text_primary, FontStyle::Title);

    const bool has_sel = (selected_pid_ > 0);
    const bool sel_explorer = is_selected_explorer();
    float rx_cur = area.right;
    auto push_btn = [&](const wchar_t* lbl, theme::Color col, int kind, bool en) {
        const float bw = measure_button_w(theme::lucide::IconId::Count, lbl, 64.0f);
        if (rx_cur - bw < area.left + dt_w + 12.0f) return;
        draw_action_button(t, make_rect(rx_cur - bw, y + 1.0f, rx_cur, y + 30.0f), theme::lucide::IconId::Count, lbl, col, kind, en, 0, false);
        rx_cur -= bw + 6.0f;
    };
    if (sel_explorer) {
        push_btn(L(i18n::S::BtnRestart), t.warn, HitActionRestartExplorer, true);
    } else {
        push_btn(L(i18n::S::BtnEndTask), t.danger, HitActionEndTask, has_sel);
    }
    push_btn(L(i18n::S::BtnEndTree), t.warn, HitActionEndTree, has_sel && !sel_explorer);
    push_btn(L(i18n::S::BtnAffinity), t.accent, HitActionAffinity, has_sel);
    push_btn(L(i18n::S::BtnEcoMode), t.ok, HitActionEcoMode, has_sel);
    push_btn(L(i18n::S::BtnOpenPath), t.text_secondary, HitActionOpenFolder, has_sel);

    y += 36.0f;
    const RectF card = make_rect(area.left, y, area.right, area.bottom);
    renderer_.draw_card(card, t, 8.0f);

    float total_cols_w = 0.0f;
    for (int s = 0; s < kDetColCount; ++s) {
        const int cid = det_col_order_[s];
        if (det_col_vis_[cid]) total_cols_w += det_col_px_[cid];
    }
    const float view_w = std::max(100.0f, card.width() - kScrollbarThickness - 2.0f);
    const bool need_hscroll = (total_cols_w > view_w + 1.0f);
    const float hscroll_h = need_hscroll ? kScrollbarThickness : 0.0f;
    horiz_scroll_ = std::clamp(horiz_scroll_, 0.0f, std::max(0.0f, total_cols_w - view_w));

    const RectF hdr_clip = make_rect(card.left + 1, card.top + 1, card.right - kScrollbarThickness - 1, card.top + 32.0f);
    renderer_.fill_rect(make_rect(card.left + 1, card.top + 1, card.right - 1, card.top + 32.0f), t.surface_subtle);
    renderer_.draw_line(card.left, hdr_clip.bottom, card.right, hdr_clip.bottom, t.border_subtle, 1.0f);

    const wchar_t* lbls[kDetColCount] = {L(i18n::S::ColImageName), L(i18n::S::ColPid), L(i18n::S::ColStatus),
                                         L(i18n::S::ColUserName), L(i18n::S::ColCpu), L(i18n::S::ColPrivateWs),
                                         L(i18n::S::ColCommitSize), L"GDI/USER", L(i18n::S::ColPriority), L(i18n::S::ColDescription)};
    float col_left[kDetColCount]{}, col_right[kDetColCount]{};
    float cx = card.left + 1.0f - horiz_scroll_;
    renderer_.push_clip(hdr_clip);
    for (int s = 0; s < kDetColCount; ++s) {
        const int cid = det_col_order_[s];
        if (!det_col_vis_[cid]) continue;
        const float cw = det_col_px_[cid];
        col_left[cid] = cx;
        col_right[cid] = cx + cw;
        const RectF cr = make_rect(cx, hdr_clip.top, cx + cw, hdr_clip.bottom);
        if (drag_kind_ == DragKind::DetColReorder && drag_moved_ && drag_order_slot_ == s) {
            renderer_.fill_rect(cr, theme::blend_over(theme::with_alpha(t.accent, 0.22f), t.surface_subtle));
        }
        if (s > 0) renderer_.draw_line(cx, hdr_clip.top + 5.0f, cx, hdr_clip.bottom - 5.0f, t.border_subtle, 1.0f);
        const TextAlign al = (cid == 1 || cid == 4 || cid == 5 || cid == 6 || cid == 7) ? TextAlign::Right : TextAlign::Left;
        const bool sorted = (details_sort_col_ == cid);
        std::wstring htxt = lbls[cid];
        if (sorted) htxt += details_sort_desc_ ? L" \u25BC" : L" \u25B2";
        renderer_.draw_text(htxt, make_rect(cr.left + 6.0f, cr.top, cr.right - 6.0f, cr.bottom),
                            sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, al);
        const RectF vis_cr = make_rect(std::max(cr.left, hdr_clip.left), cr.top, std::min(cr.right, hdr_clip.right), cr.bottom);
        if (vis_cr.width() > 6.0f) add_hit(vis_cr, HitColumnHeader, cid, static_cast<uint32_t>(s));
        if (cr.right >= hdr_clip.left && cr.right <= hdr_clip.right + 4.0f) {
            add_hit(make_rect(cr.right - 4.0f, hdr_clip.top, cr.right + 4.0f, hdr_clip.bottom), HitColDivider, cid, 1);
        }
        if (drag_kind_ == DragKind::DetColReorder && drag_moved_ && drag_drop_slot_ == s) {
            renderer_.fill_rect(make_rect(cx - 1.5f, hdr_clip.top + 2.0f, cx + 1.5f, hdr_clip.bottom - 2.0f), t.accent);
        }
        cx += cw;
    }
    renderer_.pop_clip();

    list_viewport_ = make_rect(card.left + 1, hdr_clip.bottom + 1, card.right - kScrollbarThickness - 1, card.bottom - hscroll_h - 1);
    const float vh = std::max(1.0f, list_viewport_.height());
    const theme::Color zebra_bg = theme::blend_over(theme::with_alpha(t.surface_subtle, 0.30f), t.surface_card);
    renderer_.push_clip(list_viewport_);
    const size_t total_det = details_sorted_rec_idx_.size();
    const size_t first = static_cast<size_t>(std::max(0.0f, scroll_offset_ / kRowHeight));
    const size_t end = std::min(total_det, first + static_cast<size_t>(vh / kRowHeight) + 2);

    int probes_budget = 28;
    int icon_budget = 6;
    bool icon_more = false;
    for (size_t i = first; i < end; ++i) {
        const uint32_t ridx = details_sorted_rec_idx_[i];
        if (ridx >= snapshot_.processes.size()) continue;
        const auto& p = snapshot_.processes[ridx];
        const auto& meta = meta_cache_.get_or_probe(p, probes_budget > 0, true);
        if (meta.probed_details && probes_budget > 0) --probes_budget;

        const float ry = list_viewport_.top + static_cast<float>(i) * kRowHeight - scroll_offset_;
        const RectF rr = make_rect(list_viewport_.left, ry, list_viewport_.right, ry + kRowHeight);
        if (p.pid == selected_pid_) renderer_.fill_rect(rr, theme::blend_over(t.surface_selected, t.surface_card));
        else if (static_cast<int>(i) == hovered_row_) renderer_.fill_rect(rr, theme::blend_over(t.surface_hover, t.surface_card));
        else if (i % 2 == 1) renderer_.fill_rect(rr, zebra_bg);
        add_hit(rr, HitProcessRow, static_cast<int>(i), p.pid);

        char cell[32];
        std::string raw_exe(p.name, p.name_len);
        HICON ic = nullptr;
        std::string friendly_desc;
        resolve_row_identity(to_lower_ascii(raw_exe), p.pid, raw_exe, {}, false, icon_budget, icon_more, ic, friendly_desc);
        const float icy = ry + (kRowHeight - 16.0f) * 0.5f;
        if (ic) renderer_.draw_hicon(ic, make_rect(col_left[0] + 6.0f, icy, col_left[0] + 22.0f, icy + 16.0f));
        else renderer_.draw_icon(theme::lucide::IconId::List, make_rect(col_left[0] + 7.0f, icy + 1.0f, col_left[0] + 21.0f, icy + 15.0f), t.text_muted, 1.5f);
        renderer_.draw_text_utf8(raw_exe, make_rect(col_left[0] + 28.0f, ry, col_right[0] - 4, ry + kRowHeight), t.text_primary, FontStyle::Body);
        if (det_col_vis_[1]) {
            ht::win::fmt_a(cell, sizeof(cell), "%u", p.pid);
            renderer_.draw_text_utf8(cell, make_rect(col_left[1] + 2, ry, col_right[1] - 6, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (det_col_vis_[2]) {
            renderer_.draw_text_utf8(core::status_to_string(p.status), make_rect(col_left[2] + 4, ry, col_right[2] - 2, ry + kRowHeight),
                                     p.status == core::ProcessStatus::Efficiency ? t.ok : (p.status == core::ProcessStatus::Suspended ? t.suspended : t.text_secondary), FontStyle::Small);
        }
        if (det_col_vis_[3]) {
            if (meta.user_protected) {
                renderer_.draw_text(L(i18n::S::UserProtected), make_rect(col_left[3] + 4, ry, col_right[3] - 2, ry + kRowHeight), t.text_secondary, FontStyle::Small);
            } else {
                renderer_.draw_text_utf8(meta.user_name.empty() ? "—" : meta.user_name, make_rect(col_left[3] + 4, ry, col_right[3] - 2, ry + kRowHeight), t.text_secondary, FontStyle::Small);
            }
        }
        if (det_col_vis_[4]) {
            ht::win::fmt_a(cell, sizeof(cell), "%.1f%%", p.cpu_percent);
            renderer_.draw_text_utf8(cell, make_rect(col_left[4] + 2, ry, col_right[4] - 6, ry + kRowHeight), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (det_col_vis_[5]) {
            core::ProcessModel::format_bytes(p.private_bytes > 0 ? p.private_bytes : p.working_set_bytes, cell, sizeof(cell));
            renderer_.draw_text_utf8(cell, make_rect(col_left[5] + 2, ry, col_right[5] - 6, ry + kRowHeight), t.text_primary, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (det_col_vis_[6]) {
            core::ProcessModel::format_bytes(p.commit_bytes, cell, sizeof(cell));
            renderer_.draw_text_utf8(cell, make_rect(col_left[6] + 2, ry, col_right[6] - 6, ry + kRowHeight), t.text_secondary, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (det_col_vis_[7]) {
            ht::win::fmt_a(cell, sizeof(cell), "%u/%u", meta.gdi_objects, meta.user_objects);
            renderer_.draw_text_utf8(cell, make_rect(col_left[7] + 2, ry, col_right[7] - 6, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        }
        if (det_col_vis_[8]) {
            renderer_.draw_text_utf8(core::priority_to_string(meta.priority), make_rect(col_left[8] + 4, ry, col_right[8] - 2, ry + kRowHeight), t.text_secondary, FontStyle::Small);
        }
        if (det_col_vis_[9]) {
            const std::string& desc_or_path = !meta.file_description.empty()
                                                  ? meta.file_description
                                                  : (!friendly_desc.empty() && friendly_desc != raw_exe ? friendly_desc : meta.full_path);
            renderer_.draw_text_utf8(desc_or_path.empty() ? "—" : desc_or_path, make_rect(col_left[9] + 4, ry, col_right[9] - 6, ry + kRowHeight), t.text_muted, FontStyle::Small);
        }
    }
    renderer_.pop_clip();
    if (icon_more) schedule_icon_probe_followup();

    draw_vertical_scrollbar(t, make_rect(card.right - kScrollbarThickness, list_viewport_.top, card.right - 1.0f, list_viewport_.bottom),
                            static_cast<float>(total_det) * kRowHeight, vh);
    if (need_hscroll) {
        draw_horizontal_scrollbar(t, make_rect(card.left + 1.0f, card.bottom - kScrollbarThickness, card.right - kScrollbarThickness, card.bottom - 1.0f),
                                  total_cols_w, view_w);
    }
}

// =================================================================================================
// PAGE 7: SERVICES (Sortable Columns + Friendly Display Names + Scrollbar!)
// =================================================================================================
void AppWindow::draw_services_page(const theme::SemanticTheme& t, RectF area) {
    float y = area.top;
    uint32_t running_cnt = 0;
    for (const auto& s : services_) if (s.state == core::ServiceState::Running) ++running_cnt;
    wchar_t title[96];
    ht::win::fmt_w(title, 96, L"%ls (%u / %u)", L(i18n::S::NavServices), running_cnt, static_cast<unsigned>(services_.size()));
    const float st_w = std::ceil(renderer_.measure_text_width(title, FontStyle::Title));
    renderer_.draw_text(title, make_rect(area.left, y, area.left + st_w + 8.0f, y + 30.0f), t.text_primary, FontStyle::Title);

    const bool has_sel = (selected_service_idx_ >= 0 && static_cast<size_t>(selected_service_idx_) < services_.size());
    float rx_cur = area.right;
    auto push_btn = [&](const wchar_t* lbl, theme::Color col, int kind, bool en) {
        const float bw = measure_button_w(theme::lucide::IconId::Count, lbl, 56.0f);
        if (rx_cur - bw < area.left + st_w + 12.0f) return;
        draw_action_button(t, make_rect(rx_cur - bw, y + 1.0f, rx_cur, y + 30.0f), theme::lucide::IconId::Count, lbl, col, kind, en, 0, false);
        rx_cur -= bw + 6.0f;
    };
    push_btn(L(i18n::S::BtnOpenServicesMmc), t.accent, HitOpenServicesMmc, true);
    push_btn(L(i18n::S::BtnRefresh), t.text_primary, HitRefreshTab, true);
    push_btn(L(i18n::S::BtnRestart), t.warn, HitServiceRestart, has_sel);
    push_btn(L(i18n::S::BtnStop), t.danger, HitServiceStop, has_sel);
    push_btn(L(i18n::S::BtnStart), t.ok, HitServiceStart, has_sel);

    y += 36.0f;
    const RectF card = make_rect(area.left, y, area.right, area.bottom);
    renderer_.draw_card(card, t, 8.0f);

    const float tw = card.width() - kScrollbarThickness - 2.0f;
    const float cw[5] = {tw * 0.42f, tw * 0.22f, tw * 0.09f, tw * 0.14f, tw * 0.13f};
    float cx[6]; cx[0] = card.left + 1.0f;
    for (int i = 0; i < 5; ++i) cx[i + 1] = cx[i] + cw[i];

    const RectF hdr = make_rect(card.left + 1, card.top + 1, card.right - 1, card.top + 32.0f);
    renderer_.fill_rect(hdr, t.surface_subtle);
    renderer_.draw_line(card.left, hdr.bottom, card.right, hdr.bottom, t.border_subtle, 1.0f);
    const wchar_t* lbls[5] = {L(i18n::S::ColName), L(i18n::S::ColServiceName), L(i18n::S::ColPid), L(i18n::S::ColStatus), L(i18n::S::ColServiceType)};
    for (int c = 0; c < 5; ++c) {
        const RectF cr = make_rect(cx[c], hdr.top, cx[c + 1], hdr.bottom);
        if (c > 0) renderer_.draw_line(cx[c], hdr.top + 5.0f, cx[c], hdr.bottom - 5.0f, t.border_subtle, 1.0f);
        const bool sorted = (services_sort_col_ == c);
        std::wstring txt = lbls[c];
        if (sorted) txt += services_sort_desc_ ? L" \u25BC" : L" \u25B2";
        renderer_.draw_text(txt, make_rect(cx[c] + 10.0f, hdr.top, cx[c + 1] - 8.0f, hdr.bottom),
                            sorted ? t.accent : t.text_secondary, FontStyle::SmallBold, c == 2 ? TextAlign::Right : (c == 3 ? TextAlign::Center : TextAlign::Left));
        add_hit(cr, HitTabColHeader, c);
    }

    list_viewport_ = make_rect(card.left + 1, hdr.bottom + 1, card.right - kScrollbarThickness - 1, card.bottom - 2);
    const float vh = std::max(1.0f, list_viewport_.height());
    const theme::Color zebra_bg = theme::blend_over(theme::with_alpha(t.surface_subtle, 0.30f), t.surface_card);
    renderer_.push_clip(list_viewport_);
    const size_t first = static_cast<size_t>(std::max(0.0f, scroll_offset_ / kRowHeight));
    const size_t end = std::min(filtered_service_idx_.size(), first + static_cast<size_t>(vh / kRowHeight) + 2);
    for (size_t i = first; i < end; ++i) {
        const size_t real_idx = filtered_service_idx_[i];
        const auto& s = services_[real_idx];
        const float ry = list_viewport_.top + static_cast<float>(i) * kRowHeight - scroll_offset_;
        const RectF rr = make_rect(list_viewport_.left, ry, list_viewport_.right, ry + kRowHeight);
        if (static_cast<int>(real_idx) == selected_service_idx_) renderer_.fill_rect(rr, theme::blend_over(t.surface_selected, t.surface_card));
        else if (static_cast<int>(i) == hovered_row_) renderer_.fill_rect(rr, theme::blend_over(t.surface_hover, t.surface_card));
        else if (i % 2 == 1) renderer_.fill_rect(rr, zebra_bg);
        add_hit(rr, HitServiceRow, static_cast<int>(real_idx));

        const bool run = (s.state == core::ServiceState::Running);
        const float icy = ry + (kRowHeight - 15.0f) * 0.5f;
        renderer_.draw_icon(theme::lucide::IconId::Cog, make_rect(cx[0] + 10.0f, icy, cx[0] + 25.0f, icy + 15.0f),
                            run ? t.accent : t.text_muted, 1.55f);
        const std::string& friendly = !s.display_name.empty() ? s.display_name : s.name;
        renderer_.draw_text_utf8(friendly, make_rect(cx[0] + 31.0f, ry, cx[1] - 6.0f, ry + kRowHeight), t.text_primary, FontStyle::BodyMedium);
        renderer_.draw_text_utf8(s.name, make_rect(cx[1] + 10.0f, ry, cx[2] - 6.0f, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall);
        if (s.pid > 0) {
            char pbuf[16]; ht::win::fmt_a(pbuf, sizeof(pbuf), "%u", s.pid);
            renderer_.draw_text_utf8(pbuf, make_rect(cx[2] + 4.0f, ry, cx[3] - 8.0f, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        } else {
            renderer_.draw_text(L"—", make_rect(cx[2] + 4.0f, ry, cx[3] - 8.0f, ry + kRowHeight), t.text_muted, FontStyle::MonoSmall, TextAlign::Right);
        }
        renderer_.draw_pill(make_rect(cx[3] + 10.0f, ry + 6.0f, cx[4] - 10.0f, ry + kRowHeight - 6.0f),
                            L(run ? i18n::S::StateRunning : s.state == core::ServiceState::Stopped ? i18n::S::StateStopped :
                              s.state == core::ServiceState::Paused ? i18n::S::StatePaused : i18n::S::StatePending),
                            theme::with_alpha(run ? t.ok : t.text_muted, 0.16f), run ? t.ok : t.text_muted, FontStyle::SmallBold);
        renderer_.draw_text(L(s.is_shared_process ? i18n::S::SvcTypeShared : i18n::S::SvcTypeOwn), make_rect(cx[4] + 10.0f, ry, cx[5] - 8.0f, ry + kRowHeight), t.text_muted, FontStyle::Small);
    }
    renderer_.pop_clip();

    draw_vertical_scrollbar(t, make_rect(card.right - kScrollbarThickness, list_viewport_.top, card.right - 1.0f, list_viewport_.bottom),
                            static_cast<float>(filtered_service_idx_.size()) * kRowHeight, vh);
}

void AppWindow::refresh_admin_settings_state() {
    taskmgr_owner_ = core::taskmgr_owner();
    native_entries_ = core::native_taskmgr_entries();
    svc_installed_ = core::is_telemetry_service_installed();
    telemetry_svc_enabled_ = svc_installed_ && core::is_telemetry_service_running();
    svc_etw_state_ = core::query_telemetry_service_etw_state();
    silent_admin_task_state_ = core::query_silent_admin_task_state();
    silent_admin_enabled_ = (silent_admin_task_state_ == core::TaskQueryState::Ready) ||
                            (silent_admin_task_state_ == core::TaskQueryState::Unknown && core::is_silent_admin_task_enabled());
}

void AppWindow::draw_segmented_track(const theme::SemanticTheme& t, uint8_t seg_id, RectF track,
                                     const SegItem* items, size_t count,
                                     const float* seg_lx, const float* seg_ly, const float* seg_w,
                                     float row_h, int hit_kind) {
    const theme::Color track_bg = t.is_dark
        ? theme::blend_over(theme::Color{0.0f, 0.0f, 0.0f, 0.34f}, t.surface_card)
        : theme::blend_over(theme::Color{0.05f, 0.08f, 0.14f, 0.075f}, t.surface_card);
    const theme::Color track_bd = t.is_dark
        ? theme::blend_over(theme::Color{1.0f, 1.0f, 1.0f, 0.09f}, track_bg)
        : theme::blend_over(theme::Color{0.0f, 0.0f, 0.0f, 0.10f}, track_bg);
    renderer_.fill_rounded_rect(track, 7.0f, track_bg);
    renderer_.stroke_rounded_rect(track, 7.0f, track_bd, 1.0f);

    int active_idx = -1;
    for (size_t i = 0; i < count; ++i) {
        if (items[i].active) { active_idx = static_cast<int>(i); break; }
    }

    auto& anim = seg_anims_[seg_id];
    if (active_idx >= 0) {
        const float tx = seg_lx[active_idx];
        const float ty = seg_ly[active_idx];
        const float tw = seg_w[active_idx];
        if (!anim.initialized || !animations_enabled_) {
            anim.initialized = true;
            anim.active = false;
            anim.last_idx = active_idx;
            anim.cur_x = anim.to_x = tx;
            anim.cur_y = anim.to_y = ty;
            anim.cur_w = anim.to_w = tw;
        } else if (anim.last_idx != active_idx) {
            anim.from_x = anim.cur_x;
            anim.from_y = anim.cur_y;
            anim.from_w = anim.cur_w;
            anim.to_x = tx;
            anim.to_y = ty;
            anim.to_w = tw;
            anim.last_idx = active_idx;
            anim.start_ms = qpc_now_ms();
            anim.active = true;
            update_anim_timer();
        } else if (!anim.active) {
            anim.cur_x = anim.to_x = tx;
            anim.cur_y = anim.to_y = ty;
            anim.cur_w = anim.to_w = tw;
        } else {
            anim.to_x = tx;
            anim.to_y = ty;
            anim.to_w = tw;
        }
    } else {
        anim.active = false;
        anim.last_idx = -1;
    }

    for (size_t i = 0; i < count; ++i) {
        const RectF sr = make_rect(track.left + seg_lx[i], track.top + seg_ly[i],
                                   track.left + seg_lx[i] + seg_w[i], track.top + seg_ly[i] + row_h);
        const int hk = items[i].action ? items[i].action : hit_kind;
        const bool hov = !items[i].active && point_in_rect(hover_x_, hover_y_, sr);
        const bool prs = !items[i].active && is_pressed(hk, items[i].param);
        if (prs || hov) {
            const theme::Color overlay = t.is_dark
                ? theme::Color{1.0f, 1.0f, 1.0f, prs ? 0.11f : 0.065f}
                : theme::Color{0.0f, 0.0f, 0.0f, prs ? 0.09f : 0.055f};
            renderer_.fill_rounded_rect(sr, 5.0f, theme::blend_over(overlay, track_bg));
        }
        add_hit(sr, hk, items[i].param);
    }

    if (active_idx >= 0) {
        const RectF thumb = make_rect(track.left + anim.cur_x, track.top + anim.cur_y,
                                      track.left + anim.cur_x + anim.cur_w, track.top + anim.cur_y + row_h);
        const theme::Color thumb_bg = t.is_dark
            ? theme::blend_over(theme::with_alpha(t.accent, 0.24f), t.surface_elevated)
            : theme::blend_over(theme::with_alpha(t.accent, 0.12f), t.surface_card);
        const theme::Color thumb_bd = theme::blend_over(theme::with_alpha(t.accent, t.is_dark ? 0.65f : 0.55f), track_bg);
        renderer_.fill_rounded_rect(thumb, 5.0f, thumb_bg);
        renderer_.stroke_rounded_rect(thumb, 5.0f, thumb_bd, 1.15f);
    }

    for (size_t i = 0; i < count; ++i) {
        const RectF sr = make_rect(track.left + seg_lx[i], track.top + seg_ly[i],
                                   track.left + seg_lx[i] + seg_w[i], track.top + seg_ly[i] + row_h);
        const bool hov = point_in_rect(hover_x_, hover_y_, sr);
        const theme::Color fg = items[i].active ? t.accent : (hov ? t.text_primary : t.text_secondary);
        renderer_.draw_text(items[i].lbl, sr, fg, items[i].active ? FontStyle::SmallBold : FontStyle::Small, TextAlign::Center);
    }
}

// =================================================================================================
// PAGE 8: SETTINGS (Redesigned 6-Section Fluent 2 + Toggle Switches + Custom Hotkeys + Adaptive!)
// =================================================================================================
void AppWindow::draw_settings_page(const theme::SemanticTheme& t, RectF area) {
    renderer_.draw_text(L(i18n::S::NavSettings), make_rect(area.left, area.top, area.right, area.top + 30.0f), t.text_primary, FontStyle::Title);

    using S = i18n::S;
    using Section = SettingsScroll;
    constexpr S labels[] = {S::SetSecGeneral, S::SetSecAppearance, S::SetSecPerformance,
                            S::SetSecShortcuts, S::SetSecTools, S::SetSecAdmin};
    static_assert(std::size(labels) == Section::Count);
    float nav_w = 0;
    for (auto label : labels) nav_w = std::max(nav_w, renderer_.measure_text_width(L(label), FontStyle::SmallBold));
    nav_w = std::clamp(nav_w + 58.0f, 156.0f, 208.0f);
    const bool compact = area.width() < nav_w + 460.0f;
    if (compact) nav_w = 40.0f;
    list_viewport_ = make_rect(area.left + nav_w + 16.0f, area.top + 36.0f, area.right - kScrollbarThickness - 2.0f, area.bottom);
    const float vh = std::max(1.0f, list_viewport_.height());
    const float max_w = std::min(820.0f, list_viewport_.width());
    const float x0 = list_viewport_.left;
    const size_t first_hit = hits_.size();
    auto& tops = settings_scroll_.top;
    renderer_.push_clip(list_viewport_);
    float y = list_viewport_.top - scroll_offset_;
    const float start_y = y;

    auto draw_section_hdr = [&](Section::Section section) {
        if (section != Section::General) y += 10.0f;
        tops[section] = y - start_y;
        const wchar_t* sec_title = L(labels[section]);
        const RectF r = make_rect(x0 + 2.0f, y, x0 + max_w, y + 24.0f);
        if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
            renderer_.draw_text(sec_title, r, t.text_primary, FontStyle::Heading);
        }
        y += 28.0f;
    };

    auto draw_toggle_row = [&](const wchar_t* title, const wchar_t* desc, bool on, int hit_kind) {
        const RectF r = make_rect(x0, y, x0 + max_w, y + 58.0f);
        if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
            const bool hov = point_in_rect(hover_x_, hover_y_, r);
            const bool prs = is_pressed(hit_kind);
            const theme::Color card_bg = prs ? theme::blend_over(theme::with_alpha(t.accent, 0.08f), t.surface_card)
                                             : (hov ? theme::blend_over(t.surface_hover, t.surface_card) : t.surface_card);
            renderer_.fill_rounded_rect(r, 8.0f, card_bg);
            renderer_.stroke_rounded_rect(r, 8.0f, (hov || prs) ? theme::blend_over(theme::with_alpha(t.accent, 0.45f), t.border_subtle) : t.border_subtle, 1.0f);

            const wchar_t* state_txt = on ? L(i18n::S::ToggleOn) : L(i18n::S::ToggleOff);
            const float st_w = std::ceil(renderer_.measure_text_width(state_txt, FontStyle::SmallBold));
            const float sw_w = 42.0f;
            const float sw_h = 20.0f;
            const float right_reserve = sw_w + st_w + 34.0f;

            renderer_.draw_text(title, make_rect(r.left + 16.0f, r.top + 9.0f, r.right - right_reserve, r.top + 29.0f), t.text_primary, FontStyle::BodyMedium);
            renderer_.draw_text(desc, make_rect(r.left + 16.0f, r.top + 31.0f, r.right - right_reserve, r.bottom - 7.0f), t.text_muted, FontStyle::Small);

            const RectF sw_r = make_rect(r.right - 16.0f - sw_w, r.top + (58.0f - sw_h) * 0.5f, r.right - 16.0f, r.top + (58.0f + sw_h) * 0.5f);
            renderer_.draw_text(state_txt, make_rect(sw_r.left - st_w - 10.0f, r.top, sw_r.left - 8.0f, r.bottom),
                                on ? t.accent : t.text_muted, FontStyle::SmallBold, TextAlign::Right);
            renderer_.draw_toggle_switch(sw_r, on, hov, prs, t);
            add_hit(r, hit_kind);
        }
        y += 64.0f;
    };

    using ChipItem = SegItem;
    auto draw_segmented_card = [&](SegId seg_id, const wchar_t* title, const wchar_t* desc,
                                   const ChipItem* items, size_t count, int hit_kind) {
        constexpr float kPad = 3.0f;
        constexpr float kGap = 3.0f;
        constexpr float kSegH = 26.0f;
        const float max_track_w = std::max(120.0f, max_w - 32.0f);
        const float max_inner_w = std::max(80.0f, max_track_w - kPad * 2.0f);

        std::vector<float> seg_w(count), seg_lx(count), seg_ly(count);
        float cx = 0.0f;
        float cy = 0.0f;
        int rows = 1;
        float used_w = 0.0f;
        for (size_t i = 0; i < count; ++i) {
            seg_w[i] = std::min(max_inner_w, std::max(60.0f, std::ceil(renderer_.measure_text_width(items[i].lbl, FontStyle::SmallBold)) + 24.0f));
            if (cx > 0.0f && cx + seg_w[i] > max_inner_w) {
                ++rows;
                cx = 0.0f;
                cy += kSegH + kGap;
            }
            seg_lx[i] = kPad + cx;
            seg_ly[i] = kPad + cy;
            cx += seg_w[i] + kGap;
            used_w = std::max(used_w, cx - kGap);
        }
        const float track_w = std::min(max_track_w, used_w + kPad * 2.0f);
        const float track_h = kPad * 2.0f + static_cast<float>(rows) * kSegH + static_cast<float>(rows - 1) * kGap;
        const float card_h = (title ? 52.0f : 14.0f) + track_h + 12.0f;
        const RectF r = make_rect(x0, y, x0 + max_w, y + card_h);
        if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
            renderer_.draw_card(r, t, 8.0f);
            if (title) renderer_.draw_text(title, make_rect(r.left + 16.0f, r.top + 9.0f, r.right - 16.0f, r.top + 28.0f), t.text_primary, FontStyle::BodyMedium);
            if (desc) renderer_.draw_text(desc, make_rect(r.left + 16.0f, r.top + 29.0f, r.right - 16.0f, r.top + 46.0f), t.text_muted, FontStyle::Small);
            const RectF track = make_rect(r.left + 16.0f, r.top + (title ? 51.0f : 13.0f),
                                          r.left + 16.0f + track_w, r.top + (title ? 51.0f : 13.0f) + track_h);
            draw_segmented_track(t, seg_id, track, items, count, seg_lx.data(), seg_ly.data(), seg_w.data(), kSegH, hit_kind);
        }
        y += card_h + 6.0f;
    };

    auto draw_chip_card = [&](const wchar_t* title, const wchar_t* desc, const ChipItem* items, size_t count, int hit_kind) {
        // Pre-measure multi-line flow layout so chips NEVER clip in any language or narrow window!
        const float inner_w = std::max(120.0f, max_w - 32.0f);
        float cur_x = 0.0f;
        int rows = 1;
        std::vector<float> widths(count);
        for (size_t i = 0; i < count; ++i) {
            widths[i] = measure_button_w(theme::lucide::IconId::Count, items[i].lbl, 58.0f);
            if (cur_x > 0.0f && cur_x + widths[i] > inner_w) {
                ++rows;
                cur_x = 0.0f;
            }
            cur_x += widths[i] + 8.0f;
        }
        const float card_h = (title ? 56.0f : 28.0f) + static_cast<float>(rows) * 32.0f;
        const RectF r = make_rect(x0, y, x0 + max_w, y + card_h);
        if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
            renderer_.draw_card(r, t, 8.0f);
            if (title) renderer_.draw_text(title, make_rect(r.left + 16.0f, r.top + 9.0f, r.right - 16.0f, r.top + 28.0f), t.text_primary, FontStyle::BodyMedium);
            if (desc) renderer_.draw_text(desc, make_rect(r.left + 16.0f, r.top + 29.0f, r.right - 16.0f, r.top + 46.0f), t.text_muted, FontStyle::Small);

            float bx = r.left + 16.0f;
            float by = r.top + (title ? 52.0f : 16.0f);
            for (size_t i = 0; i < count; ++i) {
                if (bx > r.left + 16.5f && bx + widths[i] > r.right - 16.0f) {
                    bx = r.left + 16.0f;
                    by += 32.0f;
                }
                const RectF br = make_rect(bx, by, bx + widths[i], by + 26.0f);
                draw_action_button(t, br, theme::lucide::IconId::Count, items[i].lbl, t.accent,
                                   items[i].action ? items[i].action : hit_kind, true, items[i].param, items[i].active);
                bx += widths[i] + 8.0f;
            }
        }
        y += card_h + 6.0f;
    };

    // ── Section 1: 常规 (General) ──
    draw_section_hdr(Section::General);
    const bool replaced = taskmgr_owner_ == core::TaskManagerOwner::HyperTask;
    draw_toggle_row(L(S::SetReplaceTitle), L(taskmgr_owner_ == core::TaskManagerOwner::Conflict ?
                    S::RouteConflict : S::SetReplaceDesc), replaced, HitToggleReplaceTaskMgr);
    {
        if (!replaced && !routes_anim_active_) {
            routes_expanded_ = false;
            routes_expand_p_ = 0.0f;
        }
        const auto r = make_rect(x0, y, x0 + max_w, y + 56);
        if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
            const bool hov = replaced && point_in_rect(hover_x_, hover_y_, r);
            if (replaced) {
                const theme::Color card_bg = hov ? theme::blend_over(t.surface_hover, t.surface_card) : t.surface_card;
                renderer_.fill_rounded_rect(r, 8.0f, card_bg);
                renderer_.stroke_rounded_rect(r, 8.0f, hov ? theme::blend_over(theme::with_alpha(t.accent, 0.45f), t.border_subtle) : t.border_subtle, 1.0f);
            } else {
                renderer_.fill_rounded_rect(r, 8.0f, theme::blend_over(theme::with_alpha(t.window_bg, 0.45f), t.surface_card));
                renderer_.stroke_rounded_rect(r, 8.0f, t.border_subtle, 1.0f);
            }
            renderer_.draw_text(L(S::RoutesTitle), make_rect(x0 + 16, y + 7, r.right - 42, y + 28),
                                replaced ? t.text_primary : t.text_muted, FontStyle::BodyMedium);
            renderer_.draw_text(L(replaced ? S::RoutesOn : S::RoutesOff),
                                make_rect(x0 + 16, y + 28, r.right - 38, y + 49), t.text_muted, FontStyle::Small);
            renderer_.draw_chevron_p(make_rect(r.right - 32, y + 20, r.right - 16, y + 36), routes_expand_p_,
                                     replaced ? (hov ? t.accent : t.text_secondary) : t.text_muted);
            if (replaced) add_hit(r, HitRoutesExpand);
        }
        y += 62;
        if (routes_expand_p_ > 0.004f) {
            const wchar_t* entries[] = {
                L"Ctrl+Shift+Esc", L(S::RouteTaskbar), L(S::RouteSecurity),
                L(S::RouteWinX), L(S::RouteStartMenu), L(S::RouteOther)
            };
            static_assert(std::size(entries) == size_t(core::TaskManagerEntry::Count));
            const wchar_t* native_lbl = L(S::RouteNative);
            const float seg0_w = std::max(88.0f, std::ceil(renderer_.measure_text_width(L"HyperTask", FontStyle::SmallBold)) + 22.0f);
            const float seg1_w = std::max(88.0f, std::ceil(renderer_.measure_text_width(native_lbl, FontStyle::SmallBold)) + 22.0f);
            const float seg_each_w = std::max(seg0_w, seg1_w);
            const float track_w = seg_each_w * 2.0f + 9.0f;
            float full_h = 0.0f;
            float row_hs[std::size(entries)]{};
            for (int i = 0; i < int(std::size(entries)); ++i) {
                const bool stack = max_w < renderer_.measure_text_width(entries[i], FontStyle::Body) + track_w + 52.0f;
                row_hs[i] = stack ? 74.0f : 46.0f;
                full_h += row_hs[i] + 4.0f;
            }
            const float vis_h = full_h * routes_expand_p_;
            const float clip_top = y;
            const float clip_bot = y + vis_h;
            const float sub_y0 = y;
            if (routes_anim_active_) {
                renderer_.push_clip(make_rect(x0, std::max(list_viewport_.top, clip_top),
                                              x0 + max_w + 2.0f, std::min(list_viewport_.bottom, clip_bot)));
            }
            for (int i = 0; i < int(std::size(entries)); ++i) {
                const bool native = (native_entries_ & core::entry_bit(static_cast<core::TaskManagerEntry>(i))) != 0;
                const bool stack = (row_hs[i] > 50.0f);
                const float h = row_hs[i];
                auto row = make_rect(x0 + 10, y, x0 + max_w, y + h);
                if (row.bottom >= list_viewport_.top && row.top <= list_viewport_.bottom && (!routes_anim_active_ || row.top < clip_bot)) {
                    renderer_.draw_card(row, t, 6);
                    const float tx = stack ? row.left + 14.0f : (row.right - 12.0f - track_w);
                    const float ty = row.bottom - 39.0f;
                    renderer_.draw_text(entries[i], make_rect(row.left + 14.0f, y, stack ? row.right - 8.0f : tx - 8.0f,
                                        stack ? ty : row.bottom), t.text_primary, FontStyle::Body);
                    const ChipItem r_items[2] = {
                        {L"HyperTask", i * 2, !native},
                        {native_lbl, i * 2 + 1, native},
                    };
                    const float lx[2] = {3.0f, 3.0f + seg_each_w + 3.0f};
                    const float ly[2] = {3.0f, 3.0f};
                    const float sw[2] = {seg_each_w, seg_each_w};
                    draw_segmented_track(t, static_cast<SegId>(SegRoute0 + i),
                                         make_rect(tx, ty, tx + track_w, ty + 32.0f),
                                         r_items, 2, lx, ly, sw, 26.0f, HitRoute);
                }
                y += h + 4;
            }
            if (routes_anim_active_) {
                renderer_.pop_clip();
                y = sub_y0 + vis_h;
            }
        }
    }
    {
        const ChipItem lang_items[] = {
            {L(i18n::S::SetLangAuto), static_cast<int>(i18n::LangChoice::Auto), lang_choice_ == i18n::LangChoice::Auto},
            {L"简体中文", static_cast<int>(i18n::LangChoice::ZhCN), lang_choice_ == i18n::LangChoice::ZhCN},
            {L"繁體中文", static_cast<int>(i18n::LangChoice::ZhTW), lang_choice_ == i18n::LangChoice::ZhTW},
            {L"English", static_cast<int>(i18n::LangChoice::EnUS), lang_choice_ == i18n::LangChoice::EnUS},
            {L"日本語", static_cast<int>(i18n::LangChoice::JaJP), lang_choice_ == i18n::LangChoice::JaJP},
        };
        draw_segmented_card(SegLang, L(i18n::S::SetLangTitle), L(i18n::S::SetLangDesc), lang_items, std::size(lang_items), HitSetLang);
    }
    draw_toggle_row(L(i18n::S::SetExpandGroupsTitle), L(i18n::S::SetExpandGroupsDesc), expand_groups_by_default_, HitToggleExpandGroups);
    draw_toggle_row(L(i18n::S::SetAutoUpdateTitle), L(i18n::S::SetAutoUpdateDesc), auto_update_enabled_, HitToggleAutoUpdate);
    {
        const auto upd = updater_.status();
        const bool is_ready = (upd.state == core::UpdateState::ReadyToApply || upd.state == core::UpdateState::ReadyNeedsAdmin);
        const bool is_busy = (upd.state == core::UpdateState::Checking || upd.state == core::UpdateState::Downloading);
        const RectF r = make_rect(x0, y, x0 + max_w, y + 60.0f);
        if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
            renderer_.draw_card(r, t, 8.0f);
            char ver_line[96];
            ht::win::fmt_a(ver_line, sizeof(ver_line), i18n::tr_utf8(lang_, i18n::S::UpdateCurrentVerFmt), core::kAppVersion);

            char st_line[192];
            theme::Color st_col = t.text_muted;
            switch (upd.state) {
                case core::UpdateState::Checking:
                    ht::win::fmt_a(st_line, sizeof(st_line), "%s", i18n::tr_utf8(lang_, i18n::S::UpdateStatusChecking));
                    st_col = t.accent;
                    break;
                case core::UpdateState::UpToDate:
                    ht::win::fmt_a(st_line, sizeof(st_line), "%s", i18n::tr_utf8(lang_, i18n::S::UpdateStatusUpToDate));
                    st_col = t.ok;
                    break;
                case core::UpdateState::Downloading:
                    ht::win::fmt_a(st_line, sizeof(st_line), i18n::tr_utf8(lang_, i18n::S::UpdateStatusDownloadingFmt), upd.target_version.c_str());
                    st_col = t.accent;
                    break;
                case core::UpdateState::ReadyToApply:
                    ht::win::fmt_a(st_line, sizeof(st_line), i18n::tr_utf8(lang_, i18n::S::UpdateStatusReadyFmt), upd.target_version.c_str());
                    st_col = t.ok;
                    break;
                case core::UpdateState::ReadyNeedsAdmin:
                    ht::win::fmt_a(st_line, sizeof(st_line), i18n::tr_utf8(lang_, i18n::S::UpdateStatusReadyAdminFmt), upd.target_version.c_str());
                    st_col = t.warn;
                    break;
                case core::UpdateState::Failed:
                    ht::win::fmt_a(st_line, sizeof(st_line), "%s", i18n::tr_utf8(lang_, i18n::S::UpdateStatusFailed));
                    st_col = t.danger;
                    break;
                case core::UpdateState::Idle:
                default:
                    ht::win::fmt_a(st_line, sizeof(st_line), "%s", i18n::tr_utf8(lang_, i18n::S::UpdateStatusIdle));
                    break;
            }

            const wchar_t* btn_lbl = is_ready ? L(i18n::S::BtnApplyUpdateNow) : L(i18n::S::BtnCheckUpdate);
            const float bw = measure_button_w(theme::lucide::IconId::Count, btn_lbl, 92.0f);
            renderer_.draw_text_utf8(ver_line, make_rect(r.left + 16.0f, r.top + 9.0f, r.right - bw - 28.0f, r.top + 29.0f),
                                     t.text_primary, FontStyle::BodyMedium);
            renderer_.draw_text_utf8(st_line, make_rect(r.left + 16.0f, r.top + 31.0f, r.right - bw - 28.0f, r.bottom - 7.0f),
                                     st_col, FontStyle::Small);
            draw_action_button(t, make_rect(r.right - 16.0f - bw, r.top + 16.0f, r.right - 16.0f, r.top + 44.0f),
                               theme::lucide::IconId::Count, btn_lbl, t.accent,
                               is_ready ? HitApplyUpdateNow : HitCheckUpdateNow, !is_busy, 0, is_ready);
        }
        y += 66.0f;
    }

    // ── Section 2: 外观与窗口 (Appearance & Window) ──
    draw_section_hdr(Section::Appearance);
    {
        const ChipItem theme_items[] = {
            {theme::get_theme(theme::ThemeId::FluentDarkMica).display_name, static_cast<int>(theme::ThemeId::FluentDarkMica), theme_id_ == theme::ThemeId::FluentDarkMica},
            {theme::get_theme(theme::ThemeId::FluentLightMica).display_name, static_cast<int>(theme::ThemeId::FluentLightMica), theme_id_ == theme::ThemeId::FluentLightMica},
            {theme::get_theme(theme::ThemeId::CatppuccinMocha).display_name, static_cast<int>(theme::ThemeId::CatppuccinMocha), theme_id_ == theme::ThemeId::CatppuccinMocha},
            {theme::get_theme(theme::ThemeId::CatppuccinMacchiato).display_name, static_cast<int>(theme::ThemeId::CatppuccinMacchiato), theme_id_ == theme::ThemeId::CatppuccinMacchiato},
            {theme::get_theme(theme::ThemeId::CatppuccinLatte).display_name, static_cast<int>(theme::ThemeId::CatppuccinLatte), theme_id_ == theme::ThemeId::CatppuccinLatte},
        };
        draw_segmented_card(SegTheme, L(i18n::S::SetThemeTitle), L(i18n::S::SetThemeDesc), theme_items, std::size(theme_items), HitSetThemeId);
    }
    {
        const ChipItem start_items[] = {
            {L(i18n::S::NavProcesses), static_cast<int>(NavPage::Processes), default_start_page_ == NavPage::Processes},
            {L(i18n::S::NavPerformance), static_cast<int>(NavPage::Performance), default_start_page_ == NavPage::Performance},
            {L(i18n::S::NavAppHistory), static_cast<int>(NavPage::AppHistory), default_start_page_ == NavPage::AppHistory},
            {L(i18n::S::NavStartup), static_cast<int>(NavPage::Startup), default_start_page_ == NavPage::Startup},
            {L(i18n::S::NavUsers), static_cast<int>(NavPage::Users), default_start_page_ == NavPage::Users},
            {L(i18n::S::NavDetails), static_cast<int>(NavPage::Details), default_start_page_ == NavPage::Details},
            {L(i18n::S::NavServices), static_cast<int>(NavPage::Services), default_start_page_ == NavPage::Services},
        };
        draw_segmented_card(SegStartPage, L(i18n::S::SetStartPageTitle), L(i18n::S::SetStartPageDesc), start_items, std::size(start_items), HitSetStartPage);
    }
    draw_toggle_row(L(i18n::S::SetAnimTitle), L(i18n::S::SetAnimDesc), animations_enabled_, HitToggleAnimations);
    draw_toggle_row(L(i18n::S::SetSmoothScrollTitle), L(i18n::S::SetSmoothScrollDesc), smooth_scroll_enabled_, HitToggleSmoothScroll);
    {
        const wchar_t* sg_desc = (!renderer_.is_gpu_probed() || renderer_.is_gpu_available())
                                     ? L(i18n::S::SetSmoothGraphsDescGpu)
                                     : L(i18n::S::SetSmoothGraphsDescCpu);
        draw_toggle_row(L(i18n::S::SetSmoothGraphsTitle), sg_desc, smooth_graphs_enabled_, HitToggleSmoothGraphs);
    }
    draw_toggle_row(L(i18n::S::SetAlwaysOnTopTitle), L(i18n::S::SetAlwaysOnTopDesc), always_on_top_, HitToggleAlwaysOnTop);
    draw_toggle_row(L(i18n::S::SetMinTrayTitle), L(i18n::S::SetMinTrayDesc), minimize_to_tray_, HitToggleMinToTray);

    // ── Section 3: 性能与监控 (Performance & Monitoring) ──
    draw_section_hdr(Section::Performance);
    {
        const uint32_t selected = rail_metric_.load();
        std::vector<ChipItem> metrics;
        std::vector<std::wstring> names;
        names.reserve(hw_specs_.gpus.size() + hw_specs_.disks.size());
        auto metric = [&](const wchar_t* label, uint32_t id) {
            metrics.push_back({label, static_cast<int>(id), selected == id});
        };
        auto device = [&](const wchar_t* title, RailMetric kind, unsigned index) {
            wchar_t label[64];
            ht::win::fmt_w(label, 64, L"%ls %u", title, index);
            names.emplace_back(label);
            metric(names.back().c_str(), uint32_t(kind) + index);
        };
        metric(L"CPU", uint32_t(RailMetric::Cpu));
        metric(L(S::PerfMemory), uint32_t(RailMetric::Memory));
        for (const auto& gpu : hw_specs_.gpus) device(L"GPU", RailMetric::Gpu, gpu.gpu_index);
        for (const auto& disk : hw_specs_.disks) device(L(S::PerfDisk), RailMetric::Disk, disk.disk_index);
        if (hw_specs_.npu.available) metric(L"NPU", uint32_t(RailMetric::Npu));
        const bool missing = std::none_of(metrics.begin(), metrics.end(), [](const auto& item) { return item.active; });
        draw_segmented_card(SegRailMetric, L(S::RailMetric), L(missing ? S::MetricMissing : S::RailMetricDesc),
                            metrics.data(), metrics.size(), HitMetric);
    }
    {
        const bool is_p = paused_.load();
        const uint32_t cur_ms = refresh_ms_.load();
        const ChipItem spd_items[] = {
            {L(i18n::S::SpeedHigh), 500, !is_p && cur_ms == 500},
            {L(i18n::S::SpeedNormal), 1000, !is_p && cur_ms == 1000},
            {L(i18n::S::SpeedLow), 2000, !is_p && cur_ms == 2000},
            {L(i18n::S::SpeedPaused), 0, is_p},
        };
        draw_segmented_card(SegSpeed, L(i18n::S::SetSpeedTitle), L(i18n::S::SetSpeedDesc), spd_items, std::size(spd_items), HitSetSpeedMs);
    }

    // ── Section 4: 键盘快捷键 (Customizable Keyboard Shortcuts) ──
    {
        y += 10.0f;
        tops[Section::Shortcuts] = y - start_y;
        const wchar_t* rst_hk = L(i18n::S::HkResetDefaults);
        const float rst_w = measure_button_w(theme::lucide::IconId::Count, rst_hk, 72.0f);
        const RectF sec_r = make_rect(x0 + 2.0f, y, x0 + max_w, y + 26.0f);
        if (sec_r.bottom >= list_viewport_.top && sec_r.top <= list_viewport_.bottom) {
            renderer_.draw_text(L(i18n::S::SetSecShortcuts), make_rect(sec_r.left, sec_r.top, sec_r.right - rst_w - 8.0f, sec_r.bottom), t.text_primary, FontStyle::Heading);
            draw_action_button(t, make_rect(sec_r.right - rst_w, sec_r.top, sec_r.right, sec_r.bottom),
                               theme::lucide::IconId::Count, rst_hk, t.text_secondary, HitHotkeyReset, true, 0, false);
        }
        y += 32.0f;

        static constexpr i18n::S kHkLabels[static_cast<size_t>(HotkeyAction::Count)] = {
            i18n::S::HkPauseResume, i18n::S::HkRefreshNow, i18n::S::HkToggleRail,
            i18n::S::HkToggleOverview, i18n::S::HkToggleGraph, i18n::S::HkToggleAnim,
        };
        const float row_h = 38.0f;
        const float card_h = row_h * static_cast<float>(HotkeyAction::Count) + 8.0f;
        const RectF cr = make_rect(x0, y, x0 + max_w, y + card_h);
        if (cr.bottom >= list_viewport_.top && cr.top <= list_viewport_.bottom) {
            renderer_.draw_card(cr, t, 8.0f);
            std::wstring key_txts[static_cast<size_t>(HotkeyAction::Count)];
            float uni_kw = 128.0f;
            for (size_t i = 0; i < static_cast<size_t>(HotkeyAction::Count); ++i) {
                const bool cap = (capturing_hotkey_idx_ == static_cast<int>(i));
                key_txts[i] = cap ? std::wstring(L(i18n::S::HkPressKey)) : format_hotkey(hotkeys_[i]);
                uni_kw = std::max(uni_kw, std::ceil(renderer_.measure_text_width(key_txts[i], FontStyle::SmallBold)) + 36.0f);
            }
            uni_kw = std::min(uni_kw, std::max(112.0f, cr.width() * 0.42f));
            for (size_t i = 0; i < static_cast<size_t>(HotkeyAction::Count); ++i) {
                const float ry = cr.top + 4.0f + static_cast<float>(i) * row_h;
                if (i > 0) {
                    renderer_.draw_line(cr.left + 16.0f, ry, cr.right - 16.0f, ry, t.border_subtle, 1.0f);
                }
                const bool cap = (capturing_hotkey_idx_ == static_cast<int>(i));
                renderer_.draw_text(L(kHkLabels[i]), make_rect(cr.left + 16.0f, ry, cr.right - uni_kw - 28.0f, ry + row_h),
                                    t.text_primary, FontStyle::Body);
                const RectF kbtn = make_rect(cr.right - 16.0f - uni_kw, ry + 6.0f, cr.right - 16.0f, ry + row_h - 6.0f);
                draw_action_button(t, kbtn, theme::lucide::IconId::Count, key_txts[i].c_str(), t.accent, HitHotkeyBind, true, static_cast<int>(i), cap);
            }
        }
        y += card_h + 6.0f;
    }

    // ── Section 5: 系统工具 (System Tools) ──
    draw_section_hdr(Section::Tools);
    {
        const ChipItem tools[] = {
            {L(S::BtnOpenResMon), 0, false, HitOpenResMon},
            {L(S::BtnOpenServices), 0, false, HitOpenServicesMmc},
            {L(S::BtnTrimMem), 0, false, HitTrimMemory},
        };
        draw_chip_card(nullptr, nullptr, tools, std::size(tools), 0);
    }

    // ── Section 6: 管理员权限 (Administrator Privileges: Temporary vs Mutually Exclusive Permanent) ──
    {
        y += 10.0f;
        tops[Section::Admin] = y - start_y;
        constexpr float kHdrH = 28.0f;
        constexpr float kTempCardH = 72.0f;
        constexpr float kPermHdrH = 54.0f;
        constexpr float kRadioRowH = 56.0f;
        constexpr float kPermCardH = kPermHdrH + 3.0f * kRadioRowH + 8.0f;

        float pulse = 0.0f;
        if (admin_highlight_active_) {
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            const double el_ms = static_cast<double>(now.QuadPart - admin_highlight_start_qpc_) / anim_qpc_freq_ms_;
            if (el_ms >= 0.0 && el_ms < 1700.0) {
                if (!animations_enabled_) {
                    // Respect reduced-motion preference: calm static emphasis border without flashing
                    pulse = 0.65f;
                } else {
                    const float norm = static_cast<float>(el_ms / 1700.0);
                    const float b2 = norm * 2.0f;
                    const float beat = b2 - static_cast<float>(static_cast<int>(b2));
                    const float arch = 4.0f * beat * (1.0f - beat);
                    pulse = arch * arch * (1.0f - 0.25f * norm);
                }
            }
        }
        const theme::Color pulse_wash = theme::with_alpha(t.accent, 0.14f * pulse);
        const theme::Color pulse_ring = theme::with_alpha(t.accent, 0.90f * pulse);

        // Section heading + live status badge reflecting true token & service ETW health
        const RectF hdr_r = make_rect(x0 + 2.0f, y, x0 + max_w, y + 24.0f);
        if (hdr_r.bottom >= list_viewport_.top && hdr_r.top <= list_viewport_.bottom) {
            const float title_x = (pulse > 0.01f) ? (x0 + 10.0f) : (x0 + 2.0f);
            if (pulse > 0.01f) {
                renderer_.fill_rounded_rect(make_rect(x0 + 1.0f, y + 3.0f, x0 + 4.5f, y + 21.0f), 2.0f,
                                            theme::with_alpha(t.accent, std::min(1.0f, 0.35f + 0.65f * pulse)));
            }
            const wchar_t* sec_lbl = L(i18n::S::SetSecAdmin);
            const float sec_w = std::ceil(renderer_.measure_text_width(sec_lbl, FontStyle::Heading));
            renderer_.draw_text(sec_lbl, make_rect(title_x, y, title_x + sec_w + 4.0f, y + 24.0f),
                                pulse > 0.15f ? t.accent : t.text_primary, FontStyle::Heading);

            const wchar_t* badge_lbl = L(i18n::S::AdminStatusStandard);
            theme::Color badge_fg = t.text_secondary;
            theme::Color badge_bg = t.surface_subtle;
            if (is_admin_) {
                badge_lbl = L(i18n::S::AdminStatusElevated);
                badge_fg = t.ok;
                badge_bg = theme::blend_over(theme::with_alpha(t.ok, 0.14f), t.surface_card);
            } else if (telemetry_svc_enabled_) {
                if (svc_etw_state_ == core::TelemetryEtwState::Failed) {
                    badge_lbl = L(i18n::S::AdminStatusSvcFailed);
                    badge_fg = t.danger;
                    badge_bg = theme::blend_over(theme::with_alpha(t.danger, 0.14f), t.surface_card);
                } else {
                    badge_lbl = L(i18n::S::AdminStatusSvcActive);
                    badge_fg = t.ok;
                    badge_bg = theme::blend_over(theme::with_alpha(t.ok, 0.14f), t.surface_card);
                }
            } else if (svc_installed_) {
                badge_lbl = L(i18n::S::AdminStatusSvcStopped);
                badge_fg = t.warn;
                badge_bg = theme::blend_over(theme::with_alpha(t.warn, 0.14f), t.surface_card);
            }
            const float badge_w = std::ceil(renderer_.measure_text_width(badge_lbl, FontStyle::SmallBold)) + 16.0f;
            const float bx = title_x + sec_w + 12.0f;
            if (bx + badge_w <= x0 + max_w) {
                renderer_.draw_pill(make_rect(bx, y + 2.0f, bx + badge_w, y + 22.0f), badge_lbl, badge_bg, badge_fg, FontStyle::SmallBold);
            }
        }
        y += kHdrH;

        // Card A: Temporary — This Session Only
        {
            const RectF r = make_rect(x0, y, x0 + max_w, y + kTempCardH);
            if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
                renderer_.draw_card(r, t, 8.0f);
                if (pulse > 0.01f) renderer_.fill_rounded_rect(r, 8.0f, theme::blend_over(pulse_wash, t.surface_card));
                const float btn_w = is_admin_ ? 0.0f : measure_button_w(theme::lucide::IconId::Shield, L(i18n::S::BtnRelaunchAdmin), 132.0f);
                const float text_r = is_admin_ ? (r.right - 16.0f) : (r.right - btn_w - 28.0f);
                renderer_.draw_text(L(i18n::S::SetAdminTempTitle), make_rect(r.left + 16.0f, r.top + 12.0f, text_r, r.top + 32.0f),
                                    t.text_primary, FontStyle::BodyMedium);
                auto temp_desc = i18n::S::SetAdminTempDesc;
                if (is_admin_) {
                    temp_desc = i18n::S::SetAdminTempActiveDesc;
                } else if (telemetry_svc_enabled_ && svc_etw_state_ == core::TelemetryEtwState::Active &&
                           !hw_specs_.pid_net_requires_admin) {
                    temp_desc = i18n::S::SetAdminTempSvcDesc;
                }
                renderer_.draw_text(L(temp_desc),
                                    make_rect(r.left + 16.0f, r.top + 35.0f, text_r, r.bottom - 10.0f),
                                    t.text_muted, FontStyle::Small);
                if (!is_admin_) {
                    draw_action_button(t, make_rect(r.right - 16.0f - btn_w, r.top + 21.0f, r.right - 16.0f, r.bottom - 21.0f),
                                       theme::lucide::IconId::Shield, L(i18n::S::BtnRelaunchAdmin), t.accent, HitRelaunchAdmin, true, 0, true);
                }
                if (pulse > 0.01f) renderer_.stroke_rounded_rect(r, 8.0f, pulse_ring, 2.0f);
            }
            y += kTempCardH + 8.0f;
        }

        // Card B: Permanent Fix — Mutually Exclusive Radio Group (Off / Background Service / Silent Admin)
        {
            const RectF r = make_rect(x0, y, x0 + max_w, y + kPermCardH);
            if (r.bottom >= list_viewport_.top && r.top <= list_viewport_.bottom) {
                renderer_.draw_card(r, t, 8.0f);
                if (pulse > 0.01f) renderer_.fill_rounded_rect(r, 8.0f, theme::blend_over(pulse_wash, t.surface_card));
                renderer_.draw_text(L(i18n::S::SetAdminPermTitle), make_rect(r.left + 16.0f, r.top + 10.0f, r.right - 16.0f, r.top + 30.0f),
                                    t.text_primary, FontStyle::BodyMedium);
                renderer_.draw_text(L(i18n::S::SetAdminPermDesc), make_rect(r.left + 16.0f, r.top + 31.0f, r.right - 16.0f, r.top + 49.0f),
                                    t.text_muted, FontStyle::Small);
                renderer_.draw_line(r.left + 14.0f, r.top + kPermHdrH, r.right - 14.0f, r.top + kPermHdrH, t.border_subtle, 1.0f);

                const int active_perm = svc_installed_ ? 1 : (silent_admin_enabled_ ? 2 : 0);
                static constexpr i18n::S kOptTitle[3] = {
                    i18n::S::SetAdminPermOffTitle, i18n::S::SetSvcHelperTitle, i18n::S::SetSilentAdminTitle};
                static constexpr i18n::S kOptDesc[3] = {
                    i18n::S::SetAdminPermOffDesc, i18n::S::SetSvcHelperDesc, i18n::S::SetSilentAdminDesc};

                float ry = r.top + kPermHdrH + 4.0f;
                for (int i = 0; i < 3; ++i) {
                    const RectF row_r = make_rect(r.left + 8.0f, ry, r.right - 8.0f, ry + kRadioRowH - 4.0f);
                    const bool disabled_opt =
                        (i == 1 && !os_supports_etw_) ||
                        (i == 2 && account_elev_kind_ == core::AccountElevationKind::StandardUser);
                    const bool sel = (active_perm == i);
                    const bool hov = !disabled_opt && point_in_rect(hover_x_, hover_y_, row_r);
                    const bool prs = !disabled_opt && is_pressed(HitSetPermAdminMode, i);

                    if (sel || hov || prs) {
                        const theme::Color rbg = prs ? theme::blend_over(theme::with_alpha(t.accent, 0.14f), t.surface_card)
                                                     : (sel ? theme::blend_over(theme::with_alpha(t.accent, hov ? 0.12f : 0.08f), t.surface_card)
                                                            : theme::blend_over(t.surface_hover, t.surface_card));
                        renderer_.fill_rounded_rect(row_r, 6.0f, rbg);
                    }
                    if (sel) {
                        renderer_.stroke_rounded_rect(row_r, 6.0f, theme::blend_over(theme::with_alpha(t.accent, 0.45f), t.border_subtle), 1.0f);
                    }

                    const float rx_c = row_r.left + 19.0f;
                    const float ry_c = (row_r.top + row_r.bottom) * 0.5f;
                    const RectF outer_c = make_rect(rx_c - 9.0f, ry_c - 9.0f, rx_c + 9.0f, ry_c + 9.0f);
                    if (sel) {
                        renderer_.fill_rounded_rect(outer_c, 9.0f, t.accent);
                        const theme::Color dot_col = t.is_dark ? theme::Color{0.08f, 0.08f, 0.10f, 1.0f} : theme::Color{1.0f, 1.0f, 1.0f, 1.0f};
                        renderer_.fill_rounded_rect(make_rect(rx_c - 4.0f, ry_c - 4.0f, rx_c + 4.0f, ry_c + 4.0f), 4.0f, dot_col);
                    } else {
                        renderer_.fill_rounded_rect(outer_c, 9.0f, hov ? t.surface_hover : t.surface_subtle);
                        renderer_.stroke_rounded_rect(outer_c, 9.0f, hov ? t.accent : t.text_muted, 1.35f);
                    }

                    std::wstring title_txt = L(kOptTitle[i]);
                    if (i == 2 && account_elev_kind_ == core::AccountElevationKind::StandardUser) {
                        title_txt += L(i18n::S::SetAdminStdAcctNote);
                    }
                    const wchar_t* desc_txt = (i == 1 && !os_supports_etw_) ? L(i18n::S::MsgSvcWin8Required) : L(kOptDesc[i]);
                    renderer_.draw_text(title_txt, make_rect(row_r.left + 38.0f, row_r.top + 6.0f, row_r.right - 12.0f, row_r.top + 26.0f),
                                        disabled_opt ? t.text_muted : t.text_primary, sel ? FontStyle::BodyMedium : FontStyle::Body);
                    renderer_.draw_text(desc_txt, make_rect(row_r.left + 38.0f, row_r.top + 27.0f, row_r.right - 12.0f, row_r.bottom - 5.0f),
                                        t.text_muted, FontStyle::Small);
                    add_hit(row_r, HitSetPermAdminMode, i);
                    ry += kRadioRowH;
                }
                if (pulse > 0.01f) renderer_.stroke_rounded_rect(r, 8.0f, pulse_ring, 2.0f);
            }
            y += kPermCardH + 8.0f;
        }

        // Recovery toggle for Processes page non-admin elevation banner
        draw_toggle_row(L(i18n::S::SetAdminShowBannerTitle), L(i18n::S::SetAdminShowBannerDesc),
                        !net_admin_banner_dismissed_, HitToggleShowAdminBanner);
    }

    renderer_.pop_clip();
    for (size_t i = first_hit; i < hits_.size(); ++i) {
        auto& r = hits_[i].rect;
        r.left = std::max(r.left, list_viewport_.left);
        r.right = std::min(r.right, list_viewport_.right);
        r.top = std::max(r.top, list_viewport_.top);
        r.bottom = std::min(r.bottom, list_viewport_.bottom);
    }
    const int active = settings_scroll_.active(scroll_offset_);
    const float target_pill_y = static_cast<float>(active) * 38.0f;
    if (settings_pill_y_ < 0.0f || !animations_enabled_) {
        settings_pill_y_ = target_pill_y;
        settings_pill_target_sec_ = -1;
    } else if (std::fabs(settings_pill_y_ - target_pill_y) > 0.5f && settings_pill_target_sec_ != active) {
        settings_pill_from_y_ = settings_pill_y_;
        settings_pill_target_sec_ = active;
        settings_pill_start_ms_ = qpc_now_ms();
        update_anim_timer();
    }
    using Icon = theme::lucide::IconId;
    constexpr Icon icons[] = {Icon::Settings, Icon::Palette, Icon::Activity, Icon::List, Icon::Cog, Icon::Shield};
    for (int i = 0; i < Section::Count; ++i) {
        const float ty = list_viewport_.top + i * 38.0f;
        const auto r = make_rect(area.left, ty, area.left + nav_w, ty + 34.0f);
        const bool hover = point_in_rect(hover_x_, hover_y_, r);
        if (active == i || hover) renderer_.fill_rounded_rect(r, 6, active == i ? t.surface_selected : t.surface_hover);
        const auto color = active == i ? t.accent : t.text_secondary;
        if (compact && hover) {
            const float indent = renderer_.measure_text_width(L(S::NavSettings), FontStyle::Title) + 16;
            renderer_.draw_text(L(labels[i]), make_rect(area.left + indent, area.top, area.right, area.top + 30),
                                t.text_secondary, FontStyle::Body);
        }
        renderer_.draw_icon(icons[i], make_rect(r.left + 12, ty + 9, r.left + 28, ty + 25), color, 1.65f);
        if (!compact) {
            renderer_.draw_text(L(labels[i]), make_rect(r.left + 36, ty, r.right - 8, r.bottom), color,
                                active == i ? FontStyle::BodyMedium : FontStyle::SmallBold);
        }
        add_hit(r, HitSettingsSection, i);
    }
    const float pill_y = list_viewport_.top + settings_pill_y_;
    renderer_.fill_rounded_rect(make_rect(area.left + 1.0f, pill_y + 8.0f, area.left + 4.0f, pill_y + 26.0f), 1.5f, t.accent);
    const float total_h = std::max(y - start_y, tops[Section::Admin] + vh - 4);
    const float before = scroll_offset_;
    draw_vertical_scrollbar(t, make_rect(area.right - kScrollbarThickness, list_viewport_.top, area.right - 1.0f, list_viewport_.bottom),
                            total_h, vh);
    if (before != scroll_offset_) InvalidateRect(hwnd_, nullptr, FALSE);
}

} // namespace ht::ui
