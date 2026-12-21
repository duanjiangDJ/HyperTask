#pragma once
// Zero-allocation compile-time i18n engine + Windows Task Manager canonical process names for HyperTask.
// Defaults to Windows UI language (GetUserDefaultUILanguage) with live switching across:
//   - Auto (Follow System)
//   - Simplified Chinese (简体中文)
//   - Traditional Chinese (繁體中文)
//   - English (US)
//   - Japanese (日本語)

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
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

    SetToolsDesc,
    BtnOpenResMon,
    BtnOpenServices,
    BtnTrimMem,

    SetAdminDesc,
    AdminStatusLabel,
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

    Count
};

inline constexpr const wchar_t* kTable[static_cast<size_t>(S::Count)][static_cast<size_t>(Lang::Count)] = {
    // { zh-CN, zh-TW, en-US, ja-JP }
    {L"任务管理器", L"工作管理員", L"Task Manager", L"タスク マネージャー"},
    {L"键入名称、发布者或 PID 进行搜索 (Ctrl+F)", L"輸入名稱、發行者或 PID 進行搜尋 (Ctrl+F)", L"Type a name, publisher, or PID to search (Ctrl+F)", L"名前、発行元、または PID を入力して検索 (Ctrl+F)"},
    {L"输入名称、PID 或服务名...", L"輸入名稱、PID 或服務名稱...", L"Type name, PID, or service...", L"名前、PID、サービス名を入力..."},

    {L"进程", L"處理程序", L"Processes", L"プロセス"},
    {L"性能", L"效能", L"Performance", L"パフォーマンス"},
    {L"应用历史记录", L"應用程式歷程記錄", L"App history", L"アプリの履歴"},
    {L"启动应用", L"啟動應用程式", L"Startup apps", L"スタートアップ アプリ"},
    {L"用户", L"使用者", L"Users", L"ユーザー"},
    {L"详细信息", L"詳細資料", L"Details", L"詳細"},
    {L"服务", L"服務", L"Services", L"サービス"},
    {L"设置", L"設定", L"Settings", L"設定"},

    {L"分组折叠", L"分組折疊", L"Grouped", L"グループ化"},
    {L"平铺排序", L"平鋪排序", L"Flat", L"フラット"},
    {L"运行新任务", L"執行新工作", L"Run new task", L"新しいタスク"},
    {L"结束任务", L"結束工作", L"End task", L"タスクの終了"},
    {L"重新启动", L"重新啟動", L"Restart", L"再起動"},
    {L"效率模式", L"效率模式", L"Efficiency", L"効率モード"},
    {L"打开路径", L"開啟位置", L"Open path", L"場所を開く"},
    {L"名称", L"名稱", L"Name", L"名前"},
    {L"状态", L"狀態", L"Status", L"状態"},
    {L"CPU", L"CPU", L"CPU", L"CPU"},
    {L"内存", L"記憶體", L"Memory", L"メモリ"},
    {L"磁盘", L"磁碟", L"Disk", L"ディスク"},
    {L"网络", L"網路", L"Network", L"ネットワーク"},
    {L"GPU", L"GPU", L"GPU", L"GPU"},
    {L"PID", L"PID", L"PID", L"PID"},
    {L"线程", L"執行緒", L"Threads", L"スレッド"},
    {L"应用", L"應用程式", L"Apps", L"アプリ"},
    {L"后台进程", L"背景處理程序", L"Background processes", L"バックグラウンド プロセス"},
    {L"Windows 进程", L"Windows 處理程序", L"Windows processes", L"Windows プロセス"},
    {L"效率", L"效率", L"Eco", L"効率"},
    {L"已挂起", L"已暫停", L"Suspended", L"中断"},
    {L"高占用", L"高使用率", L"High", L"高負荷"},
    {L"系统", L"系統", L"System", L"システム"},

    // Context Menus & Group Actions
    {L"展开全部进程分组", L"展開全部處理程序分組", L"Expand all groups", L"すべてのグループを展開"},
    {L"折叠全部进程分组", L"折疊全部處理程序分組", L"Collapse all groups", L"すべてのグループを折りたたむ"},
    {L"默认展开进程分组", L"預設展開處理程序分組", L"Expand groups by default", L"既定でグループを展開"},
    {L"重新启动 (Windows 资源管理器)", L"重新啟動 (Windows 檔案總管)", L"Restart (Windows Explorer)", L"再起動 (エクスプローラー)"},
    {L"结束进程树", L"結束處理程序樹", L"End process tree", L"プロセス ツリーの終了"},
    {L"效率模式 (EcoQoS)", L"效率模式 (EcoQoS)", L"Efficiency mode (EcoQoS)", L"効率モード (EcoQoS)"},
    {L"关闭效率模式 (EcoQoS)", L"關閉效率模式 (EcoQoS)", L"Disable Efficiency mode", L"効率モードをオフ"},
    {L"挂起进程", L"暫停處理程序", L"Suspend process", L"プロセスの中断"},
    {L"恢复进程", L"繼續處理程序", L"Resume process", L"プロセスの再開"},
    {L"转到详细信息", L"移至詳細資料", L"Go to details", L"詳細の表示"},
    {L"设置优先级", L"設定優先順序", L"Set priority", L"優先度の設定"},
    {L"设置相关性...", L"設定親和性...", L"Set affinity...", L"関係の設定..."},
    {L"打开文件所在位置", L"開啟檔案位置", L"Open file location", L"ファイルの場所を開く"},
    {L"联机搜索", L"線上搜尋", L"Search online", L"オンラインで検索"},
    {L"属性", L"內容", L"Properties", L"プロパティ"},
    {L"复制 PID", L"複製 PID", L"Copy PID", L"PID をコピー"},
    {L"实时", L"即時", L"Realtime", L"リアルタイム"},
    {L"高", L"高", L"High", L"高"},
    {L"高于正常", L"高於標準", L"Above normal", L"通常以上"},
    {L"正常", L"標準", L"Normal", L"通常"},
    {L"低于正常", L"低於標準", L"Below normal", L"通常以下"},
    {L"低", L"低", L"Low", L"低"},

    // Performance
    {L"内存", L"記憶體", L"Memory", L"メモリ"},
    {L"磁盘", L"磁碟", L"Disk", L"ディスク"},
    {L"磁盘 0 (C:)", L"磁碟 0 (C:)", L"Disk 0 (C:)", L"ディスク 0 (C:)"},
    {L"以太网", L"乙太網路", L"Ethernet", L"イーサネット"},
    {L"切换: 逻辑处理器", L"切換: 邏輯處理器", L"Logical processors", L"論理プロセッサ"},
    {L"切换: 总体利用率", L"切換: 整體使用率", L"Overall utilization", L"全体使用率"},
    {L"利用率", L"使用率", L"Utilization", L"使用率"},
    {L"速度", L"速度", L"Speed", L"速度"},
    {L"内核时间", L"核心時間", L"Kernel time", L"カーネル時間"},
    {L"进程", L"處理程序", L"Processes", L"プロセス"},
    {L"线程", L"執行緒", L"Threads", L"スレッド"},
    {L"句柄", L"控制代碼", L"Handles", L"ハンドル"},
    {L"正常运行时间", L"執行時間", L"Up time", L"稼働時間"},
    {L"基准速度:", L"基本速度:", L"Base speed:", L"ベース速度:"},
    {L"插槽:", L"插槽:", L"Sockets:", L"ソケット:"},
    {L"内核:", L"核心:", L"Cores:", L"コア:"},
    {L"逻辑处理器:", L"邏輯處理器:", L"Logical processors:", L"論理プロセッサ:"},
    {L"虚拟化:", L"虛擬化:", L"Virtualization:", L"仮想化:"},
    {L"使用中", L"使用中", L"In use", L"使用中"},
    {L"可用", L"可用", L"Available", L"利用可能"},
    {L"已提交", L"已認可", L"Committed", L"コミット済み"},
    {L"已缓存", L"已快取", L"Cached", L"キャッシュ済み"},
    {L"分页缓冲池", L"分頁集區", L"Paged pool", L"ページ プール"},
    {L"非分页缓冲池", L"非分頁集區", L"Non-paged pool", L"非ページ プール"},
    {L"速度:", L"速度:", L"Speed:", L"速度:"},
    {L"已使用的插槽:", L"已使用的插槽:", L"Slots used:", L"使用スロット:"},
    {L"外形规格:", L"外型規格:", L"Form factor:", L"フォーム ファクター:"},
    {L"为硬件保留的内存:", L"硬體保留記憶體:", L"Hardware reserved:", L"ハードウェア予約:"},
    {L"已安装物理内存:", L"已安裝記憶體:", L"Installed RAM:", L"実装 RAM:"},
    {L"内存分页大小:", L"分頁大小:", L"Page size:", L"ページ サイズ:"},
    {L"活动时间", L"活動時間", L"Active time", L"アクティブな時間"},
    {L"平均响应时间", L"平均回應時間", L"Average response time", L"平均応答時間"},
    {L"磁盘传输速率 (实线: 读取 · 虚线: 写入)", L"磁碟傳輸速率 (實線: 讀取 · 虛線: 寫入)", L"Disk transfer rate (Solid: Read · Dashed: Write)", L"ディスク転送速度 (実線: 読み取り · 破線: 書き込み)"},
    {L"读取速度", L"讀取速度", L"Read speed", L"読み取り速度"},
    {L"写入速度", L"寫入速度", L"Write speed", L"書き込み速度"},
    {L"合计实时吞吐", L"合計吞吐量", L"Total throughput", L"合計スループット"},
    {L"接收", L"接收", L"Receive", L"受信"},
    {L"发送", L"傳送", L"Send", L"送信"},
    {L"专用 GPU 内存", L"專用 GPU 記憶體", L"Dedicated GPU memory", L"専用 GPU メモリ"},
    {L"共享 GPU 内存", L"共用 GPU 記憶體", L"Shared GPU memory", L"共有 GPU メモリ"},
    {L"驱动程序版本:", L"驅動程式版本:", L"Driver version:", L"ドライバー バージョン:"},
    {L"驱动程序日期:", L"驅動程式日期:", L"Driver date:", L"ドライバー日付:"},
    {L"DirectX 版本:", L"DirectX 版本:", L"DirectX version:", L"DirectX バージョン:"},
    {L"物理位置:", L"實體位置:", L"Physical location:", L"物理的な場所:"},
    {L"显存架构:", L"記憶體架構:", L"Memory arch:", L"メモリ構成:"},
    {L"性能 · 概览摘要", L"效能 · 概覽摘要", L"Performance · Summary", L"パフォーマンス · 概要"},
    {L"性能 · 图形摘要", L"效能 · 圖形摘要", L"Performance · Graph", L"パフォーマンス · グラフ"},
    {L"图表", L"圖表", L"Graph", L"グラフ"},
    {L"概览", L"概覽", L"Overview", L"概要"},
    {L"完整视图", L"完整檢視", L"Full view", L"通常表示"},
    {L"60 秒", L"60 秒", L"60 seconds", L"60 秒"},

    // App History
    {L"删除使用历史记录", L"刪除使用歷程記錄", L"Delete usage history", L"使用履歴の削除"},
    {L"应用名称", L"應用程式名稱", L"App name", L"アプリ名"},
    {L"CPU 时间", L"CPU 時間", L"CPU time", L"CPU 時間"},
    {L"累计磁盘读取", L"累計磁碟讀取", L"Disk read", L"ディスク読み取り"},
    {L"累计磁盘写入", L"累計磁碟寫入", L"Disk write", L"ディスク書き込み"},
    {L"峰值工作集", L"尖峰工作集", L"Peak memory", L"ピーク メモリ"},
    {L"实例数", L"執行個體", L"Instances", L"インスタンス"},

    // Startup
    {L"启用 / 禁用", L"啟用 / 停用", L"Enable / Disable", L"有効 / 無効"},
    {L"禁用选中项", L"停用選取項", L"Disable", L"無効にする"},
    {L"启用选中项", L"啟用選取項", L"Enable", L"有効にする"},
    {L"重新扫描", L"重新掃描", L"Refresh", L"再スキャン"},
    {L"可执行文件", L"執行檔", L"Executable", L"実行ファイル"},
    {L"作用域", L"範圍", L"Scope", L"スコープ"},
    {L"启动命令行", L"啟動命令列", L"Command line", L"コマンド ライン"},
    {L"已启用", L"已啟用", L"Enabled", L"有効"},
    {L"已禁用", L"已停用", L"Disabled", L"無効"},

    // Users
    {L"用户", L"使用者", L"User", L"ユーザー"},
    {L"会话 ID", L"工作階段 ID", L"Session ID", L"セッション ID"},
    {L"进程数", L"處理程序數", L"Processes", L"プロセス数"},
    {L"活动中", L"使用中", L"Active", L"アクティブ"},
    {L"已断开", L"已中斷連線", L"Disconnected", L"切断"},

    // Details
    {L"结束进程树", L"結束處理程序樹", L"End tree", L"ツリー終了"},
    {L"设置相关性", L"設定親和性", L"Set affinity", L"関係の設定"},
    {L"映像名称", L"映像名稱", L"Image name", L"イメージ名"},
    {L"用户名", L"使用者名稱", L"User name", L"ユーザー名"},
    {L"专用工作集", L"專用工作集", L"Private WS", L"専用 WS"},
    {L"提交大小", L"認可大小", L"Commit size", L"コミット"},
    {L"优先级", L"優先順序", L"Priority", L"優先度"},
    {L"描述 / 路径", L"描述 / 路徑", L"Description / Path", L"説明 / パス"},

    // Services
    {L"打开服务 MMC", L"開啟服務 MMC", L"Open Services", L"サービス管理"},
    {L"刷新", L"重新整理", L"Refresh", L"更新"},
    {L"启动", L"啟動", L"Start", L"開始"},
    {L"停止", L"停止", L"Stop", L"停止"},
    {L"服务名", L"服務名稱", L"Service ID", L"サービス名"},
    {L"类型", L"類型", L"Type", L"種類"},
    {L"正在运行", L"執行中", L"Running", L"実行中"},
    {L"已停止", L"已停止", L"Stopped", L"停止"},

    // Settings (Redesigned concise copy matching user's exact specification)
    {L"开", L"開", L"On", L"オン"},
    {L"关", L"關", L"Off", L"オフ"},
    {L"常规", L"一般", L"General", L"全般"},
    {L"外观与窗口", L"外觀與視窗", L"Appearance & window", L"外観とウィンドウ"},
    {L"性能与监控", L"效能與監控", L"Performance & monitoring", L"パフォーマンスと監視"},
    {L"键盘快捷键", L"鍵盤快速鍵", L"Keyboard shortcuts", L"キーボード ショートカット"},
    {L"系统工具", L"系統工具", L"System tools", L"システム ツール"},
    {L"管理员权限", L"系統管理員權限", L"Administrator privileges", L"管理者権限"},

    {L"设为默认任务管理器", L"設為預設工作管理員", L"Set as default Task Manager", L"既定のタスク マネージャーに設定"},
    {L"使用此应用替代 Windows 任务管理器，关闭后恢复系统默认设置。", L"使用此應用程式取代 Windows 工作管理員，關閉後還原系統預設。", L"Replace Windows Task Manager with this app. Turn off to restore default.", L"このアプリで Windows タスク マネージャーを置き換えます。オフで復元します。"},
    {L"显示语言", L"顯示語言", L"Display language", L"表示言語"},
    {L"选择应用使用的显示语言。", L"選擇應用程式使用的顯示語言。", L"Choose the display language used by the app.", L"アプリで使用する表示言語を選択します。"},
    {L"跟随系统", L"跟隨系統", L"System default", L"システムに従う"},
    {L"默认展开进程分组", L"預設展開處理程序分組", L"Expand process groups by default", L"既定でプロセス グループを展開"},
    {L"在进程列表中默认展开同进程及其子进程分组，关闭则默认折叠。", L"在處理程序清單中預設展開同處理程序與子處理程序分組，關閉則預設折疊。", L"Expand grouped processes and child tasks by default; turn off to collapse.", L"プロセス一覧で子プロセスを含むグループを既定で展開します。"},

    {L"应用主题", L"應用程式主題", L"App theme", L"アプリ テーマ"},
    {L"自定义应用的界面外观。", L"自訂應用程式的介面外觀。", L"Customize the visual appearance of the app.", L"アプリの外観テーマを選択します。"},
    {L"默认起始页", L"預設起始頁", L"Default start page", L"既定の開始ページ"},
    {L"设置启动任务管理器时默认打开的页面。", L"設定啟動工作管理員時預設開啟的頁面。", L"Choose which page opens by default when starting Task Manager.", L"タスク マネージャー起動時に最初に開くページを選択します。"},
    {L"界面动画", L"介面動畫", L"Interface animations", L"UI アニメーション"},
    {L"在页面切换和侧栏展开、收起时使用平滑过渡效果。", L"在頁面切換和側欄展開、收起時使用平滑過渡效果。", L"Use smooth transitions when switching pages and toggling the sidebar.", L"ページ切り替えやサイドバー開閉時に滑らかなアニメーションを使用します。"},
    {L"性能图表平滑滚动", L"效能圖表平滑捲動", L"Smooth performance graphs", L"パフォーマンス グラフの平滑スクロール"},
    {L"按屏幕刷新率匀速滚动性能曲线（当前：GPU 硬件加速绘制，无 GPU 时自动回退 CPU）。", L"依螢幕更新率勻速捲動效能曲線（目前：GPU 硬體加速繪製，無 GPU 時自動回退 CPU）。", L"Scroll performance charts smoothly at display refresh rate (active: GPU hardware acceleration, auto-falls back to CPU).", L"画面リフレッシュレートに合わせてグラフを一定速度で滑らかに更新します（現在: GPU ハードウェア描画、非対応時は CPU へ自動切替）。"},
    {L"按屏幕刷新率匀速滚动性能曲线（当前：CPU 兼容模式绘制，检测到可用 GPU 时自动启用硬件加速）。", L"依螢幕更新率勻速捲動效能曲線（目前：CPU 相容模式繪製，偵測到可用 GPU 時自動啟用硬體加速）。", L"Scroll performance charts smoothly at display refresh rate (active: CPU compatibility renderer; auto-uses GPU when available).", L"画面リフレッシュレートに合わせてグラフを一定速度で滑らかに更新します（現在: CPU 互換描画、GPU 利用可能時は自動有効化）。"},
    {L"始终置顶", L"永遠在最上層", L"Always on top", L"常に手前に表示"},
    {L"使任务管理器窗口始终显示在其他普通窗口上方。", L"使工作管理員視窗始終顯示在其他一般視窗上方。", L"Keep the Task Manager window above other normal windows.", L"タスク マネージャーを他の通常ウィンドウより手前に固定します。"},
    {L"最小化到系统托盘", L"最小化到系統匣", L"Minimize to system tray", L"システム トレイに最小化"},
    {L"最小化时隐藏窗口，并在系统托盘中显示系统资源使用情况。", L"最小化時隱藏視窗，並在系統匣中顯示系統資源使用情況。", L"Hide the window when minimized and show resource usage in the system tray.", L"最小化時にウィンドウを隠し、トレイにシステム使用率を表示します。"},

    {L"数据刷新频率", L"資料更新頻率", L"Data update speed", L"データ更新頻度"},
    {L"设置系统性能数据和进程信息的刷新间隔。", L"設定系統效能資料和處理程序資訊的更新間隔。", L"Set how often performance data and process information refresh.", L"パフォーマンスとプロセス情報の更新間隔を設定します。"},
    {L"快速 (0.5 秒)", L"快速 (0.5 秒)", L"High (0.5s)", L"高 (0.5 秒)"},
    {L"标准 (1 秒)", L"標準 (1 秒)", L"Normal (1s)", L"通常 (1 秒)"},
    {L"缓慢 (2 秒)", L"緩慢 (2 秒)", L"Low (2s)", L"低 (2 秒)"},
    {L"暂停", L"暫停", L"Paused", L"一時停止"},

    {L"暂停或恢复刷新", L"暫停或恢復重新整理", L"Pause or resume refresh", L"更新の一時停止 / 再開"},
    {L"立即刷新", L"立即重新整理", L"Refresh now", L"今すぐ更新"},
    {L"展开或收起侧栏", L"展開或收起側欄", L"Expand or collapse sidebar", L"サイドバーの開閉"},
    {L"切换概览视图", L"切換概覽檢視", L"Toggle overview summary", L"概要ビューの切り替え"},
    {L"切换图形视图", L"切換圖形檢視", L"Toggle graph summary", L"グラフ ビューの切り替え"},
    {L"启用或关闭界面动画", L"啟用或關閉介面動畫", L"Toggle interface animations", L"アニメーションの切り替え"},
    {L"按下按键... (Esc 取消)", L"按下按鍵... (Esc 取消)", L"Press key... (Esc cancel)", L"キーを押下... (Esc で取消)"},
    {L"恢复默认", L"還原預設", L"Reset defaults", L"既定に戻す"},

    {L"访问 Windows 系统管理工具与维护功能。", L"存取 Windows 系統管理工具與維護功能。", L"Access Windows system management and maintenance utilities.", L"Windows のシステム管理ツールとメンテナンス機能を開きます。"},
    {L"资源监视器", L"資源監視器", L"Resource Monitor", L"リソース モニター"},
    {L"服务管理", L"服務管理", L"Services", L"サービス管理"},
    {L"释放闲置内存", L"釋放閒置記憶體", L"Release idle memory", L"待機メモリを解放"},

    {L"以管理员身份运行可访问需要提升权限的系统管理功能。", L"以系統管理員身分執行可存取需要提升權限的系統管理功能。", L"Run as administrator to access elevated system management features.", L"管理者として実行すると昇格が必要なシステム管理機能にアクセスできます。"},
    {L"当前状态：", L"目前狀態：", L"Current status: ", L"現在の状態: "},
    {L"已获得管理员权限", L"已取得系統管理員權限", L"Administrator privileges granted", L"管理者権限で実行中"},
    {L"标准用户权限", L"標準使用者權限", L"Standard user", L"標準ユーザー"},
    {L"以管理员身份重启", L"以系統管理員身分重啟", L"Restart as administrator", L"管理者として再起動"},
    {L"管理员", L"管理員", L"Admin", L"管理者"},

    // Startup / Services / Details semantic labels
    {L"当前用户", L"目前使用者", L"Current user", L"現在のユーザー"},
    {L"所有用户", L"所有使用者", L"All users", L"すべてのユーザー"},
    {L"共享进程", L"共用處理程序", L"Shared process", L"共有プロセス"},
    {L"独立进程", L"獨立處理程序", L"Own process", L"独立プロセス"},
    {L"已暂停", L"已暫停", L"Paused", L"一時停止"},
    {L"正在启动", L"正在啟動", L"Starting", L"開始中"},
    {L"正在停止", L"正在停止", L"Stopping", L"停止中"},
    {L"未知", L"未知", L"Unknown", L"不明"},
    {L"受保护", L"受保護", L"Protected", L"保護済み"},
    {L"受保护系统进程", L"受保護系統處理程序", L"Protected system process", L"保護されたシステム プロセス"},

    // Performance cards & detail panes
    {L"物理内存", L"實體記憶體", L"Physical memory", L"物理メモリ"},
    {L"收", L"收", L"R:", L"受"},
    {L"发", L"傳", L"S:", L"送"},
    {L"显存", L"顯存", L"VRAM", L"VRAM"},
    {L"% 利用率 (实线: 总计 · 虚线: 内核时间)", L"% 使用率 (實線: 總計 · 虛線: 核心時間)", L"% Utilization (Solid: Total · Dashed: Kernel)", L"% 使用率 (実線: 合計 · 破線: カーネル)"},
    {L"L1 缓存:", L"L1 快取:", L"L1 cache:", L"L1 キャッシュ:"},
    {L"L2 缓存:", L"L2 快取:", L"L2 cache:", L"L2 キャッシュ:"},
    {L"L3 缓存:", L"L3 快取:", L"L3 cache:", L"L3 キャッシュ:"},
    {L"内存使用量", L"記憶體使用量", L"Memory usage", L"メモリ使用量"},
    {L"内存组合 (使用中 · 系统缓存 · 可用)", L"記憶體組合 (使用中 · 系統快取 · 可用)", L"Memory composition (In use · Cached · Available)", L"メモリ構成 (使用中 · キャッシュ · 利用可能)"},
    {L"卷", L"磁碟區", L"Volumes", L"ボリューム"},
    {L"%u 个卷", L"%u 個磁碟區", L"%u volumes", L"%u ボリューム"},
    {L"吞吐量 (实线: 接收 · 虚线: 发送)", L"輸送量 (實線: 接收 · 虛線: 傳送)", L"Throughput (Solid: Receive · Dashed: Send)", L"スループット (実線: 受信 · 破線: 送信)"},
    {L"适配器名称:", L"介面卡名稱:", L"Adapter name:", L"アダプター名:"},
    {L"连接类型:", L"連線類型:", L"Connection type:", L"接続の種類:"},
    {L"链路速度:", L"連結速度:", L"Link speed:", L"リンク速度:"},
    {L"IPv4 地址:", L"IPv4 位址:", L"IPv4 address:", L"IPv4 アドレス:"},
    {L"IPv6 地址:", L"IPv6 位址:", L"IPv6 address:", L"IPv6 アドレス:"},
    {L"累计接收 / 发送:", L"累計接收 / 傳送:", L"Total recv / send:", L"累計受信 / 送信:"},
    {L"未检测到硬件 GPU", L"未偵測到硬體 GPU", L"No hardware GPU detected", L"ハードウェア GPU が検出されません"},
    {L"专用 GPU 内存使用情况", L"專用 GPU 記憶體使用情況", L"Dedicated GPU memory usage", L"専用 GPU メモリ使用量"},
    {L"共享 GPU 内存使用情况", L"共用 GPU 記憶體使用情況", L"Shared GPU memory usage", L"共有 GPU メモリ使用量"},
    {L"PCI 总线 0", L"PCI 匯流排 0", L"PCI bus 0", L"PCI バス 0"},
    {L"独立显存", L"獨立顯存", L"Dedicated VRAM", L"専用 VRAM"},
    {L"统一共享显存 (UMA)", L"統一共用記憶體 (UMA)", L"Unified Shared (UMA)", L"ユニファイド共有 (UMA)"},
    {L"未检测到硬件 NPU", L"未偵測到硬體 NPU", L"No hardware NPU detected", L"ハードウェア NPU が検出されません"},
    {L"Compute / AI 推理利用率", L"Compute / AI 推論使用率", L"Compute / AI inference utilization", L"Compute / AI 推論使用率"},
    {L"共享 NPU 内存使用情况", L"共用 NPU 記憶體使用情況", L"Shared NPU memory usage", L"共有 NPU メモリ使用量"},
    {L"板载芯片", L"板載晶片", L"On-board", L"オンボード"},
    {L"内存模块", L"記憶體模組", L"Memory module", L"メモリ モジュール"},
    {L"SSD / 本地磁盘", L"SSD / 本機磁碟", L"SSD / Local disk", L"SSD / ローカル ディスク"},
    {L"本地固定磁盘", L"本機固定磁碟", L"Local fixed disk", L"ローカル固定ディスク"},
    {L"无活动硬件网卡", L"無使用中硬體網卡", L"No active network adapter", L"アクティブなネットワーク アダプターなし"},

    // Menus, Tray, Details Info Bar
    {L"打开任务管理器", L"開啟工作管理員", L"Open Task Manager", L"タスク マネージャーを開く"},
    {L"退出", L"結束", L"Exit", L"終了"},
    {L"任务管理器 — CPU %.0f%% | 内存 %.0f%% | GPU %.0f%%", L"工作管理員 — CPU %.0f%% | 記憶體 %.0f%% | GPU %.0f%%", L"Task Manager — CPU %.0f%% | Memory %.0f%% | GPU %.0f%%", L"タスク マネージャー — CPU %.0f%% | メモリ %.0f%% | GPU %.0f%%"},
    {L"等待 GPU 计数器初始化...", L"等待 GPU 計數器初始化...", L"Waiting for GPU counters...", L"GPU カウンター初期化待機中..."},
    {L"资源值", L"資源值", L"Resource values", L"リソース値"},
    {L"内存", L"記憶體", L"Memory", L"メモリ"},
    {L"磁盘", L"磁碟", L"Disk", L"ディスク"},
    {L"网络", L"網路", L"Network", L"ネットワーク"},
    {L"百分比 (%)", L"百分比 (%)", L"Percents (%)", L"パーセント (%)"},
    {L"值 (MB / GB)", L"值 (MB / GB)", L"Values (MB / GB)", L"値 (MB / GB)"},
    {L"值 (MB/s)", L"值 (MB/s)", L"Values (MB/s)", L"値 (MB/s)"},
    {L"值 (Mbps)", L"值 (Mbps)", L"Values (Mbps)", L"値 (Mbps)"},
    {L"重置默认列宽、顺序与显示", L"重設預設欄寬、順序與顯示", L"Reset columns to default", L"列を既定にリセット"},
    {L"概览摘要视图（全部硬件卡片）", L"概覽摘要檢視（全部硬體卡片）", L"Summary view (all hardware cards)", L"概要ビュー (すべてのハードウェア)"},
    {L"图形摘要视图（仅当前硬件图表）", L"圖形摘要檢視（僅目前硬體圖表）", L"Graph summary view (current chart only)", L"グラフ概要ビュー (現在のグラフのみ)"},
    {L"退出摘要视图", L"離開摘要檢視", L"Exit summary view", L"概要ビューを終了"},
    {L"将图形更改为：逻辑处理器", L"將圖形變更為：邏輯處理器", L"Change graph to: Logical processors", L"グラフの変更: 論理プロセッサ"},
    {L"复制硬件状态摘要", L"複製硬體狀態摘要", L"Copy hardware summary", L"ハードウェア概要をコピー"},
    {L"PID %u  |  发布者: %s  |  描述: %s  |  优先级: %s  |  路径: %s", L"PID %u  |  發行者: %s  |  描述: %s  |  優先順序: %s  |  路徑: %s", L"PID %u  |  Publisher: %s  |  Description: %s  |  Priority: %s  |  Path: %s", L"PID %u  |  発行元: %s  |  説明: %s  |  優先度: %s  |  パス: %s"},

    // Dialogs
    {L"处理器相关性 — %ls", L"處理器親和性 — %ls", L"Processor affinity — %ls", L"プロセッサの関係 — %ls"},
    {L"选择允许该进程在哪些逻辑处理器上运行：", L"選擇允許此處理程序在哪些邏輯處理器上執行：", L"Select which processors this process may run on:", L"このプロセスを実行できる論理プロセッサを選択:"},
    {L"<所有处理器>", L"<所有處理器>", L"<All processors>", L"<すべてのプロセッサ>"},
    {L"确定", L"確定", L"OK", L"OK"},
    {L"取消", L"取消", L"Cancel", L"キャンセル"},
    {L"进程必须至少关联一个逻辑处理器。", L"處理程序必須至少關聯一個邏輯處理器。", L"A process must be associated with at least one processor.", L"プロセスには少なくとも 1 つのプロセッサが必要です。"},
    {L"新建任务", L"建立新工作", L"Create new task", L"新しいタスクの作成"},
    {L"请键入程序、文件夹、文档或 Internet 资源的名称，Windows 将为您打开它。", L"請輸入程式、資料夾、文件或網際網路資源的名稱，Windows 將為您開啟。", L"Type the name of a program, folder, document, or Internet resource, and Windows will open it for you.", L"プログラム、フォルダー、ドキュメント、またはインターネット リソースの名前を入力してください。"},

    // Toasts & UI feedback
    {L"已重置列宽、顺序与默认列显示", L"已重設欄寬、順序與預設欄顯示", L"Columns reset to default", L"列の幅・順序・表示をリセットしました"},
    {L"该服务当前未关联运行中的进程", L"此服務目前未關聯執行中的處理程序", L"This service has no running process", L"このサービスには実行中のプロセスがありません"},
    {L"已重置应用使用历史记录基线", L"已重設應用程式使用歷程記錄基準", L"App history baseline reset", L"アプリの履歴の基準をリセットしました"},
    {L"已开启：始终置顶", L"已開啟：永遠在最上層", L"Always on top: On", L"常に手前に表示: オン"},
    {L"已关闭：始终置顶", L"已關閉：永遠在最上層", L"Always on top: Off", L"常に手前に表示: オフ"},
    {L"已开启：最小化时隐藏到托盘", L"已開啟：最小化至系統匣", L"Minimize to tray: On", L"トレイに最小化: オン"},
    {L"已关闭：最小化到托盘", L"已關閉：最小化至系統匣", L"Minimize to tray: Off", L"トレイに最小化: オフ"},
    {L"已更新默认起始页（下次打开生效）", L"已更新預設起始頁（下次開啟生效）", L"Default start page saved (applies on next launch)", L"既定の開始ページを保存しました（次回起動時に反映）"},
    {L"实时更新已暂停", L"即時更新已暫停", L"Updates paused", L"更新を一時停止しました"},
    {L"已恢复实时更新", L"已恢復即時更新", L"Updates resumed", L"更新を再開しました"},
    {L"更新间隔已设为 %d ms", L"更新間隔已設為 %d ms", L"Update interval set to %d ms", L"更新間隔を %d ms に設定しました"},
    {L"已释放任务管理器冷内存工作集", L"已釋放工作管理員閒置記憶體", L"Released idle working set memory", L"待機メモリを解放しました"},
    {L"已复制硬件状态摘要到剪贴板", L"已複製硬體狀態摘要到剪貼簿", L"Hardware summary copied to clipboard", L"ハードウェア概要をクリップボードにコピーしました"},
    {L"请先选中一个服务", L"請先選取一個服務", L"Select a service first", L"先にサービスを選択してください"},
    {L"请先选中一个进程", L"請先選取一個處理程序", L"Select a process first", L"先にプロセスを選択してください"},
    {L"已复制 PID %u", L"已複製 PID %u", L"Copied PID %u", L"PID %u をコピーしました"},
    {L"已恢复实时更新", L"已恢復即時更新", L"Live updates resumed", L"リアルタイム更新を再開しました"},
    {L"界面动画：开", L"介面動畫：開", L"Animations: ON", L"アニメーション: オン"},
    {L"界面动画：关", L"介面動畫：關", L"Animations: OFF", L"アニメーション: オフ"},

    // Operation errors & status messages (process_ops / system_info)
    {L"%s：拒绝访问（请以管理员身份运行）。", L"%s：拒絕存取（請以系統管理員身分執行）。", L"%s: Access denied (run as administrator).", L"%s: アクセスが拒否されました（管理者として実行してください）。"},
    {L"%s：目标进程已退出。", L"%s：目標處理程序已結束。", L"%s: Target process has exited.", L"%s: 対象プロセスは既に終了しています。"},
    {L"%s（错误码 %lu）。", L"%s（錯誤碼 %lu）。", L"%s (error %lu).", L"%s（エラー %lu）。"},
    {L"受保护的 Windows 内核进程无法结束。", L"受保護的 Windows 核心處理程序無法結束。", L"Protected Windows kernel process cannot be terminated.", L"保護された Windows カーネル プロセスは終了できません。"},
    {L"已阻止结束 HyperTask 自身进程。", L"已阻止結束 HyperTask 自身處理程序。", L"Blocked terminating HyperTask itself.", L"HyperTask 自身の終了をブロックしました。"},
    {L"无法打开进程", L"無法開啟處理程序", L"Unable to open process", L"プロセスを開けません"},
    {L"结束进程失败", L"結束處理程序失敗", L"Failed to terminate process", L"プロセスの終了に失敗しました"},
    {L"已结束进程 PID %u", L"已結束處理程序 PID %u", L"Terminated process PID %u", L"プロセス PID %u を終了しました"},
    {L"结束进程树失败", L"結束處理程序樹失敗", L"Failed to terminate process tree", L"プロセス ツリーの終了に失敗しました"},
    {L"已结束进程树中共 %u 个进程", L"已結束處理程序樹中共 %u 個處理程序", L"Terminated %u processes in tree", L"プロセス ツリー内の %u 個のプロセスを終了しました"},
    {L"（%u 个受保护）", L"（%u 個受保護）", L" (%u protected)", L"（%u 個は保護）"},
    {L"无法结束 Windows 资源管理器", L"無法結束 Windows 檔案總管", L"Unable to stop Windows Explorer", L"エクスプローラーを停止できません"},
    {L"结束 Windows 资源管理器失败", L"結束 Windows 檔案總管失敗", L"Failed to stop Windows Explorer", L"エクスプローラーの停止に失敗しました"},
    {L"重启 Windows 资源管理器失败", L"重新啟動 Windows 檔案總管失敗", L"Failed to restart Windows Explorer", L"エクスプローラーの再起動に失敗しました"},
    {L"已重新启动 Windows 资源管理器 (explorer.exe)", L"已重新啟動 Windows 檔案總管 (explorer.exe)", L"Restarted Windows Explorer (explorer.exe)", L"エクスプローラー (explorer.exe) を再起動しました"},
    {L"无法挂起受保护进程或自身。", L"無法暫停受保護處理程序或自身。", L"Cannot suspend protected process or self.", L"保護されたプロセスまたは自身は中断できません。"},
    {L"NtSuspendProcess 不可用。", L"NtSuspendProcess 無法使用。", L"NtSuspendProcess is unavailable.", L"NtSuspendProcess は利用できません。"},
    {L"无法挂起进程", L"無法暫停處理程序", L"Unable to suspend process", L"プロセスを中断できません"},
    {L"挂起进程失败。", L"暫停處理程序失敗。", L"Failed to suspend process.", L"プロセスの中断に失敗しました。"},
    {L"已挂起进程 PID %u", L"已暫停處理程序 PID %u", L"Suspended process PID %u", L"プロセス PID %u を中断しました"},
    {L"无法操作内核进程。", L"無法操作核心處理程序。", L"Cannot operate on kernel process.", L"カーネル プロセスは操作できません。"},
    {L"NtResumeProcess 不可用。", L"NtResumeProcess 無法使用。", L"NtResumeProcess is unavailable.", L"NtResumeProcess は利用できません。"},
    {L"无法恢复进程", L"無法繼續處理程序", L"Unable to resume process", L"プロセスを再開できません"},
    {L"恢复进程失败。", L"繼續處理程序失敗。", L"Failed to resume process.", L"プロセスの再開に失敗しました。"},
    {L"已恢复进程 PID %u", L"已繼續處理程序 PID %u", L"Resumed process PID %u", L"プロセス PID %u を再開しました"},
    {L"无法修改内核进程优先级。", L"無法修改核心處理程序優先順序。", L"Cannot change kernel process priority.", L"カーネル プロセスの優先度は変更できません。"},
    {L"无法设置优先级", L"無法設定優先順序", L"Unable to set priority", L"優先度を設定できません"},
    {L"设置优先级失败", L"設定優先順序失敗", L"Failed to set priority", L"優先度の設定に失敗しました"},
    {L"已将 PID %u 优先级设为：%s", L"已將 PID %u 優先順序設為：%s", L"Set PID %u priority to: %s", L"PID %u の優先度を変更: %s"},
    {L"无法对该进程切换效率模式。", L"無法對該處理程序切換效率模式。", L"Cannot toggle Efficiency mode for this process.", L"このプロセスでは効率モードを切り替えられません。"},
    {L"无法切换效率模式", L"無法切換效率模式", L"Unable to toggle Efficiency mode", L"効率モードを切り替えられません"},
    {L"效率模式设置失败", L"效率模式設定失敗", L"Failed to set Efficiency mode", L"効率モードの設定に失敗しました"},
    {L"已为 PID %u 启用效率模式 (EcoQoS)", L"已為 PID %u 啟用效率模式 (EcoQoS)", L"Enabled Efficiency mode (EcoQoS) for PID %u", L"PID %u の効率モード (EcoQoS) を有効化"},
    {L"已关闭 PID %u 的效率模式", L"已關閉 PID %u 的效率模式", L"Disabled Efficiency mode for PID %u", L"PID %u の効率モードを無効化"},
    {L"无效的进程或处理器掩码。", L"無效的處理程序或處理器遮罩。", L"Invalid process or processor mask.", L"無効なプロセスまたはプロセッサ マスクです。"},
    {L"无法修改相关性", L"無法修改親和性", L"Unable to change affinity", L"関係を設定できません"},
    {L"设置处理器相关性失败", L"設定處理器親和性失敗", L"Failed to set processor affinity", L"プロセッサの関係の設定に失敗しました"},
    {L"已更新 PID %u 的 CPU 相关性", L"已更新 PID %u 的 CPU 親和性", L"Updated CPU affinity for PID %u", L"PID %u の CPU 関係を更新しました"},
    {L"无法读取该进程的处理器相关性（受保护进程需管理员权限）。", L"無法讀取該處理程序的處理器親和性（受保護處理程序需系統管理員權限）。", L"Unable to read processor affinity (protected processes require admin).", L"プロセッサの関係を読み取れません（保護プロセスには管理者権限が必要）。"},
    {L"无法创建相关性设置窗口。", L"無法建立親和性設定視窗。", L"Unable to create affinity dialog.", L"関係の設定ダイアログを作成できません。"},
    {L"已取消相关性修改", L"已取消親和性修改", L"Affinity change cancelled", L"関係の変更をキャンセルしました"},
    {L"无法查询映像路径", L"無法查詢映像路徑", L"Unable to query image path", L"イメージ パスを取得できません"},
    {L"无法获取映像路径", L"無法取得映像路徑", L"Unable to get image path", L"イメージ パスを取得できません"},
    {L"打开资源管理器失败。", L"開啟檔案總管失敗。", L"Failed to open Explorer.", L"エクスプローラーの起動に失敗しました。"},
    {L"已打开文件所在位置 (PID %u)", L"已開啟檔案位置 (PID %u)", L"Opened file location (PID %u)", L"ファイルの場所を開きました (PID %u)"},
    {L"无法查询进程文件属性", L"無法查詢處理程序檔案內容", L"Unable to query process file properties", L"ファイルのプロパティを取得できません"},
    {L"映像路径不可用", L"映像路徑無法使用", L"Image path unavailable", L"イメージ パスは利用できません"},
    {L"打开文件属性对话框失败。", L"開啟檔案內容對話方塊失敗。", L"Failed to open file properties dialog.", L"プロパティ ダイアログを開けません。"},
    {L"已打开属性窗口", L"已開啟內容視窗", L"Opened properties window", L"プロパティ ウィンドウを開きました"},
    {L"无效进程名。", L"無效的處理程序名稱。", L"Invalid process name.", L"無効なプロセス名です。"},
    {L"已在浏览器中搜索：%s", L"已在瀏覽器中搜尋：%s", L"Searched online for: %s", L"ブラウザーで検索: %s"},
    {L"无法获取当前可执行文件路径。", L"無法取得目前執行檔路徑。", L"Unable to get current executable path.", L"実行ファイルのパスを取得できません。"},
    {L"写入系统替换注册表需要管理员权限。", L"寫入系統取代登錄需要系統管理員權限。", L"Administrator privileges are required to replace Task Manager.", L"置き換え設定には管理者権限が必要です。"},
    {L"设置 IFEO Debugger 失败。", L"設定 IFEO Debugger 失敗。", L"Failed to set IFEO Debugger.", L"IFEO Debugger の設定に失敗しました。"},
    {L"已替换系统任务管理器（Ctrl+Shift+Esc / 任务栏 / taskmgr 均已接管）", L"已取代系統工作管理員（Ctrl+Shift+Esc / 工作列 / taskmgr 均已接管）", L"Replaced Windows Task Manager (Ctrl+Shift+Esc / Taskbar / taskmgr)", L"Windows タスク マネージャーを置き換えました"},
    {L"已还原为 Windows 默认任务管理器", L"已還原為 Windows 預設工作管理員", L"Restored default Windows Task Manager", L"既定の Windows タスク マネージャーに戻しました"},
    {L"还原系统任务管理器需要管理员权限。", L"還原系統工作管理員需要系統管理員權限。", L"Administrator privileges are required to restore Task Manager.", L"復元には管理者権限が必要です。"},
    {L"无法定位可执行文件。", L"無法定位執行檔。", L"Unable to locate executable.", L"実行ファイルが見つかりません。"},
    {L"用户已取消 UAC 管理员授权。", L"使用者已取消 UAC 系統管理員授權。", L"UAC elevation was cancelled.", L"UAC 昇格がキャンセルされました。"},
    {L"请求管理员权限失败。", L"要求系統管理員權限失敗。", L"Failed to request administrator privileges.", L"管理者権限の要求に失敗しました。"},
    {L"已通过管理员授权替换系统任务管理器", L"已透過系統管理員授權取代系統工作管理員", L"Replaced Windows Task Manager with admin privileges", L"管理者権限でタスク マネージャーを置き換えました"},
    {L"修改系统任务管理器替换状态失败。", L"修改系統工作管理員取代狀態失敗。", L"Failed to change Task Manager replacement state.", L"置き換え状態の変更に失敗しました。"},
    {L"取消或无法以管理员身份重启。", L"取消或無法以系統管理員身分重啟。", L"Cancelled or unable to restart as administrator.", L"管理者としての再起動をキャンセルまたは失敗しました。"},
    {L"正在以管理员身份重启...", L"正在以系統管理員身分重啟...", L"Restarting as administrator...", L"管理者として再起動中..."},
    {L"修改系统级启动项需要管理员权限。", L"修改系統層級啟動項需要系統管理員權限。", L"Administrator privileges are required for all-user startup apps.", L"全ユーザーのスタートアップ変更には管理者権限が必要です。"},
    {L"写入启动项状态失败。", L"寫入啟動項狀態失敗。", L"Failed to update startup item state.", L"スタートアップ状態の書き込みに失敗しました。"},
    {L"已启用启动项：%s", L"已啟用啟動項：%s", L"Enabled startup app: %s", L"スタートアップを有効化: %s"},
    {L"已禁用启动项：%s", L"已停用啟動項：%s", L"Disabled startup app: %s", L"スタートアップを無効化: %s"},
    {L"无法打开服务控制管理器。", L"無法開啟服務控制管理員。", L"Unable to open Service Control Manager.", L"サービス コントロール マネージャーを開けません。"},
    {L"控制服务需要管理员权限。", L"控制服務需要系統管理員權限。", L"Administrator privileges are required to control services.", L"サービス操作には管理者権限が必要です。"},
    {L"无法打开目标服务。", L"無法開啟目標服務。", L"Unable to open target service.", L"対象サービスを開けません。"},
    {L"拒绝访问（需要管理员权限）。", L"拒絕存取（需要系統管理員權限）。", L"Access denied (administrator privileges required).", L"アクセスが拒否されました（管理者権限が必要）。"},
    {L"服务操作失败（错误码 %lu）。", L"服務操作失敗（錯誤碼 %lu）。", L"Service operation failed (error %lu).", L"サービス操作に失敗しました（エラー %lu）。"},
    {L"已启动服务：%s", L"已啟動服務：%s", L"Started service: %s", L"サービスを開始: %s"},
    {L"已停止服务：%s", L"已停止服務：%s", L"Stopped service: %s", L"サービスを停止: %s"},
    {L"已重启服务：%s", L"已重新啟動服務：%s", L"Restarted service: %s", L"サービスを再起動: %s"},
};

