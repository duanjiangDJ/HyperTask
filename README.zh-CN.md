<div align="center">

<h1><img src="docs/logo.png" width="42" align="absmiddle" alt="HyperTask Logo" />&nbsp; HyperTask</h1>

**极致轻量、单文件便携、纯原生 C++23 重制的 Windows 11 任务管理器**

[![Build, Test & Release](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml/badge.svg)](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml)
[![Latest Release](https://img.shields.io/github/v/release/duanjiangDJ/HyperTask?style=flat-square&color=0078D4)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![Binary Size](https://img.shields.io/badge/单文件体积-533%20KB-2ea043?style=flat-square)](#实测性能对比)
[![Architectures](https://img.shields.io/badge/全平台支持-Win7--11%20x64%20%7C%20x86%20%7C%20ARM64-0078D4?style=flat-square)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![Runtime RAM](https://img.shields.io/badge/专用工作集-~3.4%E2%80%934.4%20MB-2ea043?style=flat-square)](#实测性能对比)
[![Dependencies](https://img.shields.io/badge/外部依赖%20DLL-0-blue?style=flat-square)](#技术架构与兼容性)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow?style=flat-square)](LICENSE)

[English](README.md) | 简体中文

</div>

---

HyperTask 使用 **纯 Win32 GDI + Windows NT 内核 API**（`NtQuerySystemInformation`、SMBIOS、原始 PDH、TCP EStats、SCM、WTS）并结合 **延迟加载 GPU Direct2D 硬件平滑曲线渲染**（无 GPU 时自动无缝回退 CPU GDI）从零重制 Windows 11 任务管理器。直接提供 **Windows x64、32位 x86 与原生 ARM64 单文件绿色可执行程序**（x64 仅 **536 KB**，零外部动态库依赖，兼容 **Windows 7 SP1 至 Windows 11 任意 32/64 位与 ARM64 机器**），稳态内存与 CPU 占用较 Windows 11 自带任务管理器降低约 **22–27 倍**（最小化态专用工作集仅 **0.29 MB**）。

<p align="center">
  <img src="docs/screenshots/processes-zh.png" alt="HyperTask 进程页面（简体中文）" width="49%" />
  <img src="docs/screenshots/performance-disk-zh.png" alt="HyperTask 性能磁盘主副双图与悬停坐标（简体中文）" width="49%" />
</p>
<p align="center">
  <img src="docs/screenshots/users-zh.png" alt="HyperTask 用户进程树页面（简体中文）" width="49%" />
  <img src="docs/screenshots/settings-zh.png" alt="HyperTask Fluent 2 设置界面（简体中文）" width="49%" />
</p>

## 核心特性

- **进程（Processes）**
  - **系统一致友好名称 + 原生 16×16 图标**：通过 `GetFileVersionInfoExW(FILE_VER_GET_LOCALISED)` + 内置 4 语言系统进程表与 `user32!PrivateExtractIconsW`（零 `shell32.dll`），正确显示“桌面窗口管理器”“Windows 资源管理器”及真实应用图标。
  - **分组与平铺均支持折叠**：同进程及其子进程自动归纳折叠并汇总占用，放大圆角矢量折叠箭头，支持右键一键全部展开/折叠及设置“默认展开进程分组”。
  - **全维度实时监控**：逐进程 **CPU% / 内存（专用工作集）/ 磁盘 I/O / 网络（TCPv4+v6 EStats）/ GPU%（PDH）**，配备 Win11 热力格高亮。
  - **高度可自定义表格**：与系统一致的“仅调左侧列宽”、表头拖拽重排、自定义显示列、资源值“数值 / 百分比”切换、完整滚动条。
  - **完整进程操控**：结束任务、重启资源管理器（不误杀）、结束进程树、效率模式（Win11 EcoQoS）、挂起/恢复、优先级、CPU 相关性原生对话框、打开路径、属性、联机搜索、运行新任务。
- **性能（Performance）**
  - 三行信息硬件卡片：覆盖 **CPU**（实时频率、L1/L2/L3 缓存、总体与逻辑处理器多核切换）、**内存**（SMBIOS Type 17 真实频率/插槽/规格/内存组合条）、**磁盘**（主图：活动时间 0–100% + 副图：读写速率自动量程缩放 + 平均响应时间 + 本地磁盘卷）、**网络**（Wi-Fi SSID / 以太网、链路速度、IPv4）、**GPU 0**（2×2 可下拉切换的全部 PDH 引擎 + 显存）、**NPU 0**。
  - **图表悬停准星与实时坐标**：鼠标悬停在任意曲线（含逻辑处理器多核网格）上即显示纵横准星、曲线高亮圆点与精确时间/数值坐标浮窗。
  - **双摘要视图**：双击或右键可切入“概览摘要视图”与“单硬件图形摘要视图”。
  - **按屏幕刷新率匀速平滑滚动曲线（GPU 硬件加速 + CPU 自动回退）**：基于 `DwmFlush()` 锁相 60/120/144/165/240 Hz 显示器刷新率匀速平滑推进全部硬件曲线；有 GPU 时自动启用延迟加载的 Direct2D 硬件绘制，无 GPU 或基础显示环境自动回退纯 CPU GDI 绘制，设置页可随时开关（默认开启）。
  - **全硬件真 30 Hz 长按 `F5` 防量化算法**：面向 **CPU、磁盘活动时间/读写速率、网络、GPU 全引擎、NPU 及逐进程 CPU/磁盘/网络** 统一采用 `≥350 ms` 零堆分配原始计数器滑动基线环（原生 `PdhGetRawCounter*` + NT 内核环 + 交错锚点环），长按 `F5` 逐帧真更新，彻底消除水平阶梯与 `0% / 50% / 100%` 跳变。
- **应用历史记录 / 启动应用 / 用户 / 详细信息 / 服务**
  - 全板块表格均支持**点击表头升降序排序**（`▲` / `▼`）。
  - **用户**页采用与进程页一致的树状可折叠布局，按用户汇总并展示名下全部进程。
  - 真实 `StartupApproved\Run` 启动项启用/禁用、SCM 服务启动/停止/重启、10 列专业详细信息视图。
- **设置与系统集成**
  - **设为默认任务管理器**：基于 Windows 官方 IFEO（`taskmgr.exe` Debugger）一键接管 `Ctrl+Shift+Esc`、`Ctrl+Alt+Del`、任务栏右键、`Win+X` 及 `taskmgr` 命令行参数，关闭开关即可完整还原。
  - **多语言实时切换**：默认跟随 Windows 系统语言，支持 **简体中文 / 繁體中文 / English / 日本語** 热切换，控件宽度全自适应无截断。
  - **5 套主题**：Fluent 11 Dark / Light、Catppuccin Mocha / Macchiato / Latte。
  - **默认起始页**、**自定义键盘快捷键**、零静止内存保留的三次贝塞尔流畅动画、始终置顶、最小化到系统托盘。

## 实测性能对比

同机实测环境：Windows 11 x64，Intel Core Ultra 7 255H（16 线程），32 GB DDR5-5600，Intel Arc 140T GPU，Intel AI Boost NPU，后台约 392–398 个实时进程：

### 静态体积与稳态资源占用

| 对比维度 | **HyperTask v1.5.0** | **Windows 11 原生 `Taskmgr.exe`** | 对比 |
| --- | :---: | :---: | :---: |
| 单文件 `.exe` 体积（x64） | **536.5 KB** | 5,791.3 KB | **缩小 10.8×** |
| 运行时加载模块数（进程页） | **63**（仅 8 个静态系统 DLL） | 157 | **减少 2.5×** |
| 进程页稳态平均 CPU | **0.21–0.24%** | 5.823% | **降低 24–27×** |
| 性能页 165 Hz GPU 平滑滚动 | **2.44% CPU / 5.06 MB 内存** | 5.823%（1 FPS）/ 93.75 MB | **CPU 低 2.4× / 内存低 18.5×** |
| 专用工作集（活跃 / 最小化） | **3.4–4.4 MB / 0.29 MB** | 93.75 MB | **降低 21–27×** |
| 原生支持架构与系统 | **Win 7 SP1–11（x64 / x86 / ARM64）** | Win 11（x64 / ARM64） | 全系统覆盖 |

### 四阶段启动就绪度实测

为避免仅测“弹窗时间”掩盖窗口弹出后的长时间卡顿，HyperTask 内置四阶段 QPC 启动就绪埋点（`HyperTask.exe --bench-startup <输出路径>`）：

| 阶段指标 | 含义 | **HyperTask** | **Win11 原生 `Taskmgr.exe`** |
| --- | --- | :---: | :---: |
| **TTFW** | 进程创建 → 窗口首次可见 | **33–66 ms**（含外部启动 106 ms） | 439 ms（**慢 4.2×**） |
| **TTFP** | 首帧渲染 ~395 条实时进程与内存 | **52–92 ms** | — |
| **CPU/磁盘/网络就绪** | 第 1 波并行采样：全进程 CPU/内存/磁盘/网络出数 | **81–128 ms** | — |
| **TTI** | 连续 3 次消息循环响应 `<16 ms`（真正可交互） | **228 ms** | 486 ms（**慢 2.1×**） |
| **全硬件 + GPU 就绪** | 第 2 波并行：SMBIOS、GPU/NPU、逐进程 GPU%、图标 | **511–611 ms** | — |

## 技术架构与兼容性

- **全版本 Windows x64 兼容**：采用 `-march=x86-64 -mtune=generic` 通用指令基线 + 运行时 AVX2 探测；所有 Win10+ DPI/DWM API 均通过 `GetProcAddress` 动态加载并带降级回退，兼容 **Windows 7 / 8 / 8.1 / 10 / 11（x64）**。
- **仅静态导入 8 个内置系统 DLL**：`KERNEL32.dll`、`USER32.dll`、`GDI32.dll`、`ADVAPI32.dll`、`MSIMG32.dll`、`dwmapi.dll`、`IPHLPAPI.DLL`、`msvcrt.dll`；其余系统组件（`pdh.dll`、`version.dll`、`wtsapi32.dll`、`powrprof.dll`、`wlanapi.dll`、`shell32.dll`）均按需延迟加载。
- **稳态零堆分配**：核心 NT 采样热路径稳态每帧执行 **0 次堆分配**（已由单元测试验证）。

## 替换系统任务管理器注意事项与紧急恢复

> [!IMPORTANT]
> 开启 **设置 → 常规 → 设为默认任务管理器** 之前，请先将 `HyperTask.exe` 放置到固定目录（例如 `C:\Tools\HyperTask\HyperTask.exe`），不要放在 `下载` 或临时目录。

- **正常还原**：在设置中关闭“设为默认任务管理器”开关，或以管理员身份运行 `HyperTask.exe --uninstall-replace`。
- **紧急恢复**（若开启替换后不慎移动或删除了 `HyperTask.exe`）：以管理员身份打开终端运行以下单行命令即可立即还原 Windows 原生任务管理器：
  ```powershell
  reg delete "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe" /v Debugger /f
  ```

## 命令行参数

| 参数 | 作用 |
| --- | --- |
| `/0` – `/7` | 启动后直接打开第 0（进程）至第 7（设置）页 |
| `/d`、`-m`、`--minimized` | 最小化启动 |
| `--install-replace` / `--uninstall-replace` | 安装 / 卸载 IFEO 系统任务管理器替换（需管理员权限） |
| `--force-new` | 强制开启新实例（默认单实例激活已有窗口） |
| `--bench-startup <路径>` | 运行四阶段启动就绪测试并输出 JSON 报告 |

## 从源码构建

### 环境要求
- Windows 10 / 11（x64）
- [MSYS2](https://www.msys2.org/) MinGW64 工具链：
  ```bash
  pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-binutils
  ```
- Python 3.9+（用于生成 Catppuccin 调色板、预烘焙 Lucide 图标掩码及多分辨率图标）

### 编译与测试

```powershell
# 编译 Release 便携版（build\HyperTask.exe）并运行全部 54 项单元测试
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests

# 启动程序
.\build\HyperTask.exe
```

## 开源视觉致谢

| 项目 | 许可证 | 用途 |
| --- | --- | --- |
| [`microsoft/microsoft-ui-xaml`](https://github.com/microsoft/microsoft-ui-xaml) | MIT | Fluent 2 深浅色设计规范与 Win11 原生 DWM 集成 |
| [`catppuccin/palette`](https://github.com/catppuccin/palette) | MIT | 官方 `palette.json` 编译生成 `src/theme/generated_catppuccin.hpp` |
| [`lucide-icons/lucide`](https://github.com/lucide-icons/lucide) | ISC / MIT | 29 个 SVG 图标编译为 24×24 SDF 抗锯齿掩码嵌入 `.rdata` |

## 开源协议

本项目基于 [MIT License](LICENSE) 开源。
