# Changelog

All notable changes to **HyperTask** are documented in this file.

## [1.5.0] - 2026-12-20

### 中文更新日志

#### 多硬件全面支持与真实动态盘符
- **真实动态盘符与多块物理硬盘**：移除硬编码的 `磁盘 0 (C:)`，通过纯内核 `IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS` 与 `IOCTL_STORAGE_QUERY_PROPERTY` 自动识别全部物理硬盘的真实盘符（如 `磁盘 0 (C: D: E:)`）、型号、NVMe / SSD / HDD 介质类型与容量，并为每块盘维护独立的历史曲线与分区视图。
- **多张网卡（WLAN / 以太网）**：支持同时枚举并监控所有活跃硬件网卡，按 `InterfaceLuid` 精确匹配 IPv4 / IPv6（纯 C++ 格式化，零 `ws2_32.dll` 静态依赖）及按 `InterfaceGuid` 精确匹配每个 WLAN 的 SSID。
- **多张 GPU 与多路 CPU**：枚举全部物理显卡并过滤 Windows 内置软件渲染适配器（WARP / Basic Render Driver），每张 GPU 拥有独立的 2×2 引擎下拉配置；动态解析 `GetActiveProcessorCount` 与 `RelationGroup` / `RelationNumaNode` / `RelationProcessorPackage`，支持多插槽、NUMA 与超过 64 核组系统（`kTrackedCores` 扩展至 64）。
- **可滚动性能硬件列表**：当存在多块硬盘、多张网卡、多张 GPU 或多路 CPU 时，左侧性能卡片列表自动支持鼠标滚轮平滑滚动与右侧细滚动条。

#### 后台/最小化性能曲线失真修复与核心优化
- **消除长时间不打开窗口后的性能曲线失真**：采样线程始终保持用户设定的真实刷新周期，并在最小化或切至其他标签页时保持 CPU / 内存 / 磁盘 / 网络 / GPU / NPU 全链路 1:1 锁步更新（仅跳过高开销的 per-PID GPU 聚合、CPU 主频轮询及 15 秒元数据刷新，最小化实测仅 **`0.02%` CPU**）；横轴时长随刷新速率动态显示（`30s` / `60s` / `120s`）。
- **直连内核 `IOCTL_DISK_PERFORMANCE` 磁盘监控与零堆分配 PDH**：新增 10 µs 级多盘滚动基线监控，并将 `PdhGpuNpuMonitor` 热路径重构为无分配栈上累加器；实时同步盘符容量、网卡信息与累计流量。
- **睡眠/休眠唤醒自动重锚定**：监听 `WM_POWERBROADCAST` 唤醒及超大时间间隔，自动重置采样基线并清空过期历史，彻底消除唤醒尖峰与水平假直线。

#### 修复默认起始页（`StartPage`）失效 Bug
- **不再被 Windows IFEO 启动来源参数覆盖**：在启用“设为默认任务管理器”时，Windows 传入的 `/1`、`Ctrl+Shift+Esc` 的 `/2`、任务栏右键的 `/4` 及 `/5../7` 不再被误判为标签页索引，确保冷启动严格遵循用户设置的默认起始页；新增明确的 `--tab=<0..7>` / `--tab <0..7>` 命令行参数，并在设置页切换起始页时给出即时提示。

---

### English Changelog

#### Multi-Device Hardware Support & Real Dynamic Drive Letters
- **Real Drive Letters & Multi-Disk Monitoring**: Replaced the hardcoded `Disk 0 (C:)` label with live per-disk mapping via pure kernel `IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS` and `IOCTL_STORAGE_QUERY_PROPERTY`, automatically displaying exact drive letters (e.g. `Disk 0 (C: D: E:)`), hardware model, NVMe / SSD / HDD media type, capacity, and independent curves/volumes for every physical drive.
- **Multi-NIC Support**: Enumerates and monitors all active hardware network adapters independently, matching exact IPv4 / IPv6 addresses per `InterfaceLuid` (pure C++ formatter, zero static `ws2_32.dll` dependency) and exact WLAN SSIDs per `InterfaceGuid`.
- **Multi-GPU & Multi-CPU Support**: Enumerates all physical GPUs while filtering out Windows software render adapters (WARP / Basic Render Driver), with independent 2×2 engine dropdowns per GPU. Added lazy `GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)` plus `RelationGroup` / `RelationNumaNode` / `RelationProcessorPackage` topology parsing for multi-socket, NUMA, and >64 logical core machines (`kTrackedCores` raised to 64).
- **Scrollable Performance Card Rail**: Automatically enables smooth mouse-wheel scrolling and a subtle scrollbar when multiple disks, NICs, GPUs, or CPU sockets are present.