static_assert(sizeof(kTable) / sizeof(kTable[0]) == static_cast<size_t>(S::Count),
              "kTable row count must match i18n::S::Count");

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

[[nodiscard]] inline const wchar_t* tr(Lang lang, S id) noexcept;

[[nodiscard]] inline const wchar_t* tr_active(S id) noexcept {
    return tr(active_lang(), id);
}

[[nodiscard]] inline std::string wide_to_utf8_str(const wchar_t* src) {
    if (!src || !src[0]) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, src, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, src, -1, out.data(), needed, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

[[nodiscard]] inline std::string tr_utf8(Lang lang, S id) {
    return wide_to_utf8_str(tr(lang, id));
}

[[nodiscard]] inline std::string tr_active_utf8(S id) {
    return tr_utf8(active_lang(), id);
}

[[nodiscard]] inline const char* priority_utf8(Lang lang, uint8_t idx) noexcept {
    static constexpr const char* kRows[6][4] = {
        {"低", "低", "Low", "低"},
        {"低于正常", "低於標準", "Below normal", "通常以下"},
        {"正常", "標準", "Normal", "通常"},
        {"高于正常", "高於標準", "Above normal", "通常以上"},
        {"高", "高", "High", "高"},
        {"实时", "即時", "Realtime", "リアルタイム"},
    };
    const size_t li = static_cast<size_t>(lang);
    if (idx >= 6 || li >= 4) return "—";
    return kRows[idx][li];
}

[[nodiscard]] inline const char* proc_status_utf8(Lang lang, uint8_t idx) noexcept {
    static constexpr const char* kRows[5][4] = {
        {"正在运行", "執行中", "Running", "実行中"},
        {"已挂起", "已暫停", "Suspended", "中断"},
        {"高占用", "高使用率", "High", "高負荷"},
        {"系统", "系統", "System", "システム"},
        {"效率模式", "效率模式", "Efficiency", "効率モード"},
    };
    const size_t li = static_cast<size_t>(lang);
    const size_t c = li < 4 ? li : 0;
    return (idx < 5) ? kRows[idx][c] : kRows[0][c];
}

[[nodiscard]] inline const char* svc_state_utf8(Lang lang, uint8_t idx) noexcept {
    static constexpr const char* kRows[6][4] = {
        {"正在运行", "執行中", "Running", "実行中"},
        {"已停止", "已停止", "Stopped", "停止"},
        {"已暂停", "已暫停", "Paused", "一時停止"},
        {"正在启动", "正在啟動", "Starting", "開始中"},
        {"正在停止", "正在停止", "Stopping", "停止中"},
        {"未知", "未知", "Unknown", "不明"},
    };
    const size_t li = static_cast<size_t>(lang);
    const size_t c = li < 4 ? li : 0;
    return (idx < 6) ? kRows[idx][c] : kRows[5][c];
}

[[nodiscard]] inline const wchar_t* tr(Lang lang, S id) noexcept {
    const size_t r = static_cast<size_t>(id);
    const size_t c = static_cast<size_t>(lang);
    if (r >= static_cast<size_t>(S::Count) || c >= static_cast<size_t>(Lang::Count)) return L"";
    return kTable[r][c];
}

// Canonical Windows 11 Task Manager localized process names (UTF-8) for core OS/kernel/PPL processes.
// Ensures exact consistency with Windows Task Manager across all 4 UI languages (e.g. dwm.exe -> 桌面窗口管理器).
[[nodiscard]] inline const char* system_process_friendly_name(Lang lang, std::string_view lower_exe) noexcept {
    struct Entry {
        const char* exe;
        const char* names[4]; // zh-CN, zh-TW, en-US, ja-JP
    };
    static constexpr Entry kProcNames[] = {
        {"dwm.exe", {"桌面窗口管理器", "桌面視窗管理員", "Desktop Window Manager", "デスクトップ ウィンドウ マネージャー"}},
        {"explorer.exe", {"Windows 资源管理器", "Windows 檔案總管", "Windows Explorer", "エクスプローラー"}},
        {"csrss.exe", {"客户端服务器运行时进程", "用戶端伺服器執行階段處理程序", "Client Server Runtime Process", "クライアント サーバー ランタイム プロセス"}},
        {"wininit.exe", {"Windows 启动应用程序", "Windows 啟動應用程式", "Windows Start-Up Application", "Windows スタートアップ アプリケーション"}},
        {"winlogon.exe", {"Windows 登录应用程序", "Windows 登入應用程式", "Windows Logon Application", "Windows ログオン アプリケーション"}},
        {"smss.exe", {"Windows 会话管理器", "Windows 工作階段管理員", "Windows Session Manager", "Windows セッション マネージャー"}},
        {"services.exe", {"服务和控制器应用", "服務與控制站應用程式", "Services and Controller app", "サービスとコントローラー アプリ"}},
        {"lsass.exe", {"本地安全机构进程", "本機安全性授權處理程序", "Local Security Authority Process", "ローカル セキュリティ機関プロセス"}},
        {"lsaiso.exe", {"Credential Guard 与 KeyGuard", "Credential Guard 與 KeyGuard", "Credential Guard & KeyGuard", "Credential Guard と KeyGuard"}},
        {"svchost.exe", {"服务主机", "服務主機", "Service Host", "サービス ホスト"}},
        {"sihost.exe", {"Shell 基础结构主机", "Shell 基礎結構主機", "Shell Infrastructure Host", "シェル インフラストラクチャ ホスト"}},
        {"taskhostw.exe", {"Windows 任务主机", "Windows 工作主機", "Host Process for Windows Tasks", "Windows タスクのホスト プロセス"}},
        {"runtimebroker.exe", {"运行时代理", "執行階段代理人", "Runtime Broker", "ランタイム ブローカー"}},
        {"fontdrvhost.exe", {"用户模式字体驱动程序主机", "使用者模式字型驅動程式主機", "Usermode Font Driver Host", "ユーザー モード フォント ドライバー ホスト"}},
        {"audiodg.exe", {"Windows 音频设备图形隔离", "Windows 音訊裝置圖形隔離", "Windows Audio Device Graph Isolation", "Windows オーディオ デバイス グラフ アイソレーション"}},
        {"conhost.exe", {"控制台窗口主机", "主控台視窗主機", "Console Window Host", "コンソール ウィンドウ ホスト"}},
        {"ctfmon.exe", {"CTF 加载程序", "CTF 載入器", "CTF Loader", "CTF ローダー"}},
        {"dllhost.exe", {"COM Surrogate", "COM Surrogate", "COM Surrogate", "COM Surrogate"}},
        {"dashost.exe", {"设备关联框架提供商主机", "裝置關聯架構提供者主機", "Device Association Framework Provider Host", "Device Association Framework Provider Host"}},
        {"spoolsv.exe", {"后台处理程序子系统应用", "多工緩衝處理器子系統應用程式", "Spooler SubSystem App", "スプーラー サブシステム アプリ"}},
        {"wudfhost.exe", {"Windows 驱动程序基础 - 用户模式框架主机", "Windows 驅動程式基礎 - 使用者模式主機", "Windows Driver Foundation - User-mode Host", "Windows Driver Foundation - ユーザー モード ホスト"}},
        {"wmiprvse.exe", {"WMI Provider Host", "WMI Provider Host", "WMI Provider Host", "WMI Provider Host"}},
        {"searchhost.exe", {"搜索", "搜尋", "Search", "検索"}},
        {"searchindexer.exe", {"Microsoft Windows 搜索索引器", "Microsoft Windows 搜尋索引子", "Microsoft Windows Search Indexer", "Microsoft Windows Search インデクサー"}},
        {"shellexperiencehost.exe", {"Windows Shell 体验主机", "Windows Shell 體驗主機", "Windows Shell Experience Host", "Windows シェル エクスペリエンス ホスト"}},
        {"startmenuexperiencehost.exe", {"开始", "開始", "Start", "スタート"}},
        {"textinputhost.exe", {"Windows 输入体验", "Windows 輸入體驗", "Windows Input Experience", "Windows 入力エクスペリエンス"}},
        {"applicationframehost.exe", {"应用程序框架主机", "應用程式架構主機", "Application Frame Host", "アプリケーション フレーム ホスト"}},
        {"systemsettings.exe", {"设置", "設定", "Settings", "設定"}},
        {"msmpeng.exe", {"Antimalware Service Executable", "Antimalware Service Executable", "Antimalware Service Executable", "Antimalware Service Executable"}},
        {"securityhealthservice.exe", {"Windows 安全中心服务", "Windows 安全性服務", "Windows Security Health Service", "Windows セキュリティ ヘルス サービス"}},
        {"securityhealthsystray.exe", {"Windows 安全中心通知图标", "Windows 安全性通知圖示", "Windows Security notification icon", "Windows セキュリティ通知アイコン"}},
        {"tiworker.exe", {"Windows 模块安装程序工作线程", "Windows 模組安裝程式背景工作", "Windows Modules Installer Worker", "Windows モジュール インストーラー ワーカー"}},
        {"trustedinstaller.exe", {"Windows 模块安装程序", "Windows 模組安裝程式", "Windows Modules Installer", "Windows モジュール インストーラー"}},
        {"msiexec.exe", {"Windows Installer", "Windows Installer", "Windows Installer", "Windows Installer"}},
        {"sgrmbroker.exe", {"系统防护运行时监视器代理", "系統防護執行階段監視器代理人", "System Guard Runtime Monitor Broker", "System Guard ランタイム モニター ブローカー"}},
        {"registry", {"注册表", "登錄", "Registry", "レジストリ"}},
        {"memory compression", {"内存压缩", "記憶體壓縮", "Memory Compression", "メモリ圧縮"}},
        {"idle", {"系统空闲进程", "系統閒置處理程序", "System Idle Process", "システム アイドル プロセス"}},
        {"system", {"System", "System", "System", "System"}},
        {"secure system", {"安全系统", "安全系統", "Secure System", "セキュア システム"}},
        {"cmd.exe", {"Windows 命令处理程序", "Windows 命令處理器", "Windows Command Processor", "Windows コマンド プロセッサ"}},
        {"powershell.exe", {"Windows PowerShell", "Windows PowerShell", "Windows PowerShell", "Windows PowerShell"}},
        {"windowsterminal.exe", {"Windows 终端", "Windows 終端機", "Windows Terminal", "Windows ターミナル"}},
        {"taskmgr.exe", {"任务管理器", "工作管理員", "Task Manager", "タスク マネージャー"}},
        {"hypertask.exe", {"任务管理器", "工作管理員", "Task Manager", "タスク マネージャー"}},
        {"widgetservice.exe", {"Windows 小组件", "Windows 小工具", "Windows Widgets", "Windows ウィジェット"}},
        {"widgets.exe", {"Windows 小组件", "Windows 小工具", "Windows Widgets", "Windows ウィジェット"}},
        {"phoneexperiencehost.exe", {"手机连接", "手機連結", "Phone Link", "スマートフォン連携"}},
        {"lockapp.exe", {"Windows 锁屏界面", "Windows 鎖定畫面", "Windows Default Lock Screen", "Windows 既定のロック画面"}},
    };
    const size_t li = static_cast<size_t>(lang);
    if (li >= static_cast<size_t>(Lang::Count)) return nullptr;
    for (const auto& e : kProcNames) {
        if (lower_exe == e.exe) return e.names[li];
    }
    return nullptr;
}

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
