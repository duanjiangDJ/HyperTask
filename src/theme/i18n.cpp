#include "i18n.hpp"

#include <cstring>
#include <vector>

namespace ht::i18n {
namespace {

constexpr const char* kTableUtf8[static_cast<size_t>(S::Count)][static_cast<size_t>(Lang::Count)] = {
    // { zh-CN, zh-TW, en-US, ja-JP }
    {"任务管理器", "工作管理員", "Task Manager", "タスク マネージャー"},
    {"键入名称、发布者或 PID 进行搜索 (Ctrl+F)", "輸入名稱、發行者或 PID 進行搜尋 (Ctrl+F)", "Type a name, publisher, or PID to search (Ctrl+F)", "名前、発行元、または PID を入力して検索 (Ctrl+F)"},
    {"输入名称、PID 或服务名...", "輸入名稱、PID 或服務名稱...", "Type name, PID, or service...", "名前、PID、サービス名を入力..."},

    {"进程", "處理程序", "Processes", "プロセス"},
    {"性能", "效能", "Performance", "パフォーマンス"},
    {"应用历史记录", "應用程式歷程記錄", "App history", "アプリの履歴"},
    {"启动应用", "啟動應用程式", "Startup apps", "スタートアップ アプリ"},
    {"用户", "使用者", "Users", "ユーザー"},
    {"详细信息", "詳細資料", "Details", "詳細"},
    {"服务", "服務", "Services", "サービス"},
    {"设置", "設定", "Settings", "設定"},

    {"分组折叠", "分組折疊", "Grouped", "グループ化"},
    {"平铺排序", "平鋪排序", "Flat", "フラット"},
    {"运行新任务", "執行新工作", "Run new task", "新しいタスク"},
    {"结束任务", "結束工作", "End task", "タスクの終了"},
    {"重新启动", "重新啟動", "Restart", "再起動"},
    {"效率模式", "效率模式", "Efficiency", "効率モード"},
    {"打开路径", "開啟位置", "Open path", "場所を開く"},
    {"名称", "名稱", "Name", "名前"},
    {"状态", "狀態", "Status", "状態"},
    {"CPU", "CPU", "CPU", "CPU"},
    {"内存", "記憶體", "Memory", "メモリ"},
    {"磁盘", "磁碟", "Disk", "ディスク"},
    {"网络", "網路", "Network", "ネットワーク"},
    {"GPU", "GPU", "GPU", "GPU"},
    {"PID", "PID", "PID", "PID"},
    {"线程", "執行緒", "Threads", "スレッド"},
    {"应用", "應用程式", "Apps", "アプリ"},
    {"后台进程", "背景處理程序", "Background processes", "バックグラウンド プロセス"},
    {"Windows 进程", "Windows 處理程序", "Windows processes", "Windows プロセス"},
    {"效率", "效率", "Eco", "効率"},
    {"已挂起", "已暫停", "Suspended", "中断"},
    {"高占用", "高使用率", "High", "高負荷"},
    {"系统", "系統", "System", "システム"},

    // Context Menus & Group Actions
    {"展开全部进程分组", "展開全部處理程序分組", "Expand all groups", "すべてのグループを展開"},
    {"折叠全部进程分组", "折疊全部處理程序分組", "Collapse all groups", "すべてのグループを折りたたむ"},
    {"默认展开进程分组", "預設展開處理程序分組", "Expand groups by default", "既定でグループを展開"},
    {"重新启动 (Windows 资源管理器)", "重新啟動 (Windows 檔案總管)", "Restart (Windows Explorer)", "再起動 (エクスプローラー)"},
    {"结束进程树", "結束處理程序樹", "End process tree", "プロセス ツリーの終了"},
    {"效率模式 (EcoQoS)", "效率模式 (EcoQoS)", "Efficiency mode (EcoQoS)", "効率モード (EcoQoS)"},
    {"关闭效率模式 (EcoQoS)", "關閉效率模式 (EcoQoS)", "Disable Efficiency mode", "効率モードをオフ"},
    {"挂起进程", "暫停處理程序", "Suspend process", "プロセスの中断"},
    {"恢复进程", "繼續處理程序", "Resume process", "プロセスの再開"},
    {"转到详细信息", "移至詳細資料", "Go to details", "詳細の表示"},
    {"设置优先级", "設定優先順序", "Set priority", "優先度の設定"},
    {"设置相关性...", "設定親和性...", "Set affinity...", "関係の設定..."},
    {"打开文件所在位置", "開啟檔案位置", "Open file location", "ファイルの場所を開く"},
    {"联机搜索", "線上搜尋", "Search online", "オンラインで検索"},
    {"属性", "內容", "Properties", "プロパティ"},
    {"复制 PID", "複製 PID", "Copy PID", "PID をコピー"},
    {"实时", "即時", "Realtime", "リアルタイム"},
    {"高", "高", "High", "高"},
    {"高于正常", "高於標準", "Above normal", "通常以上"},
    {"正常", "標準", "Normal", "通常"},
    {"低于正常", "低於標準", "Below normal", "通常以下"},
    {"低", "低", "Low", "低"},

    // Performance
    {"内存", "記憶體", "Memory", "メモリ"},
    {"磁盘", "磁碟", "Disk", "ディスク"},
    {"磁盘 0 (C:)", "磁碟 0 (C:)", "Disk 0 (C:)", "ディスク 0 (C:)"},
    {"以太网", "乙太網路", "Ethernet", "イーサネット"},
    {"切换: 逻辑处理器", "切換: 邏輯處理器", "Logical processors", "論理プロセッサ"},
    {"切换: 总体利用率", "切換: 整體使用率", "Overall utilization", "全体使用率"},
    {"利用率", "使用率", "Utilization", "使用率"},
    {"速度", "速度", "Speed", "速度"},
    {"内核时间", "核心時間", "Kernel time", "カーネル時間"},
    {"进程", "處理程序", "Processes", "プロセス"},
    {"线程", "執行緒", "Threads", "スレッド"},
    {"句柄", "控制代碼", "Handles", "ハンドル"},
    {"正常运行时间", "執行時間", "Up time", "稼働時間"},
    {"基准速度:", "基本速度:", "Base speed:", "ベース速度:"},
    {"插槽:", "插槽:", "Sockets:", "ソケット:"},
    {"内核:", "核心:", "Cores:", "コア:"},
    {"逻辑处理器:", "邏輯處理器:", "Logical processors:", "論理プロセッサ:"},
    {"虚拟化:", "虛擬化:", "Virtualization:", "仮想化:"},
    {"使用中", "使用中", "In use", "使用中"},
    {"可用", "可用", "Available", "利用可能"},
    {"已提交", "已認可", "Committed", "コミット済み"},
    {"已缓存", "已快取", "Cached", "キャッシュ済み"},
    {"分页缓冲池", "分頁集區", "Paged pool", "ページ プール"},
    {"非分页缓冲池", "非分頁集區", "Non-paged pool", "非ページ プール"},
    {"速度:", "速度:", "Speed:", "速度:"},
    {"已使用的插槽:", "已使用的插槽:", "Slots used:", "使用スロット:"},
    {"外形规格:", "外型規格:", "Form factor:", "フォーム ファクター:"},
    {"为硬件保留的内存:", "硬體保留記憶體:", "Hardware reserved:", "ハードウェア予約:"},
    {"已安装物理内存:", "已安裝記憶體:", "Installed RAM:", "実装 RAM:"},
    {"内存分页大小:", "分頁大小:", "Page size:", "ページ サイズ:"},
    {"活动时间", "活動時間", "Active time", "アクティブな時間"},
    {"平均响应时间", "平均回應時間", "Average response time", "平均応答時間"},
    {"磁盘传输速率 (实线: 读取 · 虚线: 写入)", "磁碟傳輸速率 (實線: 讀取 · 虛線: 寫入)", "Disk transfer rate (Solid: Read · Dashed: Write)", "ディスク転送速度 (実線: 読み取り · 破線: 書き込み)"},
    {"读取速度", "讀取速度", "Read speed", "読み取り速度"},
    {"写入速度", "寫入速度", "Write speed", "書き込み速度"},
    {"合计实时吞吐", "合計吞吐量", "Total throughput", "合計スループット"},
    {"接收", "接收", "Receive", "受信"},
    {"发送", "傳送", "Send", "送信"},
    {"专用 GPU 内存", "專用 GPU 記憶體", "Dedicated GPU memory", "専用 GPU メモリ"},
    {"共享 GPU 内存", "共用 GPU 記憶體", "Shared GPU memory", "共有 GPU メモリ"},
    {"驱动程序版本:", "驅動程式版本:", "Driver version:", "ドライバー バージョン:"},
    {"驱动程序日期:", "驅動程式日期:", "Driver date:", "ドライバー日付:"},
    {"DirectX 版本:", "DirectX 版本:", "DirectX version:", "DirectX バージョン:"},
    {"物理位置:", "實體位置:", "Physical location:", "物理的な場所:"},
    {"显存架构:", "記憶體架構:", "Memory arch:", "メモリ構成:"},
    {"性能 · 概览摘要", "效能 · 概覽摘要", "Performance · Summary", "パフォーマンス · 概要"},
    {"性能 · 图形摘要", "效能 · 圖形摘要", "Performance · Graph", "パフォーマンス · グラフ"},
    {"图表", "圖表", "Graph", "グラフ"},
    {"概览", "概覽", "Overview", "概要"},
    {"完整视图", "完整檢視", "Full view", "通常表示"},
    {"60 秒", "60 秒", "60 seconds", "60 秒"},

    // App History
    {"删除使用历史记录", "刪除使用歷程記錄", "Delete usage history", "使用履歴の削除"},
    {"应用名称", "應用程式名稱", "App name", "アプリ名"},
    {"CPU 时间", "CPU 時間", "CPU time", "CPU 時間"},
    {"累计磁盘读取", "累計磁碟讀取", "Disk read", "ディスク読み取り"},
    {"累计磁盘写入", "累計磁碟寫入", "Disk write", "ディスク書き込み"},
    {"峰值工作集", "尖峰工作集", "Peak memory", "ピーク メモリ"},
    {"实例数", "執行個體", "Instances", "インスタンス"},

    // Startup
    {"启用 / 禁用", "啟用 / 停用", "Enable / Disable", "有効 / 無効"},
    {"禁用选中项", "停用選取項", "Disable", "無効にする"},
    {"启用选中项", "啟用選取項", "Enable", "有効にする"},
    {"重新扫描", "重新掃描", "Refresh", "再スキャン"},
    {"可执行文件", "執行檔", "Executable", "実行ファイル"},
    {"作用域", "範圍", "Scope", "スコープ"},
    {"启动命令行", "啟動命令列", "Command line", "コマンド ライン"},
    {"已启用", "已啟用", "Enabled", "有効"},
    {"已禁用", "已停用", "Disabled", "無効"},

    // Users
    {"用户", "使用者", "User", "ユーザー"},
    {"会话 ID", "工作階段 ID", "Session ID", "セッション ID"},
    {"进程数", "處理程序數", "Processes", "プロセス数"},
    {"活动中", "使用中", "Active", "アクティブ"},
    {"已断开", "已中斷連線", "Disconnected", "切断"},

    // Details
    {"结束进程树", "結束處理程序樹", "End tree", "ツリー終了"},
    {"设置相关性", "設定親和性", "Set affinity", "関係の設定"},
    {"映像名称", "映像名稱", "Image name", "イメージ名"},
    {"用户名", "使用者名稱", "User name", "ユーザー名"},
    {"专用工作集", "專用工作集", "Private WS", "専用 WS"},
    {"提交大小", "認可大小", "Commit size", "コミット"},
    {"优先级", "優先順序", "Priority", "優先度"},
    {"描述 / 路径", "描述 / 路徑", "Description / Path", "説明 / パス"},

    // Services
    {"打开服务 MMC", "開啟服務 MMC", "Open Services", "サービス管理"},
    {"刷新", "重新整理", "Refresh", "更新"},
    {"启动", "啟動", "Start", "開始"},
    {"停止", "停止", "Stop", "停止"},
    {"服务名", "服務名稱", "Service ID", "サービス名"},
    {"类型", "類型", "Type", "種類"},
    {"正在运行", "執行中", "Running", "実行中"},
    {"已停止", "已停止", "Stopped", "停止"},

    // Settings (Redesigned concise copy matching user's exact specification)
    {"开", "開", "On", "オン"},
    {"关", "關", "Off", "オフ"},
    {"常规", "一般", "General", "全般"},
    {"外观与窗口", "外觀與視窗", "Appearance & window", "外観とウィンドウ"},
    {"性能与监控", "效能與監控", "Performance & monitoring", "パフォーマンスと監視"},
    {"键盘快捷键", "鍵盤快速鍵", "Keyboard shortcuts", "キーボード ショートカット"},
    {"系统工具", "系統工具", "System tools", "システム ツール"},
    {"管理员权限", "系統管理員權限", "Administrator privileges", "管理者権限"},

    {"设为默认任务管理器", "設為預設工作管理員", "Set as default Task Manager", "既定のタスク マネージャーに設定"},
    {"使用此应用替代 Windows 任务管理器，关闭后恢复系统默认设置。", "使用此應用程式取代 Windows 工作管理員，關閉後還原系統預設。", "Replace Windows Task Manager with this app. Turn off to restore default.", "このアプリで Windows タスク マネージャーを置き換えます。オフで復元します。"},
    {"显示语言", "顯示語言", "Display language", "表示言語"},
    {"选择应用使用的显示语言。", "選擇應用程式使用的顯示語言。", "Choose the display language used by the app.", "アプリで使用する表示言語を選択します。"},
    {"跟随系统", "跟隨系統", "System default", "システムに従う"},
    {"默认展开进程分组", "預設展開處理程序分組", "Expand process groups by default", "既定でプロセス グループを展開"},
    {"在进程列表中默认展开同进程及其子进程分组，关闭则默认折叠。", "在處理程序清單中預設展開同處理程序與子處理程序分組，關閉則預設折疊。", "Expand grouped processes and child tasks by default; turn off to collapse.", "プロセス一覧で子プロセスを含むグループを既定で展開します。"},

    {"应用主题", "應用程式主題", "App theme", "アプリ テーマ"},
    {"自定义应用的界面外观。", "自訂應用程式的介面外觀。", "Customize the visual appearance of the app.", "アプリの外観テーマを選択します。"},
    {"默认起始页", "預設起始頁", "Default start page", "既定の開始ページ"},
    {"设置启动任务管理器时默认打开的页面。", "設定啟動工作管理員時預設開啟的頁面。", "Choose which page opens by default when starting Task Manager.", "タスク マネージャー起動時に最初に開くページを選択します。"},
    {"界面动画", "介面動畫", "Interface animations", "UI アニメーション"},
    {"在页面切换和侧栏展开、收起时使用平滑过渡效果。", "在頁面切換和側欄展開、收起時使用平滑過渡效果。", "Use smooth transitions when switching pages and toggling the sidebar.", "ページ切り替えやサイドバー開閉時に滑らかなアニメーションを使用します。"},
    {"性能图表平滑滚动", "效能圖表平滑捲動", "Smooth performance graphs", "パフォーマンス グラフの平滑スクロール"},
    {"按屏幕刷新率匀速滚动性能曲线（当前：GPU 硬件加速绘制，无 GPU 时自动回退 CPU）。", "依螢幕更新率勻速捲動效能曲線（目前：GPU 硬體加速繪製，無 GPU 時自動回退 CPU）。", "Scroll performance charts smoothly at display refresh rate (active: GPU hardware acceleration, auto-falls back to CPU).", "画面リフレッシュレートに合わせてグラフを一定速度で滑らかに更新します（現在: GPU ハードウェア描画、非対応時は CPU へ自動切替）。"},
    {"按屏幕刷新率匀速滚动性能曲线（当前：CPU 兼容模式绘制，检测到可用 GPU 时自动启用硬件加速）。", "依螢幕更新率勻速捲動效能曲線（目前：CPU 相容模式繪製，偵測到可用 GPU 時自動啟用硬體加速）。", "Scroll performance charts smoothly at display refresh rate (active: CPU compatibility renderer; auto-uses GPU when available).", "画面リフレッシュレートに合わせてグラフを一定速度で滑らかに更新します（現在: CPU 互換描画、GPU 利用可能時は自動有効化）。"},
    {"始终置顶", "永遠在最上層", "Always on top", "常に手前に表示"},
    {"使任务管理器窗口始终显示在其他普通窗口上方。", "使工作管理員視窗始終顯示在其他一般視窗上方。", "Keep the Task Manager window above other normal windows.", "タスク マネージャーを他の通常ウィンドウより手前に固定します。"},
    {"最小化到系统托盘", "最小化到系統匣", "Minimize to system tray", "システム トレイに最小化"},
    {"最小化时隐藏窗口，并在系统托盘中显示系统资源使用情况。", "最小化時隱藏視窗，並在系統匣中顯示系統資源使用情況。", "Hide the window when minimized and show resource usage in the system tray.", "最小化時にウィンドウを隠し、トレイにシステム使用率を表示します。"},

    {"数据刷新频率", "資料更新頻率", "Data update speed", "データ更新頻度"},
    {"设置系统性能数据和进程信息的刷新间隔。", "設定系統效能資料和處理程序資訊的更新間隔。", "Set how often performance data and process information refresh.", "パフォーマンスとプロセス情報の更新間隔を設定します。"},
    {"快速 (0.5 秒)", "快速 (0.5 秒)", "High (0.5s)", "高 (0.5 秒)"},
    {"标准 (1 秒)", "標準 (1 秒)", "Normal (1s)", "通常 (1 秒)"},
    {"缓慢 (2 秒)", "緩慢 (2 秒)", "Low (2s)", "低 (2 秒)"},
    {"暂停", "暫停", "Paused", "一時停止"},

    {"暂停或恢复刷新", "暫停或恢復重新整理", "Pause or resume refresh", "更新の一時停止 / 再開"},
    {"立即刷新", "立即重新整理", "Refresh now", "今すぐ更新"},
    {"展开或收起侧栏", "展開或收起側欄", "Expand or collapse sidebar", "サイドバーの開閉"},
    {"切换概览视图", "切換概覽檢視", "Toggle overview summary", "概要ビューの切り替え"},
    {"切换图形视图", "切換圖形檢視", "Toggle graph summary", "グラフ ビューの切り替え"},
    {"启用或关闭界面动画", "啟用或關閉介面動畫", "Toggle interface animations", "アニメーションの切り替え"},
    {"按下按键... (Esc 取消)", "按下按鍵... (Esc 取消)", "Press key... (Esc cancel)", "キーを押下... (Esc で取消)"},
    {"恢复默认", "還原預設", "Reset defaults", "既定に戻す"},

    {"访问 Windows 系统管理工具与维护功能。", "存取 Windows 系統管理工具與維護功能。", "Access Windows system management and maintenance utilities.", "Windows のシステム管理ツールとメンテナンス機能を開きます。"},
    {"资源监视器", "資源監視器", "Resource Monitor", "リソース モニター"},
    {"服务管理", "服務管理", "Services", "サービス管理"},
    {"释放闲置内存", "釋放閒置記憶體", "Release idle memory", "待機メモリを解放"},

    {"以管理员身份运行可访问需要提升权限的系统管理功能。", "以系統管理員身分執行可存取需要提升權限的系統管理功能。", "Run as administrator to access elevated system management features.", "管理者として実行すると昇格が必要なシステム管理機能にアクセスできます。"},
    {"当前状态：", "目前狀態：", "Current status: ", "現在の状態: "},
    {"已获得管理员权限", "已取得系統管理員權限", "Administrator privileges granted", "管理者権限で実行中"},
    {"标准用户权限", "標準使用者權限", "Standard user", "標準ユーザー"},
    {"以管理员身份重启", "以系統管理員身分重啟", "Restart as administrator", "管理者として再起動"},
    {"管理员", "管理員", "Admin", "管理者"},

    // Startup / Services / Details semantic labels
    {"当前用户", "目前使用者", "Current user", "現在のユーザー"},
    {"所有用户", "所有使用者", "All users", "すべてのユーザー"},
    {"共享进程", "共用處理程序", "Shared process", "共有プロセス"},
    {"独立进程", "獨立處理程序", "Own process", "独立プロセス"},
    {"已暂停", "已暫停", "Paused", "一時停止"},
    {"正在启动", "正在啟動", "Starting", "開始中"},
    {"正在停止", "正在停止", "Stopping", "停止中"},
    {"未知", "未知", "Unknown", "不明"},
    {"受保护", "受保護", "Protected", "保護済み"},
    {"受保护系统进程", "受保護系統處理程序", "Protected system process", "保護されたシステム プロセス"},

    // Performance cards & detail panes
    {"物理内存", "實體記憶體", "Physical memory", "物理メモリ"},
    {"收", "收", "R:", "受"},
    {"发", "傳", "S:", "送"},
    {"显存", "顯存", "VRAM", "VRAM"},
    {"% 利用率 (实线: 总计 · 虚线: 内核时间)", "% 使用率 (實線: 總計 · 虛線: 核心時間)", "% Utilization (Solid: Total · Dashed: Kernel)", "% 使用率 (実線: 合計 · 破線: カーネル)"},
    {"L1 缓存:", "L1 快取:", "L1 cache:", "L1 キャッシュ:"},
    {"L2 缓存:", "L2 快取:", "L2 cache:", "L2 キャッシュ:"},
    {"L3 缓存:", "L3 快取:", "L3 cache:", "L3 キャッシュ:"},
    {"内存使用量", "記憶體使用量", "Memory usage", "メモリ使用量"},
    {"内存组合 (使用中 · 系统缓存 · 可用)", "記憶體組合 (使用中 · 系統快取 · 可用)", "Memory composition (In use · Cached · Available)", "メモリ構成 (使用中 · キャッシュ · 利用可能)"},
    {"卷", "磁碟區", "Volumes", "ボリューム"},
    {"%u 个卷", "%u 個磁碟區", "%u volumes", "%u ボリューム"},
    {"吞吐量 (实线: 接收 · 虚线: 发送)", "輸送量 (實線: 接收 · 虛線: 傳送)", "Throughput (Solid: Receive · Dashed: Send)", "スループット (実線: 受信 · 破線: 送信)"},
    {"适配器名称:", "介面卡名稱:", "Adapter name:", "アダプター名:"},
    {"连接类型:", "連線類型:", "Connection type:", "接続の種類:"},
    {"链路速度:", "連結速度:", "Link speed:", "リンク速度:"},
    {"IPv4 地址:", "IPv4 位址:", "IPv4 address:", "IPv4 アドレス:"},
    {"IPv6 地址:", "IPv6 位址:", "IPv6 address:", "IPv6 アドレス:"},
    {"累计接收 / 发送:", "累計接收 / 傳送:", "Total recv / send:", "累計受信 / 送信:"},
    {"未检测到硬件 GPU", "未偵測到硬體 GPU", "No hardware GPU detected", "ハードウェア GPU が検出されません"},
    {"专用 GPU 内存使用情况", "專用 GPU 記憶體使用情況", "Dedicated GPU memory usage", "専用 GPU メモリ使用量"},
    {"共享 GPU 内存使用情况", "共用 GPU 記憶體使用情況", "Shared GPU memory usage", "共有 GPU メモリ使用量"},
    {"PCI 总线 0", "PCI 匯流排 0", "PCI bus 0", "PCI バス 0"},
    {"独立显存", "獨立顯存", "Dedicated VRAM", "専用 VRAM"},
    {"统一共享显存 (UMA)", "統一共用記憶體 (UMA)", "Unified Shared (UMA)", "ユニファイド共有 (UMA)"},
    {"未检测到硬件 NPU", "未偵測到硬體 NPU", "No hardware NPU detected", "ハードウェア NPU が検出されません"},
    {"Compute / AI 推理利用率", "Compute / AI 推論使用率", "Compute / AI inference utilization", "Compute / AI 推論使用率"},
    {"共享 NPU 内存使用情况", "共用 NPU 記憶體使用情況", "Shared NPU memory usage", "共有 NPU メモリ使用量"},
    {"板载芯片", "板載晶片", "On-board", "オンボード"},
    {"内存模块", "記憶體模組", "Memory module", "メモリ モジュール"},
    {"SSD / 本地磁盘", "SSD / 本機磁碟", "SSD / Local disk", "SSD / ローカル ディスク"},
    {"本地固定磁盘", "本機固定磁碟", "Local fixed disk", "ローカル固定ディスク"},
    {"无活动硬件网卡", "無使用中硬體網卡", "No active network adapter", "アクティブなネットワーク アダプターなし"},

    // Menus, Tray, Details Info Bar
    {"打开任务管理器", "開啟工作管理員", "Open Task Manager", "タスク マネージャーを開く"},
    {"退出", "結束", "Exit", "終了"},
    {"任务管理器 — CPU %.0f%% | 内存 %.0f%% | GPU %.0f%%", "工作管理員 — CPU %.0f%% | 記憶體 %.0f%% | GPU %.0f%%", "Task Manager — CPU %.0f%% | Memory %.0f%% | GPU %.0f%%", "タスク マネージャー — CPU %.0f%% | メモリ %.0f%% | GPU %.0f%%"},
    {"等待 GPU 计数器初始化...", "等待 GPU 計數器初始化...", "Waiting for GPU counters...", "GPU カウンター初期化待機中..."},
    {"资源值", "資源值", "Resource values", "リソース値"},
    {"内存", "記憶體", "Memory", "メモリ"},
    {"磁盘", "磁碟", "Disk", "ディスク"},
    {"网络", "網路", "Network", "ネットワーク"},
    {"百分比 (%)", "百分比 (%)", "Percents (%)", "パーセント (%)"},
    {"值 (MB / GB)", "值 (MB / GB)", "Values (MB / GB)", "値 (MB / GB)"},
    {"值 (MB/s)", "值 (MB/s)", "Values (MB/s)", "値 (MB/s)"},
    {"值 (Mbps)", "值 (Mbps)", "Values (Mbps)", "値 (Mbps)"},
    {"重置默认列宽、顺序与显示", "重設預設欄寬、順序與顯示", "Reset columns to default", "列を既定にリセット"},
    {"概览摘要视图（全部硬件卡片）", "概覽摘要檢視（全部硬體卡片）", "Summary view (all hardware cards)", "概要ビュー (すべてのハードウェア)"},
    {"图形摘要视图（仅当前硬件图表）", "圖形摘要檢視（僅目前硬體圖表）", "Graph summary view (current chart only)", "グラフ概要ビュー (現在のグラフのみ)"},
    {"退出摘要视图", "離開摘要檢視", "Exit summary view", "概要ビューを終了"},
    {"将图形更改为：逻辑处理器", "將圖形變更為：邏輯處理器", "Change graph to: Logical processors", "グラフの変更: 論理プロセッサ"},
    {"复制硬件状态摘要", "複製硬體狀態摘要", "Copy hardware summary", "ハードウェア概要をコピー"},
    {"PID %u  |  发布者: %s  |  描述: %s  |  优先级: %s  |  路径: %s", "PID %u  |  發行者: %s  |  描述: %s  |  優先順序: %s  |  路徑: %s", "PID %u  |  Publisher: %s  |  Description: %s  |  Priority: %s  |  Path: %s", "PID %u  |  発行元: %s  |  説明: %s  |  優先度: %s  |  パス: %s"},

    // Dialogs
    {"处理器相关性 — %ls", "處理器親和性 — %ls", "Processor affinity — %ls", "プロセッサの関係 — %ls"},
    {"选择允许该进程在哪些逻辑处理器上运行：", "選擇允許此處理程序在哪些邏輯處理器上執行：", "Select which processors this process may run on:", "このプロセスを実行できる論理プロセッサを選択:"},
    {"<所有处理器>", "<所有處理器>", "<All processors>", "<すべてのプロセッサ>"},
    {"确定", "確定", "OK", "OK"},
    {"取消", "取消", "Cancel", "キャンセル"},
    {"进程必须至少关联一个逻辑处理器。", "處理程序必須至少關聯一個邏輯處理器。", "A process must be associated with at least one processor.", "プロセスには少なくとも 1 つのプロセッサが必要です。"},
    {"新建任务", "建立新工作", "Create new task", "新しいタスクの作成"},
    {"请键入程序、文件夹、文档或 Internet 资源的名称，Windows 将为您打开它。", "請輸入程式、資料夾、文件或網際網路資源的名稱，Windows 將為您開啟。", "Type the name of a program, folder, document, or Internet resource, and Windows will open it for you.", "プログラム、フォルダー、ドキュメント、またはインターネット リソースの名前を入力してください。"},

    // Toasts & UI feedback
    {"已重置列宽、顺序与默认列显示", "已重設欄寬、順序與預設欄顯示", "Columns reset to default", "列の幅・順序・表示をリセットしました"},
    {"该服务当前未关联运行中的进程", "此服務目前未關聯執行中的處理程序", "This service has no running process", "このサービスには実行中のプロセスがありません"},
    {"已重置应用使用历史记录基线", "已重設應用程式使用歷程記錄基準", "App history baseline reset", "アプリの履歴の基準をリセットしました"},
    {"已开启：始终置顶", "已開啟：永遠在最上層", "Always on top: On", "常に手前に表示: オン"},
    {"已关闭：始终置顶", "已關閉：永遠在最上層", "Always on top: Off", "常に手前に表示: オフ"},
    {"已开启：最小化时隐藏到托盘", "已開啟：最小化至系統匣", "Minimize to tray: On", "トレイに最小化: オン"},
    {"已关闭：最小化到托盘", "已關閉：最小化至系統匣", "Minimize to tray: Off", "トレイに最小化: オフ"},
    {"已更新默认起始页（下次打开生效）", "已更新預設起始頁（下次開啟生效）", "Default start page saved (applies on next launch)", "既定の開始ページを保存しました（次回起動時に反映）"},
    {"实时更新已暂停", "即時更新已暫停", "Updates paused", "更新を一時停止しました"},
    {"已恢复实时更新", "已恢復即時更新", "Updates resumed", "更新を再開しました"},
    {"更新间隔已设为 %d ms", "更新間隔已設為 %d ms", "Update interval set to %d ms", "更新間隔を %d ms に設定しました"},
    {"已释放任务管理器冷内存工作集", "已釋放工作管理員閒置記憶體", "Released idle working set memory", "待機メモリを解放しました"},
    {"已复制硬件状态摘要到剪贴板", "已複製硬體狀態摘要到剪貼簿", "Hardware summary copied to clipboard", "ハードウェア概要をクリップボードにコピーしました"},
    {"请先选中一个服务", "請先選取一個服務", "Select a service first", "先にサービスを選択してください"},
    {"请先选中一个进程", "請先選取一個處理程序", "Select a process first", "先にプロセスを選択してください"},
    {"已复制 PID %u", "已複製 PID %u", "Copied PID %u", "PID %u をコピーしました"},
    {"已恢复实时更新", "已恢復即時更新", "Live updates resumed", "リアルタイム更新を再開しました"},
    {"界面动画：开", "介面動畫：開", "Animations: ON", "アニメーション: オン"},
    {"界面动画：关", "介面動畫：關", "Animations: OFF", "アニメーション: オフ"},

    // Operation errors & status messages (process_ops / system_info)
    {"%s：拒绝访问（请以管理员身份运行）。", "%s：拒絕存取（請以系統管理員身分執行）。", "%s: Access denied (run as administrator).", "%s: アクセスが拒否されました（管理者として実行してください）。"},
    {"%s：目标进程已退出。", "%s：目標處理程序已結束。", "%s: Target process has exited.", "%s: 対象プロセスは既に終了しています。"},
    {"%s（错误码 %lu）。", "%s（錯誤碼 %lu）。", "%s (error %lu).", "%s（エラー %lu）。"},
    {"受保护的 Windows 内核进程无法结束。", "受保護的 Windows 核心處理程序無法結束。", "Protected Windows kernel process cannot be terminated.", "保護された Windows カーネル プロセスは終了できません。"},
    {"已阻止结束 HyperTask 自身进程。", "已阻止結束 HyperTask 自身處理程序。", "Blocked terminating HyperTask itself.", "HyperTask 自身の終了をブロックしました。"},
    {"无法打开进程", "無法開啟處理程序", "Unable to open process", "プロセスを開けません"},
    {"结束进程失败", "結束處理程序失敗", "Failed to terminate process", "プロセスの終了に失敗しました"},
    {"已结束进程 PID %u", "已結束處理程序 PID %u", "Terminated process PID %u", "プロセス PID %u を終了しました"},
    {"结束进程树失败", "結束處理程序樹失敗", "Failed to terminate process tree", "プロセス ツリーの終了に失敗しました"},
    {"已结束进程树中共 %u 个进程", "已結束處理程序樹中共 %u 個處理程序", "Terminated %u processes in tree", "プロセス ツリー内の %u 個のプロセスを終了しました"},
    {"（%u 个受保护）", "（%u 個受保護）", " (%u protected)", "（%u 個は保護）"},
    {"无法结束 Windows 资源管理器", "無法結束 Windows 檔案總管", "Unable to stop Windows Explorer", "エクスプローラーを停止できません"},
    {"结束 Windows 资源管理器失败", "結束 Windows 檔案總管失敗", "Failed to stop Windows Explorer", "エクスプローラーの停止に失敗しました"},
    {"重启 Windows 资源管理器失败", "重新啟動 Windows 檔案總管失敗", "Failed to restart Windows Explorer", "エクスプローラーの再起動に失敗しました"},
    {"已重新启动 Windows 资源管理器 (explorer.exe)", "已重新啟動 Windows 檔案總管 (explorer.exe)", "Restarted Windows Explorer (explorer.exe)", "エクスプローラー (explorer.exe) を再起動しました"},
    {"无法挂起受保护进程或自身。", "無法暫停受保護處理程序或自身。", "Cannot suspend protected process or self.", "保護されたプロセスまたは自身は中断できません。"},
    {"NtSuspendProcess 不可用。", "NtSuspendProcess 無法使用。", "NtSuspendProcess is unavailable.", "NtSuspendProcess は利用できません。"},
    {"无法挂起进程", "無法暫停處理程序", "Unable to suspend process", "プロセスを中断できません"},
    {"挂起进程失败。", "暫停處理程序失敗。", "Failed to suspend process.", "プロセスの中断に失敗しました。"},
    {"已挂起进程 PID %u", "已暫停處理程序 PID %u", "Suspended process PID %u", "プロセス PID %u を中断しました"},
    {"无法操作内核进程。", "無法操作核心處理程序。", "Cannot operate on kernel process.", "カーネル プロセスは操作できません。"},
    {"NtResumeProcess 不可用。", "NtResumeProcess 無法使用。", "NtResumeProcess is unavailable.", "NtResumeProcess は利用できません。"},
    {"无法恢复进程", "無法繼續處理程序", "Unable to resume process", "プロセスを再開できません"},
    {"恢复进程失败。", "繼續處理程序失敗。", "Failed to resume process.", "プロセスの再開に失敗しました。"},
    {"已恢复进程 PID %u", "已繼續處理程序 PID %u", "Resumed process PID %u", "プロセス PID %u を再開しました"},
    {"无法修改内核进程优先级。", "無法修改核心處理程序優先順序。", "Cannot change kernel process priority.", "カーネル プロセスの優先度は変更できません。"},
    {"无法设置优先级", "無法設定優先順序", "Unable to set priority", "優先度を設定できません"},
    {"设置优先级失败", "設定優先順序失敗", "Failed to set priority", "優先度の設定に失敗しました"},
    {"已将 PID %u 优先级设为：%s", "已將 PID %u 優先順序設為：%s", "Set PID %u priority to: %s", "PID %u の優先度を変更: %s"},
    {"无法对该进程切换效率模式。", "無法對該處理程序切換效率模式。", "Cannot toggle Efficiency mode for this process.", "このプロセスでは効率モードを切り替えられません。"},
    {"无法切换效率模式", "無法切換效率模式", "Unable to toggle Efficiency mode", "効率モードを切り替えられません"},
    {"效率模式设置失败", "效率模式設定失敗", "Failed to set Efficiency mode", "効率モードの設定に失敗しました"},
    {"已为 PID %u 启用效率模式 (EcoQoS)", "已為 PID %u 啟用效率模式 (EcoQoS)", "Enabled Efficiency mode (EcoQoS) for PID %u", "PID %u の効率モード (EcoQoS) を有効化"},
    {"已关闭 PID %u 的效率模式", "已關閉 PID %u 的效率模式", "Disabled Efficiency mode for PID %u", "PID %u の効率モードを無効化"},
    {"无效的进程或处理器掩码。", "無效的處理程序或處理器遮罩。", "Invalid process or processor mask.", "無効なプロセスまたはプロセッサ マスクです。"},
    {"无法修改相关性", "無法修改親和性", "Unable to change affinity", "関係を設定できません"},
    {"设置处理器相关性失败", "設定處理器親和性失敗", "Failed to set processor affinity", "プロセッサの関係の設定に失敗しました"},
    {"已更新 PID %u 的 CPU 相关性", "已更新 PID %u 的 CPU 親和性", "Updated CPU affinity for PID %u", "PID %u の CPU 関係を更新しました"},
    {"无法读取该进程的处理器相关性（受保护进程需管理员权限）。", "無法讀取該處理程序的處理器親和性（受保護處理程序需系統管理員權限）。", "Unable to read processor affinity (protected processes require admin).", "プロセッサの関係を読み取れません（保護プロセスには管理者権限が必要）。"},
    {"无法创建相关性设置窗口。", "無法建立親和性設定視窗。", "Unable to create affinity dialog.", "関係の設定ダイアログを作成できません。"},
    {"已取消相关性修改", "已取消親和性修改", "Affinity change cancelled", "関係の変更をキャンセルしました"},
    {"无法查询映像路径", "無法查詢映像路徑", "Unable to query image path", "イメージ パスを取得できません"},
    {"无法获取映像路径", "無法取得映像路徑", "Unable to get image path", "イメージ パスを取得できません"},
    {"打开资源管理器失败。", "開啟檔案總管失敗。", "Failed to open Explorer.", "エクスプローラーの起動に失敗しました。"},
    {"已打开文件所在位置 (PID %u)", "已開啟檔案位置 (PID %u)", "Opened file location (PID %u)", "ファイルの場所を開きました (PID %u)"},
    {"无法查询进程文件属性", "無法查詢處理程序檔案內容", "Unable to query process file properties", "ファイルのプロパティを取得できません"},
    {"映像路径不可用", "映像路徑無法使用", "Image path unavailable", "イメージ パスは利用できません"},
    {"打开文件属性对话框失败。", "開啟檔案內容對話方塊失敗。", "Failed to open file properties dialog.", "プロパティ ダイアログを開けません。"},
    {"已打开属性窗口", "已開啟內容視窗", "Opened properties window", "プロパティ ウィンドウを開きました"},
    {"无效进程名。", "無效的處理程序名稱。", "Invalid process name.", "無効なプロセス名です。"},
    {"已在浏览器中搜索：%s", "已在瀏覽器中搜尋：%s", "Searched online for: %s", "ブラウザーで検索: %s"},
    {"无法获取当前可执行文件路径。", "無法取得目前執行檔路徑。", "Unable to get current executable path.", "実行ファイルのパスを取得できません。"},
    {"写入系统替换注册表需要管理员权限。", "寫入系統取代登錄需要系統管理員權限。", "Administrator privileges are required to replace Task Manager.", "置き換え設定には管理者権限が必要です。"},
    {"设置 IFEO Debugger 失败。", "設定 IFEO Debugger 失敗。", "Failed to set IFEO Debugger.", "IFEO Debugger の設定に失敗しました。"},
    {"已替换系统任务管理器（Ctrl+Shift+Esc / 任务栏 / taskmgr 均已接管）", "已取代系統工作管理員（Ctrl+Shift+Esc / 工作列 / taskmgr 均已接管）", "Replaced Windows Task Manager (Ctrl+Shift+Esc / Taskbar / taskmgr)", "Windows タスク マネージャーを置き換えました"},
    {"已还原为 Windows 默认任务管理器", "已還原為 Windows 預設工作管理員", "Restored default Windows Task Manager", "既定の Windows タスク マネージャーに戻しました"},
    {"还原系统任务管理器需要管理员权限。", "還原系統工作管理員需要系統管理員權限。", "Administrator privileges are required to restore Task Manager.", "復元には管理者権限が必要です。"},
    {"无法定位可执行文件。", "無法定位執行檔。", "Unable to locate executable.", "実行ファイルが見つかりません。"},
    {"用户已取消 UAC 管理员授权。", "使用者已取消 UAC 系統管理員授權。", "UAC elevation was cancelled.", "UAC 昇格がキャンセルされました。"},
    {"请求管理员权限失败。", "要求系統管理員權限失敗。", "Failed to request administrator privileges.", "管理者権限の要求に失敗しました。"},
    {"已通过管理员授权替换系统任务管理器", "已透過系統管理員授權取代系統工作管理員", "Replaced Windows Task Manager with admin privileges", "管理者権限でタスク マネージャーを置き換えました"},
    {"修改系统任务管理器替换状态失败。", "修改系統工作管理員取代狀態失敗。", "Failed to change Task Manager replacement state.", "置き換え状態の変更に失敗しました。"},
    {"取消或无法以管理员身份重启。", "取消或無法以系統管理員身分重啟。", "Cancelled or unable to restart as administrator.", "管理者としての再起動をキャンセルまたは失敗しました。"},
    {"正在以管理员身份重启...", "正在以系統管理員身分重啟...", "Restarting as administrator...", "管理者として再起動中..."},
    {"修改系统级启动项需要管理员权限。", "修改系統層級啟動項需要系統管理員權限。", "Administrator privileges are required for all-user startup apps.", "全ユーザーのスタートアップ変更には管理者権限が必要です。"},
    {"写入启动项状态失败。", "寫入啟動項狀態失敗。", "Failed to update startup item state.", "スタートアップ状態の書き込みに失敗しました。"},
    {"已启用启动项：%s", "已啟用啟動項：%s", "Enabled startup app: %s", "スタートアップを有効化: %s"},
    {"已禁用启动项：%s", "已停用啟動項：%s", "Disabled startup app: %s", "スタートアップを無効化: %s"},
    {"无法打开服务控制管理器。", "無法開啟服務控制管理員。", "Unable to open Service Control Manager.", "サービス コントロール マネージャーを開けません。"},
    {"控制服务需要管理员权限。", "控制服務需要系統管理員權限。", "Administrator privileges are required to control services.", "サービス操作には管理者権限が必要です。"},
    {"无法打开目标服务。", "無法開啟目標服務。", "Unable to open target service.", "対象サービスを開けません。"},
    {"拒绝访问（需要管理员权限）。", "拒絕存取（需要系統管理員權限）。", "Access denied (administrator privileges required).", "アクセスが拒否されました（管理者権限が必要）。"},
    {"服务操作失败（错误码 %lu）。", "服務操作失敗（錯誤碼 %lu）。", "Service operation failed (error %lu).", "サービス操作に失敗しました（エラー %lu）。"},
    {"已启动服务：%s", "已啟動服務：%s", "Started service: %s", "サービスを開始: %s"},
    {"已停止服务：%s", "已停止服務：%s", "Stopped service: %s", "サービスを停止: %s"},
    {"已重启服务：%s", "已重新啟動服務：%s", "Restarted service: %s", "サービスを再起動: %s"},
};

static_assert(sizeof(kTableUtf8) / sizeof(kTableUtf8[0]) == static_cast<size_t>(S::Count),
              "kTableUtf8 row count must match i18n::S::Count");

struct WideCache {
    std::vector<wchar_t> pool;
    uint32_t offsets[static_cast<size_t>(S::Count)]{};
    std::atomic<bool> built{false};
};

WideCache g_wide_caches[static_cast<size_t>(Lang::Count)];

void build_wide_cache(size_t col) noexcept {
    WideCache& cache = g_wide_caches[col];
    if (cache.built.load(std::memory_order_acquire)) return;

    static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&lock);
    if (!cache.built.load(std::memory_order_relaxed)) {
        constexpr size_t kRows = static_cast<size_t>(S::Count);
        size_t total_wchars = 0;
        for (size_t r = 0; r < kRows; ++r) {
            const char* s = kTableUtf8[r][col];
            const int n = (s && s[0]) ? MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0) : 1;
            total_wchars += static_cast<size_t>(n > 0 ? n : 1);
        }
        cache.pool.assign(total_wchars, L'\0');
        size_t pos = 0;
        for (size_t r = 0; r < kRows; ++r) {
            cache.offsets[r] = static_cast<uint32_t>(pos);
            const char* s = kTableUtf8[r][col];
            if (s && s[0]) {
                const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1,
                                                  cache.pool.data() + pos,
                                                  static_cast<int>(total_wchars - pos));
                pos += static_cast<size_t>(n > 0 ? n : 1);
            } else {
                cache.pool[pos++] = L'\0';
            }
        }
        cache.built.store(true, std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&lock);
}

} // namespace

