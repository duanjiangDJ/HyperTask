<div align="center">

<h1><img src="docs/logo.png" width="40" align="absmiddle" alt="HyperTask" />&nbsp;HyperTask</h1>

A native C++23 Windows Task Manager replacement in a single ~550 KB executable.

[![CI](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml/badge.svg)](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml)
[![Release](https://img.shields.io/github/v/release/duanjiangDJ/HyperTask?style=flat-square)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)

English | [简体中文](README.zh-CN.md)

</div>

HyperTask is a standalone replacement for the Windows Task Manager written directly against the Win32 GDI and NT kernel APIs. It has no external runtime dependencies, runs on Windows 7 SP1 through Windows 11 (x64, x86, and ARM64), and uses a fraction of the memory and CPU of the stock `Taskmgr.exe`.

<p align="center">
  <img src="docs/screenshots/processes-en.png" alt="Processes tab" width="49%" />
  <img src="docs/screenshots/performance-disk-en.png" alt="Performance tab" width="49%" />
</p>
<p align="center">
  <img src="docs/screenshots/users-en.png" alt="Users tab" width="49%" />
  <img src="docs/screenshots/settings-en.png" alt="Settings tab" width="49%" />
</p>

## Download

Grab the single executable for your architecture from the [Releases](https://github.com/duanjiangDJ/HyperTask/releases/latest) page and run it directly. No installer or runtime package is needed.

- `HyperTask-win-x64.exe` for standard 64-bit Windows PCs (Windows 7 SP1 through Windows 11)
- `HyperTask-win-x86.exe` for 32-bit Windows systems
- `HyperTask-win-arm64.exe` for native Windows on ARM devices
- `SHA256SUMS.txt` for verifying downloaded files

## What it does

### Processes

- Groups multi-instance processes and helper child tasks in both Grouped and Flat modes, with native 16x16 app icons and localized Windows display names.
- Shows per-process CPU, private working set memory, disk I/O, network, and GPU usage with optional percentage display.
- Supports independent column width resizing, drag-to-reorder columns, column visibility toggles, search (`Ctrl+F`), and full process actions (End Task, Restart Explorer, End Process Tree, Efficiency Mode, Suspend/Resume, Priority, CPU Affinity, Open File Location, Properties).

### Performance

- Supports multiple physical disks, multiple network adapters, multiple GPUs, multi-socket CPUs, and NPUs.
- CPU view switches between overall utilization and a logical-processor grid, with live clock speed and L1/L2/L3 cache sizes.
- Memory view reads speed, slot count, and form factor from SMBIOS alongside a live composition bar.
- Disk view pairs an Active Time chart with a Read/Write throughput chart, average response time, and per-drive volume usage.
- GPU view lets you pick any hardware engine (3D, Copy, Video Decode, Video Processing, Compute, and others) in a 2x2 grid alongside dedicated and shared memory. On 64-bit Windows 8 and newer, GPU and NPU metrics come directly from `gdi32.dll` (`D3DKMT`) without loading `pdh.dll`.
- Hovering any chart shows a crosshair with exact time and values. Double-click or right-click to switch into Overview or single-graph Summary views.
- Smooth scrolling charts sync to your monitor refresh rate using hardware Direct2D when a GPU is available and fall back to GDI when it is not. Holding `F5` refreshes cleanly without `0% / 50% / 100%` stepping.

### Other tabs and settings

- App History, Startup Apps (`StartupApproved\Run`), Users (expandable per-user process tree), Details (10 columns), and Services (Start/Stop/Restart), all with sortable columns.
- Built-in silent background updater that checks GitHub Releases, verifies `SHA256SUMS.txt`, and swaps the binary on the next launch.
- Title-bar pin button for Always on Top, minimize to tray, custom keyboard shortcuts, custom default start page, 5 themes (Fluent Dark/Light and Catppuccin Mocha/Macchiato/Latte), and 4 languages (Simplified Chinese, Traditional Chinese, English, Japanese) that follow your Windows UI language by default.

## Administrator privileges

HyperTask runs fine as a standard user. However, Windows restricts two kernel telemetry streams to elevated processes:

- Per-process network throughput (both TCP and UDP/QUIC) and physical disk I/O come from a private kernel ETW session when running as Administrator.
- Without elevation, the Processes tab falls back to showing active TCP connection counts per process and offers a one-click prompt to relaunch as Administrator.

If you want full telemetry without clicking through UAC every time, enable **Silent Admin launch** in Settings. It registers an on-demand scheduled task (`HyperTaskAdmin`) with no background service left running when HyperTask is closed.

## Replacing Windows Task Manager

Put `HyperTask.exe` in a permanent folder (such as `C:\Tools\HyperTask\HyperTask.exe`) before enabling **Set as default Task Manager** in Settings. HyperTask registers itself under the standard Windows IFEO `Debugger` key for `taskmgr.exe`, so `Ctrl+Shift+Esc`, `Ctrl+Alt+Del`, and taskbar right-click open HyperTask instead.

To restore the default Windows Task Manager, turn the switch off in Settings or run `HyperTask.exe --uninstall-replace` as Administrator. If you moved or deleted `HyperTask.exe` while replacement was enabled, run this in an elevated PowerShell or Command Prompt:

```powershell
reg delete "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe" /v Debugger /f
```

## Footprint

Measured on Windows 11 x64 (Intel Core Ultra 7 255H, 32 GB DDR5, Intel Arc 140T GPU, Intel AI Boost NPU, ~354 running processes):

| View | Working set | Private commit | CPU | Threads |
| --- | :---: | :---: | :---: | :---: |
| Processes (`--tab=0`) | 1.46 MB | 5.64 MB | 0.15% | 10 |
| Performance (`--tab=1`, smooth charts on) | 2.95 MB | 4.29 MB | 0.07% | 6 |
| Settings (`--tab=7`) | 1.48 MB | 4.83 MB | 0.05% | 6 |
| Minimized (`--minimized`) | 1.59 MB | 3.84 MB | 0.00% | 6 |

The x64 binary is 549 KB and statically imports only 8 built-in Windows DLLs (`KERNEL32`, `USER32`, `GDI32`, `ADVAPI32`, `MSIMG32`, `dwmapi`, `IPHLPAPI`, `msvcrt`). Optional libraries such as `d2d1.dll`, `winhttp.dll`, `version.dll`, `wtsapi32.dll`, `wlanapi.dll`, and `shell32.dll` load on demand.

## Command-line flags

| Flag | Description |
| --- | --- |
| `--tab=0` .. `--tab=7` | Start directly on tab 0 (Processes) through 7 (Settings) |
| `/d`, `-m`, `--minimized` | Start minimized |
| `--install-replace` / `--uninstall-replace` | Enable or disable Task Manager IFEO replacement (Admin) |
| `--install-silent-admin` / `--uninstall-silent-admin` | Create or remove the on-demand `HyperTaskAdmin` task (Admin) |
| `--force-new` | Open a new instance instead of focusing an existing window |
| `--bench-startup <path>` | Measure startup timings and write JSON to `<path>` |

## Building from source

Requirements:

- Windows 10 or 11 (x64)
- [MSYS2](https://www.msys2.org/) with MinGW64 (`pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-binutils`)
- Python 3.9+ (used by `scripts/gen_design_assets.py` to pack palettes, icons, and translations)

Build and run unit tests:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests
.\build\HyperTask.exe
```

## Credits

- [microsoft/microsoft-ui-xaml](https://github.com/microsoft/microsoft-ui-xaml) (MIT): Fluent 2 light and dark color tokens.
- [catppuccin/palette](https://github.com/catppuccin/palette) (MIT): Catppuccin color palettes compiled into `src/theme/generated_catppuccin.hpp`.
- [lucide-icons/lucide](https://github.com/lucide-icons/lucide) (ISC / MIT): 30 UI icons baked into compact alpha masks.

## License

[MIT](LICENSE)
