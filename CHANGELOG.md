# Changelog

All notable changes to **HyperTask** are documented in this file.

## [1.7.0] - 2027-01-02

[中文](#cn-v1.7.0) | [English](#en-v1.7.0)

<h3 id="cn-v1.7.0">新增功能</h3>

- 设置页新增左侧分段导航栏，点击分区即可平滑滚动并定位到对应设置项。
- “设置 → 常规”新增“手动设置系统入口”，开启“设为默认任务管理器”后，可为 `Ctrl+Shift+Esc`、任务栏右键菜单、`Ctrl+Alt+Del`、开始图标右键 / `Win+X`、开始菜单 / 搜索以及 `Win+R` / 命令行 / 其他入口分别选择打开 HyperTask 或系统原生任务管理器。
- “设为默认任务管理器”改为仅对当前 Windows 账户生效（其他账户自动转发至系统原生任务管理器），且检测到其他第三方关联时会保留原配置；同时自动注册按需计划任务，使选择“系统原生”的入口无需重复弹出 UAC。
- “设置 → 性能与监控”新增“侧栏性能指标”选项，支持在左侧导航栏实时显示 CPU、内存、单块磁盘、单块 GPU 或 NPU 的占用率。
- 新增全局鼠标滚轮平滑滚动（支持纵向、横向滚动及性能页左侧硬件列表），并在“设置 → 外观与窗口”提供“平滑滚动”开关（默认开启）。

### 体验优化

- 将显示语言、应用主题、默认起始页、侧栏性能指标、数据刷新间隔、系统入口选择、进程页视图（分组折叠 / 平铺排序）以及性能页 CPU 视图（总体利用率 / 逻辑处理器）统一改为带滑动动画的分段滑块控件。
- 切换应用主题时增加平滑色彩过渡动画；左侧导航切换、设置页跳转及进程/用户/设置列表的展开与收起动画同步显示器刷新率绘制，改善掉帧。
- 加宽“设置 → 键盘快捷键”中的快捷键设置按钮，并将“设置 → 系统工具”中的内存整理按钮更名为“释放 HyperTask 闲置内存”。
- 校对并同步简体中文、繁體中文、English 和日本語四套界面文案；关闭“设为默认任务管理器”时自动禁用并收起“手动设置系统入口”。

### 问题修复

- 修复开启性能图表平滑滚动后，在页面之间切换时曲线更新出现卡顿或跳变的问题。
- 修复 Fluent 11 Light 主题下悬停高亮颜色发黑的问题，并提升各深浅色主题下滑块轨道与背景的区分度。
- 修复性能样本尚未就绪时侧栏指标可能显示异常值的问题，以及窗口初始化失败提示未按当前语言显示的问题。

<h3 id="en-v1.7.0">New Features</h3>

- Added a section navigation sidebar on the Settings tab that smoothly scrolls to each section.
- Added per-entry launch routing under Settings → General ("Choose which task manager opens"), letting you pick HyperTask or System native independently for `Ctrl+Shift+Esc`, Taskbar menu, `Ctrl+Alt+Del`, Start button menu / `Win+X`, Start menu / Search, and `Win+R` / Command line / Other.
- Scoped "Set as default Task Manager" to the current Windows account (forwarding other accounts to Windows Task Manager) while preserving any existing third-party association, and added an on-demand scheduled task so entries set to System native open Windows Task Manager without repeated UAC prompts.
- Added a "Sidebar performance metric" option under Settings → Performance & monitoring to show live CPU, memory, disk, GPU, or NPU usage in the left navigation rail.
- Added global mouse wheel smooth scrolling (vertical, horizontal, and the Performance hardware card list) with a "Smooth scrolling" toggle under Settings → Appearance & window (enabled by default).

### Improvements

- Replaced multi-choice controls for display language, app theme, default start page, sidebar metric, refresh speed, launch routing, Processes view mode (Grouped / Flat), and Performance CPU graph mode (Overall / Logical processors) with animated sliding segmented controls.
- Added smooth color transitions when switching themes, and synced sidebar transitions, Settings navigation scrolling, and expandable list animations in Processes, Users, and Settings to the display refresh rate.
- Widened the hotkey capture buttons under Settings → Keyboard shortcuts, and renamed the memory reduction button under Settings → System tools to "Free HyperTask idle memory".
- Refined UI strings across English, Simplified Chinese, Traditional Chinese, and Japanese, and automatically disabled and collapsed per-entry launch routing when "Set as default Task Manager" is turned off.

### Bug Fixes

- Fixed smooth Performance graph updates stuttering or jumping when switching between pages.
- Fixed black hover highlights on Fluent 11 Light and improved contrast between segmented control tracks and cards across dark and light themes.
- Fixed the sidebar performance metric showing invalid values before initial telemetry samples arrive, and localized the window initialization failure message.

## [1.6.0] - 2026-12-27

[中文](#cn-v1.6.0) | [English](#en-v1.6.0)

<h3 id="cn-v1.6.0">新增功能</h3>

- 新增实时内核 ETW 逐进程网络与物理磁盘监控，在管理员模式或开启后台监控服务后，可统计各进程的 TCP / UDP（含浏览器 HTTP/3 QUIC）网速以及物理磁盘读写速率。
- “设置 → 管理员权限”新增“启动与监控方式”选项，可在“普通启动”、“后台监控服务”和“始终以管理员身份启动”之间切换，也支持仅本次“以管理员身份重启”。
- 标题栏右上角新增始终置顶图钉按钮，一键切换窗口置顶状态。
- 新增后台静默自动更新，启动时自动检查新版本并在后台下载，校验 SHA-256 通过后于下次启动应用更新。

### 体验优化

- 非管理员状态下，进程页顶部新增权限引导提示并支持高亮跳转至设置项；未获取到速率时，网络列对存在活跃 TCP 连接的进程显示连接数，有系统流量时其余行显示 `—`，不再误导显示为 `0 Mbps`。
- 将 GPU 与 NPU 监控切换为原生 D3DKMT 接口，进一步降低运行时 CPU 与内存开销，并保持 x64 单文件体积在 `550 KB` 以内。
- 后台监控服务已正常提供数据时，设置页会明确提示无需以管理员身份重启。

### 问题修复

- 修复下载时总网速正常、各进程网络列却始终显示 `0 Mbps` 的问题（[#1](https://github.com/duanjiangDJ/HyperTask/issues/1)）。
- 修复部分显卡的显存读数偏差问题。
- 修复进程树终止、效率模式并发读写、DPI 字体句柄释放及“用户”页网络/GPU 轮询等边缘问题。

<h3 id="en-v1.6.0">New Features</h3>

- Added real-time kernel ETW per-process network and physical disk monitoring, reporting TCP and UDP (including HTTP/3 QUIC) speeds and physical disk I/O per process when running elevated or with the background monitoring service enabled.
- Added Startup and monitoring modes under Settings → Administrator privileges, letting you switch between Standard startup, Background monitoring service, and Always run as administrator, alongside a one-time Restart as administrator option.
- Added an always-on-top pin button in the title bar.
- Added silent background auto-updates that check for new releases on launch, download in the background, verify the SHA-256 checksum, and apply on the next launch.

### Improvements

- Added a dismissible elevation guide banner on the Processes tab when running without admin privileges that jumps to and highlights the permission setting; when per-process rates are unavailable, the Network column shows active TCP connection counts or `—` during network activity instead of `0 Mbps`.
- Switched GPU and NPU monitoring to native D3DKMT queries to lower runtime CPU and memory overhead while keeping the standalone x64 binary under `550 KB`.
- Updated Settings to indicate clearly when the background monitoring service is already supplying data without needing an elevated restart.

### Bug Fixes

- Fixed an issue where total network speed was shown during downloads while every process stayed at `0 Mbps` ([#1](https://github.com/duanjiangDJ/HyperTask/issues/1)).
- Fixed video memory readings on some GPUs.
- Fixed edge cases in process-tree termination, Efficiency Mode concurrency, DPI font handle cleanup, and network/GPU polling on the Users tab.

## [1.5.1] - 2026-12-26

[中文](#cn-v1.5.1) | [English](#en-v1.5.1)

<h3 id="cn-v1.5.1">体验优化</h3>

- 将多语言资源改为紧凑 UTF-8 统一存放并消除热路径字符串临时分配，缩小可执行文件体积并降低运行时内存与 CPU 开销。
- 进程和性能页网络速率新增 `Gbps` 显示单位，高速网络下不再因位数过长被截断。

### 问题修复

- 修复单进程网络列偶尔出现异常超大读数的问题，过滤未生效或异常跳变的连接统计数据。
- 修复网卡上下线、休眠唤醒或计数器重置时，系统网络、磁盘、CPU、GPU、NPU 和用户汇总可能出现的异常尖峰。
- 补齐启动应用作用域、服务类型、详细信息状态/优先级/受保护用户、性能页卡片与图表标题、右键菜单、托盘菜单、对话框及提示消息的多语言切换。

<h3 id="en-v1.5.1">Improvements</h3>

- Moved localization tables into a compact UTF-8 unit and removed per-frame string allocations, reducing executable size and runtime CPU/memory usage.
- Added `Gbps` formatting for network speeds so multi-gigabit throughput displays cleanly without clipping.

### Bug Fixes

- Fixed occasional huge spikes in per-process network readings by validating collection state and filtering corrupted connection counters.
- Fixed potential spikes across system network, disk, CPU, GPU, NPU, and user totals during adapter changes, sleep/resume, or counter resets.
- Completed multi-language switching across Startup scope, Services type, Details status/priority/protected user, Performance cards and chart labels, context menus, tray menu, dialogs, and toast messages.

## [1.5.0] - 2026-12-20

[中文](#cn-v1.5.0) | [English](#en-v1.5.0)

<h3 id="cn-v1.5.0">新增功能</h3>

- 性能页支持同时监控多块物理硬盘、多张网卡、多张 GPU 和多路 CPU。
- 磁盘卡片和详情页现在会按真实分区动态显示盘符（如 `磁盘 0 (C: D: E:)`）、介质类型、型号和容量。
- 每张网卡独立显示 IPv4 / IPv6 地址，每个 WLAN 各自显示对应的网络名称。
- 每张物理 GPU 拥有独立的 2×2 引擎图表下拉选项，并自动过滤 Windows 软件渲染适配器。
- 支持通过 `--tab=<0..7>` 或 `--tab <0..7>` 命令行参数启动到指定页面。

### 体验优化

- 性能页左侧硬件列表在设备较多时支持滚轮滚动，并在右侧显示滚动条。
- 曲线横轴时间标签会随刷新速度动态切换（`30s` / `60s` / `120s`）。
- 切换默认起始页后，在设置页会显示即时提示。
- 最小化或切换到其他页面时继续按设定频率记录硬件数据，同时跳过不必要的界面查询，最小化时 CPU 占用约 `0.02%`。
- 优化磁盘监控和图形数据采样开销，盘符容量、网卡信息与累计流量持续保持同步。

### 问题修复

- 修复窗口长时间隐藏或最小化后，再次打开性能页时曲线变成直线或不准确的问题。
- 修复电脑从睡眠或休眠唤醒时，性能曲线出现异常尖峰或残留旧数据的问题。
- 修复开启“设为默认任务管理器”后，通过 `Ctrl+Shift+Esc` 或任务栏右键打开时会覆盖“默认起始页”设置的问题。

<h3 id="en-v1.5.0">New Features</h3>

- Added Performance monitoring support for multiple physical disks, network adapters, GPUs, and CPU sockets.
- Disk cards and details now display actual drive letters dynamically (e.g. `Disk 0 (C: D: E:)`), media type, model, and capacity.
- Each network adapter displays its own IPv4 / IPv6 addresses, and each WLAN adapter shows its own SSID.
- Each physical GPU keeps independent 2×2 engine chart selections, and Windows software render adapters are filtered out automatically.
- Added `--tab=<0..7>` and `--tab <0..7>` command-line options to open a specific page on launch.

### Improvements

- Made the Performance hardware card list scrollable with a scrollbar when many devices are present.
- Made chart X-axis duration labels follow the active refresh rate (`30s` / `60s` / `120s`).
- Added toast feedback in Settings when changing the default start page.
- Continued recording hardware history while minimized or on other tabs at the selected refresh rate while skipping unneeded UI work (~`0.02%` CPU when minimized).
- Reduced overhead in disk and GPU/NPU telemetry while keeping drive usage, adapter details, and network totals in sync.

### Bug Fixes

- Fixed Performance graphs showing flat or stale curves after the window stayed minimized or hidden for a while.
- Fixed wake-up spikes and leftover curve data after resuming from sleep or hibernation.
- Fixed `Ctrl+Shift+Esc` and taskbar menu launches overriding the default start page setting when replacing Windows Task Manager.

## [1.4.0] - 2026-12-15

[中文](#cn-v1.4.0) | [English](#en-v1.4.0)

<h3 id="cn-v1.4.0">新增功能</h3>

- 新增原生 32 位（`win-x86`）单文件版本，无需安装额外运行库，可在 Windows 7 SP1 及以上 32 位和 64 位系统直接运行。

### 问题修复

- 修复在 Windows 7 SP1 启动时提示缺少 `SetProcessInformation` 入口点的问题，在旧系统上开启效率模式时自动改为低优先级。
- 修复应用清单架构限制为 `amd64`，导致 32 位和 ARM64 版本在某些系统无法正常启动的问题。
- 修复 32 位系统下的进程列表结构对齐与图标读取问题。

### 其他变更

- 在 CI 中新增 32 位与 64 位 Windows 7 SP1 导入表检查，防止误引入较新系统独占的系统接口或外部运行库依赖。

<h3 id="en-v1.4.0">New Features</h3>

- Added a native 32-bit (`win-x86`) standalone build that runs on Windows 7 SP1 and later (32-bit and 64-bit) with no extra runtimes required.

### Bug Fixes

- Fixed the missing `SetProcessInformation` entry point error on Windows 7 SP1; Efficiency Mode now falls back to low priority on older systems.
- Fixed the application manifest locking the architecture to `amd64`, which could block x86 and ARM64 builds from starting.
- Fixed 32-bit kernel struct alignment and icon handling issues.

### Other Changes

- Added CI import checks for x86 and x64 builds to keep Windows 7 SP1 compatibility without extra runtime dependencies.

## [1.3.0] - 2026-12-14

[中文](#cn-v1.3.0) | [English](#en-v1.3.0)

<h3 id="cn-v1.3.0">新增功能</h3>

- 新增原生 Windows ARM64（`win-arm64`）单文件版本。
- 性能页和摘要视图支持按显示器刷新率平滑滚动更新，并在“设置 → 外观与窗口”新增“性能图表平滑滚动”开关（默认开启）。
- 有可用 GPU 时自动使用硬件加速绘制平滑曲线，无 GPU、虚拟机或远程桌面环境下自动回退到 CPU 绘制。

### 体验优化

- 性能页的全部主图、副图、多核网格、缩略图和摘要视图均改为平滑曲线，切离性能页或最小化时自动暂停绘制以节省资源。
- 进一步精简编译体积，x64 单文件约 `533 KB`。

### 其他变更

- Release 改为直接提供各架构单文件 `.exe` 和 `SHA256SUMS.txt`，不再打包 `.zip` 压缩包。

<h3 id="en-v1.3.0">New Features</h3>

- Added a native Windows ARM64 (`win-arm64`) standalone build.
- Added display-refresh-rate smooth scrolling for Performance and Summary graphs, with a toggle in Settings → Appearance & Window (on by default).
- Automatically uses GPU acceleration when available and falls back to CPU drawing on VMs, RDP, or systems without a hardware GPU.

### Improvements

- Updated all main, secondary, CPU core grid, sidebar thumbnail, and summary charts to draw smooth curves, pausing automatically when hidden or minimized.
- Reduced executable size further; the standalone x64 binary is about `533 KB`.

### Other Changes

- Releases now ship standalone `.exe` binaries and `SHA256SUMS.txt` directly without `.zip` archives.

## [1.2.0] - 2026-12-14

[中文](#cn-v1.2.0) | [English](#en-v1.2.0)

<h3 id="cn-v1.2.0">体验优化</h3>

- 长按 `F5` 高频刷新时，GPU、NPU、磁盘活动时间、响应时间和进程网络曲线更新更加连续，不再出现台阶状停滞。
- 精简无用的运行时组件并缩小默认缓冲，单文件体积从约 `650 KB` 降至约 `522 KB`，进一步降低内存与 CPU 占用。

<h3 id="en-v1.2.0">Improvements</h3>

- Made GPU, NPU, disk activity, response time, and per-process network updates continuous when holding `F5` instead of stepping in flat plateaus.
- Removed unused runtime components and trimmed default buffers, shrinking the standalone executable from ~`650 KB` to ~`522 KB` with lower CPU and memory usage.

## [1.1.0] - 2026-12-14

[中文](#cn-v1.1.0) | [English](#en-v1.1.0)

<h3 id="cn-v1.1.0">体验优化</h3>

- 将高频刷新平滑采样扩展到磁盘、网络、GPU、NPU 以及单进程 CPU、磁盘和网络，减少按住 `F5` 时的锯齿波动和归零现象。
- 网卡、Wi-Fi 名称、磁盘分区和 CPU 主频等低频信息改为按固定时间间隔刷新，避免高频刷新带来额外卡顿。

### 其他变更

- 补充高频刷新相关单元测试，并完善版本发布自动校验和更新日志提取流程。

<h3 id="en-v1.1.0">Improvements</h3>

- Extended smooth high-frequency refresh sampling to disk, network, GPU, NPU, and per-process CPU, disk, and network stats to prevent sawtooth spikes and zero dropouts when holding `F5`.
- Throttled slow metadata refreshes such as NICs, Wi-Fi names, volumes, and CPU frequency to fixed time intervals to avoid stalls during rapid refreshes.

### Other Changes

- Added unit tests for rapid-refresh behavior and automated version checks and release-note extraction in the release workflow.

## [1.0.0] - 2026-12-13

[中文](#cn-v1.0.0) | [English](#en-v1.0.0)

<h3 id="cn-v1.0.0">新增功能</h3>

- 首次发布 HyperTask，基于原生 Win32 编写的单文件任务管理器（约 `500 KB`），无需安装 .NET 或 WebView2 等额外运行库。
- 进程页支持应用图标、本地化名称、可折叠进程组、CPU / 内存 / 磁盘 / 网络 / GPU 列、自定义列顺序与显隐、调整列宽、按值或百分比显示，以及效率模式、重启资源管理器、相关性设置和挂起/恢复。
- 性能页支持 CPU、内存、磁盘、网络、GPU 和 NPU 卡片与图表，并提供概览与单硬件摘要视图以及鼠标悬停坐标提示。
- 应用历史记录、启动应用、用户、详细信息和服务页面均支持按列排序，界面风格与进程页保持一致。
- 设置页支持一键替换系统任务管理器并随时恢复、多语言切换（简体中文、繁体中文、English、日本語，默认跟随系统）、5 套主题、默认起始页、自定义快捷键、页面切换动画和管理员权限管理。

<h3 id="en-v1.0.0">New Features</h3>

- Initial release of HyperTask, a standalone native Win32 Task Manager (~`500 KB`) with no extra runtimes such as .NET or WebView2.
- Processes tab includes app icons, localized friendly names, collapsible groups, CPU / Memory / Disk / Network / GPU columns, customizable column order and visibility, resizing, values vs. percentages display, Efficiency Mode, Explorer restart, affinity, and suspend/resume.
- Performance tab covers CPU, Memory, Disk, Network, GPU, and NPU cards and charts, with overview and single-hardware summary views plus hover coordinate tooltips.
- App History, Startup Apps, Users, Details, and Services tabs support column sorting and share a consistent layout with Processes.
- Settings includes one-click Windows Task Manager replacement and restore, 4-language switching (`zh-CN`, `zh-TW`, `en-US`, `ja-JP`, following Windows by default), 5 themes, configurable start page, custom shortcuts, page transitions, and administrator controls.