#### Background Graph Accuracy Fix & Kernel Disk Telemetry
- **Fixed Stale/Flat Performance Curves After Being Minimized or Hidden**: Preserved the user's exact refresh cadence and 1:1 lockstep history updates across CPU, Memory, Disk, Network, GPU, and NPU even while minimized or on other tabs (skipping only expensive per-PID GPU aggregation, CPU MHz polling, and 15s metadata refreshes — measured at **`0.02%` CPU** minimized). Made chart X-axis duration labels dynamic (`30s` / `60s` / `120s`).
- **Direct Kernel `IOCTL_DISK_PERFORMANCE` & Zero-Alloc PDH**: Added a 10 µs multi-disk rolling monitor and refactored `PdhGpuNpuMonitor` hot paths to zero-allocation stack accumulators. Synced cumulative network octets, NIC/IP changes, and volume usage continuously.
- **Sleep/Resume Auto Re-Anchoring**: Handled `WM_POWERBROADCAST` resume events and large scheduling gaps by resetting baselines cleanly, eliminating stale plateaus and wake-up spikes.

#### Fixed `StartPage` Override Under IFEO Replacement
- **Ignored Windows Launch-Origin Flags**: Stopped interpreting Windows `Taskmgr.exe` internal launch-origin flags (`/1`, `/2` from `Ctrl+Shift+Esc`, `/4` from Taskbar, `/5../7`) forwarded via IFEO `--replaced` as tab indices, so `StartPage` is strictly respected on startup and active tabs are no longer hijacked on reactivation. Added explicit `--tab=<0..7>` / `--tab <0..7>` CLI flags and instant toast feedback in Settings.

## [1.4.0] - 2026-12-15

### 中文更新日志

#### 全版本 Windows 7 SP1 – Windows 11（32位 / 64位 / ARM64）开箱即用
- **彻底修复 Windows 7 SP1 静态导入兼容性**：将唯一一个 Windows 8+ 静态导入函数 `KERNEL32.dll!SetProcessInformation`（用于 Win11 效率模式 EcoQoS）改为运行时 `GetProcAddress` 动态探测；在 Windows 7 上开启效率模式会自动优雅降级为低优先级（`IDLE_PRIORITY_CLASS`），不再弹出“无法定位程序输入点”错误。
- **新增原生 32 位（`win-x86`）单文件版本**：基于 MSYS2 `MINGW32`（`msvcrt.dll`，免装任何 Win7 UCRT 补丁）与通用 SSE2 基线（`-march=pentium4 -msse2`）编译，并针对 32 位与 64 位 Windows NT 内核 ABI 精确对齐了 `SYSTEM_PROCESS_INFORMATION`（184B/256B）、`SYSTEM_THREAD_INFORMATION`（64B/80B）等核心结构体；CI 自动实跑全部 54 项 32 位单元测试。
- **修复多架构 SxS 应用清单**：将 `assets/hypertask.manifest` 的 `processorArchitecture` 由 `amd64` 升级为通用通配符 `*`，确保 `x86`、`x64` 与 `ARM64` 三个架构在所有 Windows 7/8/8.1/10/11 机器上均能正常通过 Side-by-Side 加载器启动。
- **严格 Win7 SP1+ 导入表 CI 门禁**：`x64` 与 `x86` CI 均强制拦截任何 Win8/Win10 专属 API 静态导入及 `ucrtbase` / `api-ms-win-crt-*` 外部运行库依赖，确保持续兼容每一台 Windows 7 SP1 及以上电脑。

---

### English Changelog

#### Universal Windows 7 SP1 – Windows 11 (x86 / x64 / ARM64) Compatibility
- **True Windows 7 SP1 Out-of-the-Box Support**: Converted the last remaining Win8+ static import (`KERNEL32.dll!SetProcessInformation`, used for Win11 EcoQoS Efficiency Mode) to lazy `GetProcAddress` resolution, gracefully falling back to `IDLE_PRIORITY_CLASS` on Windows 7 with zero missing-entry-point dialogs.
- **Native 32-bit (`win-x86`) Standalone Build**: Added native 32-bit builds compiled with MSYS2 `MINGW32` (inbox `msvcrt.dll` — zero KB2999226/UCRT updates required on fresh Windows 7 SP1!) and universal SSE2 instruction baseline (`-march=pentium4 -msse2`). Aligned all Windows NT kernel structures (`SYSTEM_PROCESS_INFORMATION` 184B/256B, `SYSTEM_THREAD_INFORMATION` 64B/80B, `UNICODE_STRING`, `CLIENT_ID`) cleanly across 32-bit and 64-bit ABIs, verified by running all 54 unit tests natively as 32-bit in CI.
- **Multi-Architecture SxS Manifest Fix**: Changed `assets/hypertask.manifest` `processorArchitecture` from `amd64` to `*`, fixing Side-by-Side loader compatibility across `x86`, `x64`, and `ARM64` builds.
- **Strict Win7 SP1+ PE Import Gate in CI**: Both `build-x64` and `build-x86` CI jobs now fail automatically if any Win8/Win10-only API (`SetProcessInformation`, Win10 DPI APIs) or `ucrtbase` / `api-ms-win-crt-*` dependency enters the static import table.

