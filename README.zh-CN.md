<div align="center">

<h1><img src="docs/logo.png" width="40" align="absmiddle" alt="HyperTask" />&nbsp;HyperTask</h1>

原生 C++23 编写的 Windows 任务管理器替代品，单文件约 550 KB。

[![CI](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml/badge.svg)](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml)
[![Release](https://img.shields.io/github/v/release/duanjiangDJ/HyperTask?style=flat-square)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)

[English](README.md) | 简体中文

</div>

HyperTask 直接基于 Win32 GDI 和 Windows NT 内核接口实现，不依赖任何第三方运行库，支持 Windows 7 SP1 到 Windows 11 的 x64、x86 与 ARM64 机器。打开即用，日常内存和 CPU 占用远低于系统自带的 `Taskmgr.exe`。

<p align="center">
  <img src="docs/screenshots/processes-zh.png" alt="进程页面" width="49%" />
  <img src="docs/screenshots/performance-disk-zh.png" alt="性能页面" width="49%" />
</p>
<p align="center">
  <img src="docs/screenshots/users-zh.png" alt="用户页面" width="49%" />
  <img src="docs/screenshots/settings-zh.png" alt="设置页面" width="49%" />
</p>

## 下载使用

前往 [Releases](https://github.com/duanjiangDJ/HyperTask/releases/latest) 页面下载对应架构的单个 `.exe` 文件直接运行，无需安装或解压：

- `HyperTask-win-x64.exe`：常见的 64 位 Windows 电脑（Windows 7 SP1 至 Windows 11）
- `HyperTask-win-x86.exe`：32 位 Windows 系统
- `HyperTask-win-arm64.exe`：原生 Windows on ARM 设备
- `SHA256SUMS.txt`：各发布文件的 SHA-256 校验值

## 主要功能

### 进程

- 在分组和平铺两种视图下均可自动合并多实例及子进程，显示原生 16x16 应用图标与系统本地化名称（如“桌面窗口管理器”“Windows 资源管理器”）。
- 实时统计每个进程的 CPU、内存（专用工作集）、磁盘、网络和 GPU 占用，支持数值与百分比切换。
- 支持独立调整列宽、拖拽重排列顺序、隐藏或显示指定列、`Ctrl+F` 搜索，以及结束任务、重启资源管理器、结束进程树、效率模式（EcoQoS）、挂起/恢复、优先级、CPU 相关性、打开文件位置和属性等常用操作。

### 性能

- 支持多块物理硬盘、多张网卡、多块 GPU、多路 CPU 以及 NPU。
- CPU 页面支持总体视图与逻辑处理器网格切换，附带实时频率和 L1/L2/L3 缓存信息。
- 内存页面通过 SMBIOS 读取真实频率、插槽数与规格，并展示内存组合条。
- 磁盘页面包含活动时间主图与读写速率副图、平均响应时间及各分区容量。
- GPU 页面支持在四宫格中自由选择任意硬件引擎（3D、Copy、Video Decode、Video Processing、Compute 等）并查看专用/共享显存。在 64 位 Windows 8 及以上系统直接通过 `gdi32.dll`（`D3DKMT`）读取 GPU 与 NPU 数据，无需加载 `pdh.dll`。
- 鼠标悬停在任意曲线上可查看精确时间与数值坐标；双击或右键可切入概览摘要或单硬件图形摘要视图。
- 曲线按显示器刷新率平滑推进，有独立或集成显卡时自动使用 Direct2D 硬件绘制，无 GPU 环境下自动回退 GDI。长按 `F5` 连续刷新时曲线保持平滑，不会出现 `0% / 50% / 100%` 跳变。

### 其他页面与设置

- 应用历史记录、启动应用（读写 `StartupApproved\Run`）、用户（可展开进程树）、详细信息（10 列）与服务管理（启动/停止/重启），全部支持点击表头排序。
- 内置后台静默自动更新，定期检查 GitHub Releases、校验 `SHA256SUMS.txt`，下载完成后在下次启动时自动替换。
- 标题栏右上角提供始终置顶图钉按钮，另支持最小化到托盘、自定义快捷键、自定义启动页、5 套主题（Fluent 深浅色与 Catppuccin 三色）以及 4 种语言（简体中文、繁體中文、English、日本語，默认跟随系统）。

## 关于管理员权限

HyperTask 以普通用户权限即可正常使用。不过 Windows 将两类逐进程内核统计限制为管理员可见：

- 以管理员运行时，HyperTask 通过独立的内核 ETW 会话获取每个进程的真实网络速率（同时覆盖 TCP 与 UDP/QUIC）以及落盘物理磁盘 I/O。
- 普通权限下，进程页的网络列会降级显示各进程当前的活跃 TCP 连接数，并在顶部提供一键以管理员身份重启的入口。

如果希望每次打开都具备完整监控又不想反复点 UAC 弹窗，可以在「设置 → 管理员权限」里开启 **静默管理员启动**。该选项只注册一个按需触发的计划任务（`HyperTaskAdmin`），关闭程序后后台不会残留任何常驻服务。

## 替换系统任务管理器与恢复方法

开启「设置 → 常规 → 设为默认任务管理器」前，请先把 `HyperTask.exe` 放到固定目录（例如 `C:\Tools\HyperTask\HyperTask.exe`），不要放在下载目录或临时目录。开启后会通过 Windows 标准的 IFEO `Debugger` 注册表项接管 `Ctrl+Shift+Esc`、`Ctrl+Alt+Del` 和任务栏右键入口。

如需恢复系统自带任务管理器，在设置里关闭开关或以管理员运行 `HyperTask.exe --uninstall-replace` 即可。如果开启替换后不慎移动或删除了 `HyperTask.exe`，以管理员身份打开 PowerShell 或命令提示符执行下面这行命令即可恢复：

```powershell
reg delete "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe" /v Debugger /f
```

## 实测资源占用

测试环境：Windows 11 x64，Intel Core Ultra 7 255H，32 GB DDR5，Intel Arc 140T GPU，Intel AI Boost NPU，后台约 354 个进程：

| 页面状态 | 工作集（WS） | 私有提交内存 | CPU | 线程数 |
| --- | :---: | :---: | :---: | :---: |
| 进程页（`--tab=0`） | 1.46 MB | 5.64 MB | 0.15% | 10 |
| 性能页（`--tab=1`，开启平滑曲线） | 2.95 MB | 4.29 MB | 0.07% | 6 |
| 设置页（`--tab=7`） | 1.48 MB | 4.83 MB | 0.05% | 6 |
| 最小化（`--minimized`） | 1.59 MB | 3.84 MB | 0.00% | 6 |

x64 单文件体积为 549 KB，仅静态链接 8 个系统自带 DLL（`KERNEL32`、`USER32`、`GDI32`、`ADVAPI32`、`MSIMG32`、`dwmapi`、`IPHLPAPI`、`msvcrt`），其余组件（如 `d2d1.dll`、`winhttp.dll`、`version.dll`、`wtsapi32.dll`、`wlanapi.dll`、`shell32.dll`）均在需要时动态加载。

## 命令行参数

| 参数 | 说明 |
| --- | --- |
| `--tab=0` .. `--tab=7` | 启动后直接打开第 0（进程）到第 7（设置）页 |
| `/d`、`-m`、`--minimized` | 启动后最小化 |
| `--install-replace` / `--uninstall-replace` | 开启或关闭系统任务管理器 IFEO 替换（需管理员权限） |
| `--install-silent-admin` / `--uninstall-silent-admin` | 创建或删除按需计划任务 `HyperTaskAdmin`（需管理员权限） |
| `--force-new` | 强制开启新窗口（默认激活已有实例） |
| `--bench-startup <路径>` | 记录启动耗时并输出 JSON 到指定路径 |

## 从源码编译

需要：

- Windows 10 或 11（x64）
- [MSYS2](https://www.msys2.org/) MinGW64 工具链（`pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-binutils`）
- Python 3.9+（`scripts/gen_design_assets.py` 用于生成配色表、图标掩码和多语言数据）

编译 Release 版本并运行单元测试：

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests
.\build\HyperTask.exe
```

## 开源致谢

- [microsoft/microsoft-ui-xaml](https://github.com/microsoft/microsoft-ui-xaml)（MIT）：Fluent 2 深浅色设计配色。
- [catppuccin/palette](https://github.com/catppuccin/palette)（MIT）：Catppuccin 调色板，编译生成至 `src/theme/generated_catppuccin.hpp`。
- [lucide-icons/lucide](https://github.com/lucide-icons/lucide)（ISC / MIT）：30 个界面图标，预烘焙为紧凑的透明蒙版。

## 许可证

基于 [MIT](LICENSE) 协议开源。