const char* tr_utf8(Lang lang, S id) noexcept {
    const size_t r = static_cast<size_t>(id);
    const size_t c = static_cast<size_t>(lang);
    if (r >= static_cast<size_t>(S::Count) || c >= static_cast<size_t>(Lang::Count)) return "";
    return kTableUtf8[r][c];
}

const char* tr_active_utf8(S id) noexcept {
    return tr_utf8(active_lang(), id);
}

const wchar_t* tr(Lang lang, S id) noexcept {
    const size_t r = static_cast<size_t>(id);
    const size_t c = static_cast<size_t>(lang);
    if (r >= static_cast<size_t>(S::Count) || c >= static_cast<size_t>(Lang::Count)) return L"";
    WideCache& cache = g_wide_caches[c];
    if (!cache.built.load(std::memory_order_acquire)) {
        build_wide_cache(c);
    }
    return cache.pool.data() + cache.offsets[r];
}

const wchar_t* tr_active(S id) noexcept {
    return tr(active_lang(), id);
}

const char* priority_utf8(Lang lang, uint8_t idx) noexcept {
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

const char* proc_status_utf8(Lang lang, uint8_t idx) noexcept {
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

const char* svc_state_utf8(Lang lang, uint8_t idx) noexcept {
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

const char* system_process_friendly_name(Lang lang, std::string_view lower_exe) noexcept {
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

} // namespace ht::i18n