## [1.3.0] - 2026-12-14

### 中文更新日志

#### 性能页按屏幕刷新率匀速平滑滚动（GPU 硬件加速 + CPU 自动回退）
- **硬件 VBlank 锁相匀速滚动 + 全图线保单调三次贝塞尔平滑曲线**：性能页与摘要视图新增基于 `DwmFlush()` 的零待机 CPU VSync 节拍器，自动适配显示器真实刷新率（60 / 120 / 144 / 165 / 240 Hz），并将全部主图、虚线副曲线、逻辑处理器多核网格、磁盘主副双图、GPU 2×2 引擎图、NPU 图、左侧缩略图及摘要视图统一升级为 **Fritsch–Carlson 保单调三次贝塞尔曲线**（GPU 硬件原生 `AddBezier` 细分 + CPU 平滑细分，零过冲且严格保界），切离性能页或最小化时自动零开销挂起。
- **GPU 硬件加速绘制 + 无 GPU 自动回退 CPU**：延迟动态加载系统内置 `d2d1.dll` 并严格请求硬件渲染目标（`D2D1_RENDER_TARGET_TYPE_HARDWARE` + `D2D1_PRESENT_OPTIONS_RETAIN_CONTENTS`），有独立/核显 GPU 时自动启用亚像素抗锯齿 GPU 绘制（165 Hz 下仅约 `2.4%` CPU、`5.06 MB` 专用工作集），无 GPU / 基础显示适配器 / 虚拟机环境自动无缝回退至纯 CPU Win32 GDI 脏矩形平滑绘制，确保所有 Windows 11 机器开箱即用。
- **设置页开关（默认开启）**：在 **设置 → 外观与窗口** 新增 **性能图表平滑滚动** 开关（默认开启），并动态显示当前生效后端（GPU 硬件加速 / CPU 兼容模式）。

#### 极致体积、启动、运行时优化与原生 Windows ARM64 支持
- **新增原生 Windows ARM64 版本**：支持 ARM64 NEON 128 位硬件 SIMD 页面过渡混合（`blend_row_neon`），CI 自动编译并校验原生 `PE32+ ARM64` 单文件可执行程序。
- **编译器与链接器深度裁剪**：新增 `-fno-threadsafe-statics -fmerge-all-constants -fno-ident -Wl,--strip-all -Wl,--build-id=none`（ARM64 额外启用 `-flto -Wl,--icf=all`），x64 单文件保持仅 **533 KB**（严格 8 个内置系统 DLL，零 `d2d1.dll` 静态导入）。
- **直接分发单文件，不再提供压缩包**：Release 直接提供即下即用的 `x64` / `arm64` 单文件 `.exe` 与 `SHA256SUMS.txt` 校验文件。

---

### English Changelog

#### Display-Refresh-Rate Smooth Scrolling Performance Graphs (GPU Accelerated + Auto CPU Fallback)
- **Hardware VBlank Constant-Speed Scrolling & Monotone Cubic Bezier Splines on All Graphs**: Added a zero-idle-CPU `DwmFlush()` VSync pacer for Performance and Summary views locking onto the display's native refresh rate (60 / 120 / 144 / 165 / 240 Hz), and upgraded **every** curve (primary, dashed secondary, logical CPU core grid, Disk dual-chart, Network, GPU 2×2 engine quads, NPU, sidebar sparklines, and Summary views) to **Fritsch–Carlson shape-preserving monotone cubic Bezier splines** (hardware GPU `AddBezier` tessellation + smooth CPU subdivision, zero overshoot), suspending with 0% CPU when switching tabs or minimizing.
- **Lazy Direct2D Hardware GPU Path with Automatic CPU GDI Fallback**: Lazily loads inbox `d2d1.dll` requesting strictly `D2D1_RENDER_TARGET_TYPE_HARDWARE` + `D2D1_PRESENT_OPTIONS_RETAIN_CONTENTS` (zero static `d2d1.dll` import; ~`2.4%` CPU & `5.06 MB` Private WS at 165 Hz on Intel Arc 140T GPU). On systems without a hardware GPU (Basic Display Adapter, Hyper-V VM, RDP, older drivers), it automatically falls back to pure CPU Win32 GDI dirty-rect smooth scrolling for 100% Windows 11 compatibility.
- **Settings Toggle (Default ON)**: Added **Smooth performance graphs** in **Settings → Appearance & Window** (enabled by default, persisted to Registry, with live GPU/CPU backend status).

