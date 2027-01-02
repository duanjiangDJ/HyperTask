<div align="center">

<h1><img src="docs/logo.png" width="40" align="absmiddle" alt="HyperTask" />&nbsp;HyperTask</h1>

A lightweight, single-file Windows Task Manager written in C++.

[![CI](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml/badge.svg)](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml)
[![Release](https://img.shields.io/github/v/release/duanjiangDJ/HyperTask?style=flat-square)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)

English | [简体中文](README.zh-CN.md)

</div>

HyperTask is a standalone replacement for the Windows Task Manager. It keeps the layout and workflows of the Windows 11 Task Manager, ships as a single ~550 KB executable with no installer or extra runtime dependencies, and runs on Windows 7 SP1 through Windows 11.

<p align="center">
  <img src="docs/screenshots/processes-en.png" alt="Processes" width="49%" />
  <img src="docs/screenshots/performance-disk-en.png" alt="Performance" width="49%" />
</p>
<p align="center">
  <img src="docs/screenshots/users-en.png" alt="Users" width="49%" />
  <img src="docs/screenshots/settings-en.png" alt="Settings" width="49%" />
</p>

## Download

Download the executable for your architecture from the [Releases](https://github.com/duanjiangDJ/HyperTask/releases/latest) page. These examples use v1.6.0.

- `HyperTask-v1.6.0-win-x64.exe`: 64-bit Windows (Windows 7 SP1 to Windows 11)
- `HyperTask-v1.6.0-win-x86.exe`: 32-bit Windows
- `HyperTask-v1.6.0-win-arm64.exe`: Windows on ARM64
- `SHA256SUMS.txt`: checksums for verifying downloads

**Before you run HyperTask.** The v1.6.0 executables are unsigned. We are preparing to apply for code signing through SignPath Foundation. Automatic updates are on by default and may contact GitHub on first launch. See the [Code signing policy](CODE_SIGNING.md) and [Privacy policy](PRIVACY.md).

## Features

- Full set of Task Manager tabs: Processes, Performance, App History, Startup Apps, Users, Details, and Services, with sorting on every table.
- Grouped or flat process list with collapsible multi-instance groups, native app icons, localized Windows display names, and quick search (`Ctrl+F`).
- Customizable columns (resize, drag to reorder, show/hide, values or percentages) and standard process controls (end task, restart Explorer, end process tree, efficiency mode, suspend/resume, priority, CPU affinity).
- Hardware monitoring for multi-socket CPUs, memory (SMBIOS speed, slots, and composition), multiple physical disks, multiple network adapters, multiple GPUs (selectable engine graphs and VRAM), and NPUs.
- Smooth refresh-rate-synced graphs with hover coordinates, overview summary mode, single-graph summary mode, and configurable sidebar performance metric.
- One-click replacement for Windows `taskmgr.exe` with per-entry launch routing (`Ctrl+Shift+Esc`, Taskbar menu, `Ctrl+Alt+Del`, Start button / `Win+X`, Start menu / Search, and `Win+R` / Other), title-bar Always on Top pin button, minimize to system tray, custom start page, and custom hotkeys.
- Built-in background auto-update with SHA-256 verification (protected folders may require administrator approval).
- 5 themes (Fluent Dark/Light, Catppuccin Mocha/Macchiato/Latte) with smooth theme transitions, VBlank-synced smooth scrolling and UI animations, and 4 languages (English, Simplified Chinese, Traditional Chinese, Japanese).

## Notes on Administrator privileges

To see network and disk activity by process for one session, go to **Settings → Administrator privileges** and select **Restart as administrator**. This leaves your startup settings unchanged.

Under **Startup and monitoring**, choose how HyperTask runs on future launches.

- **Standard startup (default)** runs HyperTask with your usual permissions. Some processes may show a TCP connection count or a dash instead of a network speed. Selecting this mode also removes the monitoring service or scheduled task.
- **Background monitoring service (recommended)** installs the local Windows service `HyperTaskTelemetry` with administrator approval. It reports network and disk activity to the standard window and sleeps when you close it.
- **Always run as administrator** creates the scheduled task `HyperTaskAdmin`. After approval, HyperTask starts with administrator privileges without prompting each time.

## Replacing Windows Task Manager

Keep the executable in a fixed location that only trusted administrators can modify. **Set as default Task Manager** registers HyperTask under the system `Image File Execution Options` key for `taskmgr.exe`, preserves any existing third-party association rather than overwriting it, and applies to the current Windows account (other accounts are forwarded to Windows Task Manager). Turn this switch off before moving or deleting HyperTask.

Once enabled, you can configure **Choose which task manager opens** under **Settings → General** to pick HyperTask or System native independently for `Ctrl+Shift+Esc`, Taskbar menu, `Ctrl+Alt+Del`, Start button menu / `Win+X`, Start menu / Search, and `Win+R` / Command line / Other. HyperTask also registers the on-demand scheduled task `HyperTaskNativeTaskMgr` so entries set to System native open Windows Task Manager without repeated UAC prompts.

## Removing HyperTask

1. Before moving or deleting the executable, use the same copy to turn off **Set as default Task Manager** under **Settings → General**. If you moved it, restore it to its original path first. Turning it off removes the IFEO entry and the `HyperTaskNativeTaskMgr` task. Check that `Ctrl+Shift+Esc` opens Windows Task Manager.
2. If you enabled the monitoring service or administrator startup task, select **Standard startup** under **Settings → Administrator privileges → Startup and monitoring** and approve the change. HyperTask attempts to remove the service, scheduled task, and any copy it created for them. A copy in use may remain in `%ProgramFiles%\HyperTask`.
3. After confirming those changes, exit HyperTask, including any tray instance, and delete the downloaded executable. The [privacy policy](PRIVACY.md) lists optional preferences and cache locations.

If you cannot restore the executable, ask an administrator to inspect the `Debugger` value under `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe`. Remove only that value and only if it exactly matches the quoted original HyperTask path followed by `--replaced`. Leave the key and any other program's configuration intact.

## Resource usage

Measured on Windows 11 x64 (Intel Core Ultra 7 255H, 32 GB DDR5, Intel Arc 140T GPU, Intel AI Boost NPU, ~354 processes):

| State | Working set | Private commit | CPU | Threads |
| --- | :---: | :---: | :---: | :---: |
| Processes (`--tab=0`) | 1.46 MB | 5.64 MB | 0.15% | 10 |
| Performance (`--tab=1`) | 2.95 MB | 4.29 MB | 0.07% | 6 |
| Settings (`--tab=7`) | 1.48 MB | 4.83 MB | 0.05% | 6 |
| Minimized (`--minimized`) | 1.59 MB | 3.84 MB | 0.00% | 6 |

The x64 executable is 549 KB and links only 8 built-in Windows DLLs (`KERNEL32`, `USER32`, `GDI32`, `ADVAPI32`, `MSIMG32`, `dwmapi`, `IPHLPAPI`, `msvcrt`).

## Command-line options

| Flag | Effect |
| --- | --- |
| `--tab=0` .. `--tab=7` | Open on tab 0 (Processes) through 7 (Settings) |
| `/d`, `-m`, `--minimized` | Start minimized |
| `--install-replace` / `--uninstall-replace` | Enable or disable Task Manager replacement (Admin) |
| `--install-silent-admin` / `--uninstall-silent-admin` | Create or delete the `HyperTaskAdmin` task (Admin) |
| `--install-service` / `--uninstall-service` | Install or remove the `HyperTaskTelemetry` service (Admin) |
| `--force-new` | Start a new window instead of focusing an existing instance |
| `--bench-startup <path>` | Write startup timing JSON to `<path>` |

## Building from source

Requires Windows 10/11 (x64), [MSYS2](https://www.msys2.org/) MinGW64 (`pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-binutils`), and Python 3.9+.

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests
.\build\HyperTask.exe
```

## Credits

- [microsoft/microsoft-ui-xaml](https://github.com/microsoft/microsoft-ui-xaml) (MIT): Fluent 2 color tokens
- [catppuccin/palette](https://github.com/catppuccin/palette) (MIT): Catppuccin themes
- [lucide-icons/lucide](https://github.com/lucide-icons/lucide) (ISC / MIT): UI icons

## License

[MIT](LICENSE)
