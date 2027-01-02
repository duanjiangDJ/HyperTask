<div align="center">

<h1><img src="docs/logo.png" width="40" align="absmiddle" alt="HyperTask" />&nbsp;HyperTask</h1>

使用 C++ 编写的轻量级单文件 Windows 任务管理器。

[![CI](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml/badge.svg)](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml)
[![Release](https://img.shields.io/github/v/release/duanjiangDJ/HyperTask?style=flat-square)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)

[English](README.md) | 简体中文

</div>

HyperTask 是一个独立可执行的 Windows 任务管理器替代工具。界面与交互延续 Windows 11 任务管理器的布局习惯，体积约 550 KB，无需安装和额外运行库，支持 Windows 7 SP1 至 Windows 11。

<p align="center">
  <img src="docs/screenshots/processes-zh.png" alt="进程页面" width="49%" />
  <img src="docs/screenshots/performance-disk-zh.png" alt="性能页面" width="49%" />
</p>
<p align="center">
  <img src="docs/screenshots/users-zh.png" alt="用户页面" width="49%" />
  <img src="docs/screenshots/settings-zh.png" alt="设置页面" width="49%" />
</p>

## 下载

在 [Releases](https://github.com/duanjiangDJ/HyperTask/releases/latest) 页面下载对应架构的可执行文件。以下以 v1.6.0 为例。

- `HyperTask-v1.6.0-win-x64.exe`：64 位 Windows（Windows 7 SP1 至 Windows 11）
- `HyperTask-v1.6.0-win-x86.exe`：32 位 Windows
- `HyperTask-v1.6.0-win-arm64.exe`：Windows on ARM64
- `SHA256SUMS.txt`：文件 SHA-256 校验表

**运行前须知。** v1.6.0 尚未签名。项目正在准备申请 SignPath Foundation 代码签名服务。自动更新默认开启，首次启动可能连接 GitHub。详见 [Code signing policy](CODE_SIGNING.md)（代码签名政策）和[隐私政策](PRIVACY.md#中文说明)。

## 功能

- 完整的任务管理器页面：进程、性能、应用历史记录、启动应用、用户、详细信息与服务，所有表格均支持按列排序。
- 进程列表支持分组与平铺视图、多实例折叠、原生应用图标、本地化名称显示以及快捷搜索（`Ctrl+F`）。
- 表格支持调整列宽、拖拽调序、自定义显示列和数值/百分比切换；支持结束任务、重启资源管理器、结束进程树、效率模式、挂起/恢复、优先级和 CPU 相关性等操作。
- 性能监控覆盖多路 CPU（总体/逻辑处理器视图、频率与缓存）、内存（SMBIOS 频率、插槽与组合条）、多块物理硬盘（活动时间与读写速率双图）、多张网卡、多块 GPU（引擎切换与显存）以及 NPU。
- 支持按显示器刷新率平滑滚动的实时曲线、鼠标悬停查看时间与数值坐标、概览与单硬件图形摘要视图，以及可自定义的侧栏性能指标。
- 支持一键替换系统自带任务管理器并按入口单独选择打开 HyperTask 或系统原生（`Ctrl+Shift+Esc`、任务栏右键菜单、`Ctrl+Alt+Del`、开始图标右键 / `Win+X`、开始菜单 / 搜索、`Win+R` / 命令行 / 其他入口），另有标题栏置顶按钮、最小化到系统托盘、自定义起始页与快捷键。
- 支持后台静默检查与下载更新（SHA-256 校验，写入受保护目录可能需要管理员批准）。
- 内置 5 套主题（Fluent 深浅色、Catppuccin 三色，支持平滑过渡）、与显示器刷新率同步的平滑滚动和界面动画，以及 4 种界面语言（简体中文、繁體中文、English、日本語，默认跟随系统）。

## 权限说明

如果只想临时查看各进程的网速和磁盘读写速率，请在 **设置 → 管理员权限** 中选择 **以管理员身份重启**。这不会更改下次启动的设置。

在 **启动与监控方式** 中，你可以选择以下任一选项。

- **普通启动（默认）** 使用当前用户权限运行。部分进程可能只显示 TCP 连接数或横线。切换回普通启动时，HyperTask 会移除已安装的监控服务或计划任务。
- **后台监控服务（推荐）** 经管理员确认后安装本机服务 `HyperTaskTelemetry`。使用普通权限也能查看各进程的网络和磁盘数据，关闭窗口后服务自动休眠。
- **始终以管理员身份启动** 经管理员确认后创建计划任务 `HyperTaskAdmin`。以后每次打开 HyperTask 都会使用管理员权限，无需重复确认。

## 替换系统任务管理器

先将程序放在只有受信任的管理员可以修改的固定目录。**设为默认任务管理器** 会通过系统 `Image File Execution Options` 注册 `taskmgr.exe` 关联，若检测到已有其他第三方关联会保留原配置而不覆盖，且仅对当前 Windows 账户生效（其他账户会自动转发至系统原生任务管理器）。移动或删除程序前请务必先关闭此开关。

启用后，可在 **设置 → 常规 → 手动设置系统入口** 中为 `Ctrl+Shift+Esc`、任务栏右键菜单、`Ctrl+Alt+Del`、开始图标右键 / `Win+X`、开始菜单 / 搜索以及 `Win+R` / 命令行 / 其他入口分别选择打开 HyperTask 或系统原生。开启替换时还会注册按需计划任务 `HyperTaskNativeTaskMgr`，使选择「系统原生」的入口无需重复弹出 UAC 即可打开 Windows 任务管理器。

## 移除 HyperTask

1. 移动或删除程序前，使用启用替换时的那份程序，在 **设置 → 常规** 中关闭 **设为默认任务管理器**。如果已经移动了程序，先将它放回原路径。关闭时会一并移除 IFEO 关联与 `HyperTaskNativeTaskMgr` 计划任务。确认 `Ctrl+Shift+Esc` 可以打开 Windows 任务管理器。
2. 如果启用了后台监控服务或管理员启动任务，请在 **设置 → 管理员权限 → 启动与监控方式** 中选择 **普通启动** 并批准更改。HyperTask 会尝试移除服务、计划任务以及为此创建的程序副本。正在使用的副本可能保留在 `%ProgramFiles%\HyperTask`。
3. 确认已撤销上述设置后，完全退出 HyperTask（包括托盘中的实例），再删除下载的程序。可选的清理位置见[隐私政策](PRIVACY.md#中文说明)。

如果无法恢复原路径，请让管理员检查 `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe` 下的 `Debugger` 值。只有确认该值正好是带引号的原 HyperTask 完整路径和 `--replaced` 参数时，才可移除该值。不要删除整个键或其他程序的配置。

## 资源占用

测试环境：Windows 11 x64，Intel Core Ultra 7 255H，32 GB DDR5，Intel Arc 140T GPU，Intel AI Boost NPU，后台约 354 个进程：

| 页面状态 | 工作集 | 私有提交 | CPU | 线程 |
| --- | :---: | :---: | :---: | :---: |
| 进程页（`--tab=0`） | 1.46 MB | 5.64 MB | 0.15% | 10 |
| 性能页（`--tab=1`） | 2.95 MB | 4.29 MB | 0.07% | 6 |
| 设置页（`--tab=7`） | 1.48 MB | 4.83 MB | 0.05% | 6 |
| 最小化（`--minimized`） | 1.59 MB | 3.84 MB | 0.00% | 6 |

x64 单文件体积 549 KB，仅静态链接 8 个 Windows 系统自带 DLL（`KERNEL32`、`USER32`、`GDI32`、`ADVAPI32`、`MSIMG32`、`dwmapi`、`IPHLPAPI`、`msvcrt`）。

## 命令行参数

| 参数 | 说明 |
| --- | --- |
| `--tab=0` .. `--tab=7` | 启动后打开第 0（进程）至第 7（设置）页 |
| `/d`、`-m`、`--minimized` | 最小化启动 |
| `--install-replace` / `--uninstall-replace` | 开启或取消系统任务管理器替换（需管理员） |
| `--install-silent-admin` / `--uninstall-silent-admin` | 创建或删除 `HyperTaskAdmin` 计划任务（需管理员） |
| `--install-service` / `--uninstall-service` | 安装或卸载 `HyperTaskTelemetry` 后台监控服务（需管理员） |
| `--force-new` | 强制开启新实例 |
| `--bench-startup <路径>` | 输出启动耗时 JSON 到指定文件 |

## 从源码构建

环境要求：Windows 10/11（x64）、[MSYS2](https://www.msys2.org/) MinGW64（`pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-binutils`）和 Python 3.9+。

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests
.\build\HyperTask.exe
```

## 致谢

- [microsoft/microsoft-ui-xaml](https://github.com/microsoft/microsoft-ui-xaml)（MIT）：Fluent 2 配色
- [catppuccin/palette](https://github.com/catppuccin/palette)（MIT）：Catppuccin 主题色板
- [lucide-icons/lucide](https://github.com/lucide-icons/lucide)（ISC / MIT）：界面图标

## 许可证

[MIT](LICENSE)