#### Native Windows ARM64 Build & Standalone Direct Release Distribution
- **Native Windows 11 ARM64 Binary**: Added ARM64 NEON 128-bit SIMD transition compositing (`blend_row_neon`) and automated `PE32+ ARM64` CI builds with `-flto -Wl,--icf=all` and strict zero-external-DLL verification.
- **Further Size & Runtime Hardening**: Enabled `-fno-threadsafe-statics -fmerge-all-constants -fno-ident -Wl,--strip-all -Wl,--build-id=none` — keeping the standalone x64 executable at **533 KB** (strictly 8 built-in OS DLLs, `0.24%` CPU & `4.4 MB` Private WS on Processes tab, `0.29 MB` minimized).
- **Direct Single-File Releases (No `.zip` Archives)**: Releases now ship ready-to-run standalone `win-x64.exe` and `win-arm64.exe` binaries directly alongside `SHA256SUMS.txt`.

## [1.2.0] - 2026-12-14

### True 30 Hz Sliding-Window GPU, NPU, Disk & Network Telemetry
- **Raw PDH 24-Slot Rolling Baseline Ring (`PdhGpuNpuMonitor`)**: Replaced formatted PDH throttling (which caused flat horizontal stair-step plateaus on GPU 3D & Disk Active graphs when holding `F5`) with native `PdhGetRawCounterValue` + `PdhGetRawCounterArrayW` + `PdhCalculateCounterFromRawValue` over a 24-slot zero-allocation raw ring (`>=350 ms` sliding integration window). Every rapid `F5` tick (~30 Hz) now produces genuinely smooth, continuous Disk Active Time %, Disk Avg Response Time, GPU engine (`3D` / `Copy` / `Decode` / `Processing` / `Compute`), per-PID GPU%, and NPU% curves with exact 4-decimal parity against Windows PDH (`13/13` distinct transitions verified under 30 Hz F5!).
- **4-Slot Staggered Sliding Anchor Ring for Per-PID TCP Network (`TcpPidNetMonitor`)**: Upgraded TCPv4 + TCPv6 EStats tracking to a 4-slot staggered sliding window (`150 ms` commit cadence, `>=300 ms` reference anchor) for continuous 30 Hz per-PID network updates without stair-steps or zero-dropouts.

### Static Size, Startup & Runtime Footprint Optimizations
- **-128 KB (-19.7%) Smaller Standalone Executable (`650.5 KB` → `522.5 KB`)**: Added lean `-fno-exceptions -fno-rtti` C++ runtime overrides (`src/core/noexcept_runtime.cpp`) and inline `cpuid + xgetbv` AVX2 detection (`src/ui/renderer.cpp`), severing dead `libstdc++` demangler (`cp-demangle.o`), `libwinpthread`, `mingw_pformat`/`gdtoa`, and `libgcc` `cpuinfo.o` chains while preserving 100% compatibility and strictly 8 built-in OS DLL imports.
- **Leaner Runtime & Minimized Footprint**: Halved `FlatPidMap` slot tables (`2048` → `1024`, L2-cache resident), shrank initial NT query buffer (`512 KB` → `384 KB`), and deferred `SystemBasicProcessInformation` (Class 252) allocation/probe until first use — cutting runtime modules to **63** (2.5× fewer than Win11 `Taskmgr.exe`), steady-state CPU to **0.215%** (27.1× lower), active Private Working Set to **3.44–4.21 MB**, and minimized Private Working Set to **0.29 MB**.

## [1.1.0] - 2026-12-14

