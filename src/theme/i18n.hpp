#pragma once
// Compact UTF-8 i18n engine + Windows Task Manager canonical process names for HyperTask.
// Defaults to Windows UI language (GetUserDefaultUILanguage) with live switching across:
//   - Auto (Follow System)
//   - Simplified Chinese (简体中文)
//   - Traditional Chinese (繁體中文)
//   - English (US)
//   - Japanese (日本語)
//
// Master string tables live in src/theme/i18n.cpp as compact UTF-8 to avoid duplicating
// .rdata across translation units and eliminate heap allocations on tr_utf8().

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ht::i18n {

enum class LangChoice : uint8_t {
    Auto = 0,
    ZhCN = 1,
    ZhTW = 2,
    EnUS = 3,
    JaJP = 4,
    Count
};

enum class Lang : uint8_t {
    ZhCN = 0,
    ZhTW = 1,
    EnUS = 2,
    JaJP = 3,
    Count
};

[[nodiscard]] inline Lang detect_system_lang() noexcept {
    const LANGID lid = GetUserDefaultUILanguage();
    const WORD prim = PRIMARYLANGID(lid);
    const WORD sub = SUBLANGID(lid);
    if (prim == LANG_CHINESE) {
        if (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU) {
            return Lang::ZhTW;
        }
        return Lang::ZhCN;
    }
    if (prim == LANG_JAPANESE) return Lang::JaJP;
    return Lang::EnUS;
}

[[nodiscard]] inline Lang resolve_lang(LangChoice c) noexcept {
    switch (c) {
        case LangChoice::ZhCN: return Lang::ZhCN;
        case LangChoice::ZhTW: return Lang::ZhTW;
        case LangChoice::EnUS: return Lang::EnUS;
        case LangChoice::JaJP: return Lang::JaJP;
        case LangChoice::Auto:
        default: return detect_system_lang();
    }
}

enum class S : uint16_t {
    AppTitle = 0,
    SearchHint,
    SearchHintActive,

    // Navigation
    NavProcesses,
    NavPerformance,
    NavAppHistory,
    NavStartup,
    NavUsers,
    NavDetails,
    NavServices,
    NavSettings,

    // Processes
    ModeGrouped,
    ModeFlat,
    BtnRunNewTask,
    BtnEndTask,
    BtnRestart,
    BtnEcoMode,
    BtnOpenPath,
    ColName,
    ColStatus,
    ColCpu,
    ColMemory,
    ColDisk,
    ColNetwork,
    ColGpu,
    ColPid,
    ColThreads,
    CatApps,
    CatBackground,
    CatWindows,
    StatusEfficiency,
    StatusSuspended,
    StatusHighUsage,
    StatusSystem,

    // Context Menus & Group Actions
    MenuExpandAll,
    MenuCollapseAll,
    MenuDefaultExpandGroups,
    MenuRestartExplorer,
    MenuEndTree,
    MenuEcoOn,
    MenuEcoOff,
    MenuSuspend,
    MenuResume,
    MenuGoToDetails,
    MenuSetPriority,
    MenuSetAffinity,
    MenuOpenFolder,
    MenuSearchOnline,
    MenuProperties,
    MenuCopyPid,
    PrioRealtime,
    PrioHigh,
    PrioAboveNormal,
    PrioNormal,
    PrioBelowNormal,
    PrioIdle,

    // Performance
    PerfMemory,
    PerfDisk,
    PerfDisk0,
    PerfEthernet,
    PerfToggleLogical,
    PerfToggleOverall,
    PerfUtilization,
    PerfSpeed,
    PerfKernelTime,
    PerfProcesses,
    PerfThreads,
    PerfHandles,
    PerfUptime,
    PerfBaseSpeed,
    PerfSockets,
    PerfCores,
    PerfLogicalProcs,
    PerfVirtualization,
    PerfMemInUse,
    PerfMemAvailable,
    PerfMemCommitted,
    PerfMemCached,
    PerfMemPagedPool,
    PerfMemNonPagedPool,
    PerfMemSpeed,
    PerfMemSlots,
    PerfMemFormFactor,
    PerfMemHwReserved,
    PerfMemInstalled,
    PerfMemPageSize,
    PerfDiskActiveTime,
    PerfDiskAvgResp,
    PerfDiskTransferRate,
    PerfDiskRead,
    PerfDiskWrite,
    PerfDiskTotal,
    PerfNetRecv,
    PerfNetSend,
    PerfGpuDedicated,
    PerfGpuShared,
    PerfGpuDriverVer,
    PerfGpuDriverDate,
    PerfGpuDxVer,
    PerfGpuLocation,
    PerfGpuArch,
    PerfSummaryOverview,
    PerfSummaryGraph,
    PerfBtnGraph,
    PerfBtnOverview,
    PerfBtnFullView,
    Perf60Sec,

    // App History
    BtnDeleteHistory,
    ColAppName,
    ColCpuTime,
    ColDiskReadTotal,
    ColDiskWriteTotal,
    ColPeakMem,
    ColInstances,

    // Startup
    BtnEnableDisable,
    BtnDisableSel,
    BtnEnableSel,
    BtnRescan,
    ColExecutable,
    ColScope,
    ColCommandLine,
    StateEnabled,
    StateDisabled,

    // Users
    ColUser,
    ColSessionId,
    ColProcCount,
    StateActive,
    StateDisconnected,

    // Details
    BtnEndTree,
    BtnAffinity,
    ColImageName,
    ColUserName,
    ColPrivateWs,
    ColCommitSize,
    ColPriority,
    ColDescription,

    // Services
    BtnOpenServicesMmc,
    BtnRefresh,
    BtnStart,
    BtnStop,
    ColServiceName,
    ColServiceType,
    StateRunning,
    StateStopped,

    // Settings (Redesigned concise Win11 layout matching user spec)
    ToggleOn,
    ToggleOff,
    SetSecGeneral,
    SetSecAppearance,
    SetSecPerformance,
    SetSecShortcuts,
    SetSecTools,
    SetSecAdmin,

    SetReplaceTitle,
    SetReplaceDesc,
    SetLangTitle,
    SetLangDesc,
    SetLangAuto,
    SetExpandGroupsTitle,
    SetExpandGroupsDesc,

    SetThemeTitle,
    SetThemeDesc,
    SetStartPageTitle,
    SetStartPageDesc,
    SetAnimTitle,
    SetAnimDesc,
    SetSmoothGraphsTitle,
    SetSmoothGraphsDescGpu,
    SetSmoothGraphsDescCpu,
    SetAlwaysOnTopTitle,
    SetAlwaysOnTopDesc,
    SetMinTrayTitle,
    SetMinTrayDesc,

    SetSpeedTitle,
    SetSpeedDesc,
    SpeedHigh,
    SpeedNormal,
    SpeedLow,
    SpeedPaused,

    HkPauseResume,
    HkRefreshNow,
    HkToggleRail,
    HkToggleOverview,
    HkToggleGraph,
    HkToggleAnim,
    HkPressKey,
    HkResetDefaults,

    SetAdminTempSvcDesc,
    BtnOpenResMon,
    BtnOpenServices,
    BtnTrimMem,

    AdminStatusElevated,
    AdminStatusStandard,
    BtnRelaunchAdmin,
    AdminBadge,

    // Startup / Services / Details semantic labels
    ScopeCurrentUser,
    ScopeAllUsers,
    SvcTypeShared,
    SvcTypeOwn,
    StatePaused,
    StateStartPending,
    StateStopPending,
    StateUnknown,
    UserProtected,
    ProtectedSysProc,

    // Performance cards & detail panes
    PerfPhysicalMem,
    PerfNetRecvShort,
    PerfNetSendShort,
    PerfVramShort,
    PerfCpuChartTitle,
    PerfL1Cache,
    PerfL2Cache,
    PerfL3Cache,
    PerfMemUsageTitle,
    PerfMemCompTitle,
    PerfVolumesLabel,
    PerfVolumeCountFmt,
    PerfNetChartTitle,
    PerfNetAdapterName,
    PerfNetConnType,
    PerfNetLinkSpeed,
    PerfNetIpv4,
    PerfNetIpv6,
    PerfNetTotalRxTx,
    PerfNoGpu,
    PerfGpuDedMemChart,
    PerfGpuShrMemChart,
    PerfGpuPciBus0,
    PerfGpuArchDedicated,
    PerfGpuArchUma,
    PerfNoNpu,
    PerfNpuUtilChart,
    PerfNpuMemChart,
    PerfRamOnBoard,
    PerfRamModule,
    PerfDiskLocal,
    PerfDiskFixed,
    PerfNoActiveNic,

    // Menus, Tray, Details Info Bar
    TrayOpen,
    TrayExit,
    TrayTooltipFmt,
    MenuGpuInitWait,
    MenuResourceValues,
    MenuValMem,
    MenuValDisk,
    MenuValNet,
    MenuValPercent,
    MenuValMemUnit,
    MenuValDiskUnit,
    MenuValNetUnit,
    MenuResetColumns,
    MenuPerfSummaryOverview,
    MenuPerfSummaryGraph,
    MenuPerfExitSummary,
    MenuPerfToggleCpuGrid,
    MenuPerfCopySummary,
    DetailBarFmt,

    // Dialogs
    DlgAffinityTitleFmt,
    DlgAffinityPrompt,
    DlgAffinityAll,
    DlgOk,
    DlgCancel,
    DlgAffinityNeedOne,
    DlgRunTitle,
    DlgRunDesc,

    // Toasts & UI feedback
    ToastColsReset,
    ToastSvcNoProc,
    ToastHistoryReset,
    ToastAlwaysOnTopOn,
    ToastAlwaysOnTopOff,
    ToastMinTrayOn,
    ToastMinTrayOff,
    ToastStartPageSaved,
    ToastPaused,
    ToastResumed,
    ToastIntervalSetFmt,
    ToastMemTrimmed,
    ToastPerfCopied,
    ToastSelectService,
    ToastSelectProcess,
    ToastCopiedPidFmt,
    ToastLiveResumed,
    ToastAnimOn,
    ToastAnimOff,

    // Operation errors & status messages (process_ops / system_info)
    ErrAccessDeniedFmt,
    ErrProcessExitedFmt,
    ErrCodeFmt,
    MsgProtectKernelTerm,
    MsgProtectSelfTerm,
    MsgOpenProcFail,
    MsgTermProcFail,
    MsgTermProcOkFmt,
    MsgTermTreeFail,
    MsgTermTreeOkFmt,
    MsgTermTreeProtectedFmt,
    MsgExplorerStopFail,
    MsgExplorerTermFail,
    MsgExplorerRestartFail,
    MsgExplorerRestartOk,
    MsgSuspendProtect,
    MsgNtSuspendMissing,
    MsgSuspendOpenFail,
    MsgSuspendFail,
    MsgSuspendOkFmt,
    MsgResumeProtect,
    MsgNtResumeMissing,
    MsgResumeOpenFail,
    MsgResumeFail,
    MsgResumeOkFmt,
    MsgPrioProtect,
    MsgPrioOpenFail,
    MsgPrioSetFail,
    MsgPrioOkFmt,
    MsgEcoProtect,
    MsgEcoOpenFail,
    MsgEcoFail,
    MsgEcoOnOkFmt,
    MsgEcoOffOkFmt,
    MsgAffinityInvalid,
    MsgAffinityOpenFail,
    MsgAffinitySetFail,
    MsgAffinityOkFmt,
    MsgAffinityReadFail,
    MsgAffinityDlgFail,
    MsgAffinityCancelled,
    MsgPathQueryFail,
    MsgPathGetFail,
    MsgOpenExplorerFail,
    MsgOpenFolderOkFmt,
    MsgPropsQueryFail,
    MsgPathUnavailable,
    MsgPropsDlgFail,
    MsgPropsOk,
    MsgInvalidProcName,
    MsgSearchOnlineOkFmt,
    MsgSelfPathFail,
    MsgIfeoWriteAdmin,
    MsgIfeoSetFail,
    MsgIfeoReplacedOk,
    MsgIfeoRestoredOk,
    MsgIfeoRestoreAdmin,
    MsgLocateExeFail,
    MsgUacCancelled,
    MsgUacFailed,
    MsgIfeoReplacedAdminOk,
    MsgIfeoToggleFail,
    MsgAdminRestartFail,
    MsgAdminRestarting,
    MsgStartupAdmin,
    MsgStartupWriteFail,
    MsgStartupEnabledFmt,
    MsgStartupDisabledFmt,
    MsgScmOpenFail,
    MsgSvcAdmin,
    MsgSvcOpenFail,
    MsgSvcDeniedAdmin,
    MsgSvcOpFailFmt,
    MsgSvcStartedFmt,
    MsgSvcStoppedFmt,
    MsgSvcRestartedFmt,

    // Per-process network admin hint & Auto-updater
    NetAdminBanner,
    SetAutoUpdateTitle,
    SetAutoUpdateDesc,
    UpdateCurrentVerFmt,
    UpdateStatusIdle,
    UpdateStatusChecking,
    UpdateStatusUpToDate,
    UpdateStatusDownloadingFmt,
    UpdateStatusReadyFmt,
    UpdateStatusReadyAdminFmt,
    UpdateStatusFailed,
    BtnCheckUpdate,
    BtnApplyUpdateNow,
    ToastUpdateChecking,
    ToastUpdateReadyFmt,
    ToastAutoUpdateOn,
    ToastAutoUpdateOff,
    SetSilentAdminTitle,
    SetSilentAdminDesc,
    ToastSilentAdminOn,
    ToastSilentAdminOff,
    NetConnShortFmt,
    BtnDontShowAgain,
    SetSvcHelperTitle,
    SetSvcHelperDesc,
    DlgSvcHelperTitle,
    DlgSvcHelperBody,
    ToastSvcHelperOn,
    ToastSvcHelperOff,
    BtnOpenAdminSettings,
    DlgSilentAdminTitle,
    DlgSilentAdminBody,
    AdminStatusSvcActive,
    SetAdminTempTitle,
    SetAdminTempDesc,
    SetAdminTempActiveDesc,
    SetAdminPermTitle,
    SetAdminPermDesc,
    SetAdminPermOffTitle,
    SetAdminPermOffDesc,
    ToastPermAdminOff,
    MsgPermModeFail,
    MsgSvcWin8Required,
    AdminStatusSvcStopped,
    AdminStatusSvcFailed,
    SetAdminShowBannerTitle,
    SetAdminShowBannerDesc,
    SetAdminStdAcctNote,
    RoutesTitle,
    RoutesOff,
    RoutesOn,
    RouteTaskbar,
    RouteSecurity,
    RouteOther,
    RouteConflict,
    RouteFailed,
    RouteConfirm,
    RailMetric,
    RailMetricDesc,
    MetricMissing,
    SaveFailed,
    NpuShared,
    VolumeNoLabel,
    WindowFailed,
    CopyFailed,
    BrowserFailed,
    StateConnected,
    StatePending,
    RouteNative,
    RouteWinX,
    RouteStartMenu,
    SetSmoothScrollTitle,
    SetSmoothScrollDesc,


    Count
};

inline std::atomic<uint8_t>& active_lang_atom() noexcept {
    static std::atomic<uint8_t> v{static_cast<uint8_t>(Lang::ZhCN)};
    return v;
}

[[nodiscard]] inline Lang active_lang() noexcept {
    return static_cast<Lang>(active_lang_atom().load(std::memory_order_relaxed));
}

inline void set_active_lang(Lang lang) noexcept {
    active_lang_atom().store(static_cast<uint8_t>(lang), std::memory_order_relaxed);
}

// Implemented in src/theme/i18n.cpp (zero-alloc O(1) lookup)
[[nodiscard]] const char* tr_utf8(Lang lang, S id) noexcept;
[[nodiscard]] const char* tr_active_utf8(S id) noexcept;
[[nodiscard]] const wchar_t* tr(Lang lang, S id) noexcept;
[[nodiscard]] const wchar_t* tr_active(S id) noexcept;
[[nodiscard]] const char* priority_utf8(Lang lang, uint8_t idx) noexcept;
[[nodiscard]] const char* proc_status_utf8(Lang lang, uint8_t idx) noexcept;
[[nodiscard]] const char* svc_state_utf8(Lang lang, uint8_t idx) noexcept;
[[nodiscard]] const char* system_process_friendly_name(Lang lang, std::string_view lower_exe) noexcept;

// Lightweight Registry preference persistence (HKCU\Software\HyperTask, zero external files)
inline uint32_t load_pref_u32(const wchar_t* name, uint32_t def_val) noexcept {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\HyperTask", 0, KEY_READ, &key) != ERROR_SUCCESS) return def_val;
    DWORD val = def_val, sz = sizeof(val), type = 0;
    const LONG rc = RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &sz);
    RegCloseKey(key);
    return (rc == ERROR_SUCCESS && type == REG_DWORD) ? static_cast<uint32_t>(val) : def_val;
}

inline void save_pref_u32(const wchar_t* name, uint32_t val) noexcept {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\HyperTask", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        const DWORD dv = val;
        RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&dv), sizeof(dv));
        RegCloseKey(key);
    }
}

} // namespace ht::i18n
