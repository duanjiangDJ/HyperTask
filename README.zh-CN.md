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

在 [Releases](https://github.com/duanjiangDJ/HyperTask/releases/latest) 页面下载对应架构的可执行文件直接运行即可：

- `HyperTask-win-x64.exe`：64 位 Windows（Windows 7 SP1 至 Windows 11）
- `HyperTask-win-x86.exe`：32 位 Windows
- `HyperTask-win-arm64.exe`：Windows on ARM64
- `SHA256SUMS.txt`：文件 SHA-256 校验表

## 功能

- 完整的任务管理器页面：进程、性能、应用历史记录、启动应用、用户、详细信息与服务，所有表格均支持按列排序。
- 进程列表支持分组与平铺视图、多实例折叠、原生应用图标、本地化名称显示以及快捷搜索（`Ctrl+F`）。
- 表格支持调整列宽、拖拽调序、自定义显示列和数值/百分比切换；支持结束任务、重启资源管理器、结束进程树、效率模式、挂起/恢复、优先级和 CPU 相关性等操作。
- 性能监控覆盖多路 CPU（总体/逻辑处理器视图、频率与缓存）、内存（SMBIOS 频率、插槽与组合条）、多块物理硬盘（活动时间与读写速率双图）、多张网卡、多块 GPU（引擎切换与显存）以及 NPU。
- 支持按显示器刷新率平滑滚动的实时曲线、鼠标悬停查看时间与数值坐标，以及概览摘要和单硬件图形摘要视图。
- 支持一键替换系统自带任务管理器、标题栏置顶按钮、最小化到系统托盘、自定义起始页与快捷键。
- 支持后台静默检查与下载更新（SHA-256 校验，下次启动自动完成替换）。
- 内置 5 套主题（Fluent 深浅色、Catppuccin 三色）与 4 种界面语言（简体中文、繁體中文、English、日本語，默认跟随系统）。

## 权限说明

普通用户权限即可使用 HyperTask。不过 Windows 将完整的逐进程网络速率（TCP 与 UDP/QUIC）和物理磁盘 I/O 限制为管理员权限可见；普通权限下只能读取系统已开启统计的部分 TCP 连接速率，其余进程显示当前活跃 TCP 连接数，并在进程页顶部给出可关闭或选择「不再提示」的一键提权提示。

「设置 → 管理员权限」中分为「仅本次管理员重启」以及以下两种互斥的长期方案（二选一）：

- **后台采集服务**：手动开启并经弹窗确认后注册本地服务 `HyperTaskTelemetry`，仅在 HyperTask 窗口打开时采集逐进程网络与磁盘 I/O，通过只读共享内存提供给普通权限窗口；窗口关闭后自动休眠，不占 CPU。
- **静默管理员启动**：创建按需触发的计划任务（`HyperTaskAdmin`），仅在启动 HyperTask 时以管理员身份拉起。

## 替换系统任务管理器

开启「设置 → 常规 → 设为默认任务管理器」前，请先将 `HyperTask.exe` 放到固定目录（如 `C:\Tools\HyperTask\HyperTask.exe`）。开启后，`Ctrl+Shift+Esc`、`Ctrl+Alt+Del` 和任务栏右键菜单都会直接打开 HyperTask。

如需还原，在设置中关闭该开关，或以管理员身份运行 `HyperTask.exe --uninstall-replace`。如果误删或移动了程序导致无法打开任务管理器，在管理员终端执行以下命令即可恢复：

```powershell
reg delete "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe" /v Debugger /f
```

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
| `--install-service` / `--uninstall-service` | 安装或卸载 `HyperTaskTelemetry` 后台采集服务（需管理员） |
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