### Performance & Telemetry Improvements
- **All-Subsystem Rapid-Refresh (`F5`) Anti-Quantization**: Extended the `>=350 ms` rolling-window stabilization architecture from CPU to **every** hardware & per-process telemetry pipeline:
  - **System Disk & Network Rates**: Replaced single-frame differentials in `NtEngine` with 24-slot zero-allocation rolling baseline rings (`>=350 ms` integration window), eliminating `0 -> spike -> 0` sawtooth artifacts during rapid `F5` refresh while preserving instant startup Wave 1 readouts.
  - **Per-Process CPU% & Disk I/O**: Replaced the old `proc_dt_sec > 0.05` threshold (which dropped per-PID CPU% and Disk I/O to `0` when holding `F5`) with a 4-slot staggered zero-allocation anchor ring (`200 ms` commit cadence, `>=350 ms` reference baseline), keeping per-process CPU% and Disk I/O live, smooth, and zero-allocation at 30 Hz.
  - **PDH Disk Active Time / Avg Response Time / GPU Engines / Per-PID GPU% / NPU**: Enforced a `>=350 ms` PDH collection interval after initial priming so holding `F5` never crushes WDDM/PhysicalDisk PDH counters into `0% / 100%` stepping or wastes CPU inside `pdh.dll`, while keeping all Performance charts advancing smoothly in lockstep.
  - **Per-PID TCPv4+v6 Network (`EStats`)**: Fixed `<50 ms` zero-dropout under rapid `F5` by enforcing a `>=350 ms` steady-state EStats measurement window.
  - **Wall-Clock Throttling for Metadata & CPU Frequency**: Switched slow NIC/SSID/volume refreshes from `sequence % 15` to a 15-second wall-clock interval (and CPU frequency polling to 250 ms) so holding `F5` never repeatedly loads `wlanapi.dll` or stalls on volume enumeration.
- **Expanded Automated Test Coverage**: Added 5 rapid 30 Hz `F5` multi-subsystem regression tests (54 core unit tests total, verifying zero steady-state heap allocations, non-zero per-PID CPU retention, finite clamped Disk/GPU/NPU curves, and zero `wlanapi.dll` leaks).

### Release Automation
- **Automated Version-Synced Release Pipeline**: Upgraded `.github/workflows/ci-release.yml` with PE `VS_VERSION_INFO` tag consistency checks, automatic per-version `CHANGELOG.md` release notes extraction (`scripts/extract_release_notes.py`) with inline SHA-256 checksums, and a local release helper (`scripts/release.ps1`).

## [1.0.0] - 2026-12-13

### Highlights
- **Pure Native Win32 GDI + Windows NT Kernel Architecture**: Zero Direct2D, DirectWrite, DXGI, GDI+, WebView2, .NET, or external runtime DLL dependencies; standalone single-file portable executable (~500 KB) importing only 8 built-in OS DLLs.
- **Full Windows 11 Task Manager Parity**:
  - **Processes**: Native 16×16 app icons & localized MUI friendly names (`Desktop Window Manager` / `桌面窗口管理器`, `Windows Explorer` / `Windows 资源管理器`, etc.), collapsible multi-process & child-task groups in both Grouped and Flat modes, enlarged vector chevrons, per-PID CPU / Private Working Set / Disk I/O / TCPv4+v6 Network / PDH GPU%, independent left-column resizing, drag-and-drop column reordering, customizable columns, Values vs. Percentages display, Efficiency Mode (EcoQoS), Explorer Restart, Set Affinity, and Suspend/Resume.
  - **Performance**: 3-line hardware cards for CPU, Memory (SMBIOS Type 17), Disk (Primary Active Time % + Secondary Read/Write Rate), Network (Wi-Fi SSID / Ethernet), GPU 0 (2×2 selectable PDH engine quads + VRAM), and NPU 0; Dual Summary Views (Overview & Single-Hardware Graph); interactive mouse-hover crosshair and live coordinate tooltips on every chart; 24-slot rolling CPU baseline eliminating 15.6 ms timer quantization under rapid F5 refresh.
  - **App History, Startup Apps, Users, Details & Services**: Sortable columns across every table; Windows 11 style expandable Users tree matching Processes layout; native 16×16 icons & friendly names throughout.
  - **Settings**: 6-section Fluent 2 layout with toggle switches, official IFEO one-click Windows Task Manager replacement (with clean instant restore), 4-language live switching (`zh-CN` / `zh-TW` / `en-US` / `ja-JP`, auto-following Windows UI language), 5 Fluent & Catppuccin themes, customizable default start page, customizable keyboard shortcuts, smooth zero-idle-RAM nonlinear animations, and Administrator privilege management.
- **Ultra-Fast Startup & Low Footprint**:
  - Parallel 3-wave startup sampling delivering live CPU/Memory/Disk/Network across all processes in ~100 ms and full GPU/NPU/hardware specs in ~500 ms.
  - ~3.5–3.7 MB steady-state Private Working Set and ~0.23% idle CPU (~25× lower than built-in Windows 11 Task Manager).
  - Universal `x86-64` baseline with runtime AVX2 dispatch and lazy Win10+ DPI/DWM API loading for broad Windows 7 / 8 / 10 / 11 compatibility.
