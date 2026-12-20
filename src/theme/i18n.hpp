#pragma once
// Zero-allocation compile-time i18n engine + Windows Task Manager canonical process names for HyperTask.
// Defaults to Windows UI language (GetUserDefaultUILanguage) with live switching across:
//   - Auto (Follow System)
//   - Simplified Chinese (简体中文)
//   - Traditional Chinese (繁體中文)
//   - English (US)
//   - Japanese (日本語)

#include <windows.h>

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
};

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
