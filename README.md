<div align="center">

<h1><img src="docs/logo.png" width="42" align="absmiddle" alt="HyperTask Logo" />&nbsp; HyperTask</h1>

**An ultra-lightweight, standalone, pure-native C++23 remake of the Windows 11 Task Manager.**

[![Build, Test & Release](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml/badge.svg)](https://github.com/duanjiangDJ/HyperTask/actions/workflows/ci-release.yml)
[![Latest Release](https://img.shields.io/github/v/release/duanjiangDJ/HyperTask?style=flat-square&color=0078D4)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![Binary Size](https://img.shields.io/badge/standalone%20exe-533%20KB-2ea043?style=flat-square)](#benchmarks)
[![Architectures](https://img.shields.io/badge/Windows%207--11-x64%20%7C%20x86%20%7C%20ARM64-0078D4?style=flat-square)](https://github.com/duanjiangDJ/HyperTask/releases/latest)
[![Runtime RAM](https://img.shields.io/badge/Private%20WS-~3.4%E2%80%934.4%20MB-2ea043?style=flat-square)](#benchmarks)
[![Dependencies](https://img.shields.io/badge/external%20DLLs-0-blue?style=flat-square)](#architecture)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow?style=flat-square)](LICENSE)

English | [简体中文](README.zh-CN.md)

</div>

---

HyperTask reimplements the Windows 11 Task Manager from scratch using **pure Win32 GDI + Windows NT Kernel APIs** (`NtQuerySystemInformation`, SMBIOS, raw PDH, TCP EStats, SCM, WTS) with **lazy hardware GPU Direct2D chart acceleration** (auto-falling back to CPU GDI on machines without a GPU). It ships as **direct single-file executables for Windows x64, 32-bit x86, and native ARM64** (~536 KB, zero external runtime DLLs), running out of the box on **every Windows 7 SP1 through Windows 11 PC** while consuming roughly **22–27× less RAM and CPU** than the built-in Windows 11 Task Manager.

<p align="center">
  <img src="docs/screenshots/processes-en.png" alt="HyperTask Processes View (English)" width="49%" />
  <img src="docs/screenshots/performance-disk-en.png" alt="HyperTask Performance Disk Dual-Chart with Hover Crosshair (English)" width="49%" />
</p>
<p align="center">
  <img src="docs/screenshots/users-en.png" alt="HyperTask Users Process Tree View (English)" width="49%" />
  <img src="docs/screenshots/settings-en.png" alt="HyperTask Fluent 2 Settings (English)" width="49%" />
</p>

## Key Features

- **Processes**
  - Real 16×16 native application icons (extracted via `user32!PrivateExtractIconsW`, zero `shell32.dll` overhead) and localized Windows MUI friendly names (`Desktop Window Manager`, `Windows Explorer`, etc.).
  - Collapsible multi-process & child-task grouping in **both** Grouped (`Apps` / `Background processes` / `Windows processes`) and Flat sort modes, with configurable default expand/collapse state.
  - Per-process **CPU%**, **Memory (Private Working Set)**, **Disk I/O**, **Network (TCPv4 + TCPv6 EStats)**, and **GPU% (PDH)** with Windows 11 heatmap cell shading.
  - Independent left-column resizing, drag-and-drop column reordering, customizable column visibility, and Values vs. Percentages (`资源值`) display modes.
  - Full actions: End Task, Restart Explorer, End Process Tree, Efficiency Mode (Win11 EcoQoS), Suspend/Resume, Priority, Set CPU Affinity, Open File Location, File Properties, Online Search, and Run New Task.
- **Performance**
  - 3-line hardware cards covering **CPU** (live GHz, L1/L2/L3 cache, Overall vs. Logical Processors grid), **Memory** (SMBIOS Type 17 MT/s speed, slots, form factor, composition bar), **Disk** (Primary **Active Time %** chart + Secondary **Read/Write Transfer Rate** chart with auto-scaling + Average Response Time + local volumes), **Network** (Wi-Fi SSID / Ethernet, link speed, IPv4), **GPU 0** (2×2 selectable PDH engine quads: 3D/Copy/Decode/Processing/Compute + VRAM), and **NPU 0**.
  - **Interactive Hover Crosshair & Live Coordinates**: hover any chart (including individual logical CPU core graphs) to inspect exact timestamp and curve values.
  - **Dual Summary Views**: compact Overview Summary and Single-Hardware Live Graph Summary (double-click or right-click).
  - **Display-Refresh-Rate Smooth Scrolling Charts (GPU + Auto CPU Fallback)**: Hardware VBlank (`DwmFlush`) constant-speed chart gliding at 60/120/144/165/240 Hz; automatically uses lazy hardware Direct2D (`D2D1_RENDER_TARGET_TYPE_HARDWARE`) when a GPU is available and seamlessly falls back to pure CPU GDI when no GPU is present (toggleable in Settings, ON by default).
  - **True 30 Hz All-Subsystem Rapid-Refresh (`F5`) Anti-Quantization**: `>=350 ms` zero-allocation raw sliding baseline rings (`NtQuerySystemInformation`, raw `PdhGetRawCounter*`, and staggered TCP EStats anchors) across **CPU, Disk Active/RW, Network, GPU engines, NPU, and per-process telemetry** — silky-smooth 30 Hz curves with zero flat stair-steps and zero `0% / 50% / 100%` stepping.
- **App History, Startup Apps, Users, Details & Services**
  - Clickable column sorting across **all** tabs (`▲` / `▼`).
  - **Users** tab mirrors the Processes table layout with expandable per-user process trees and aggregated resource totals.
  - Real `StartupApproved\Run` enable/disable toggles, full SCM service Start/Stop/Restart, and 10-column expert Details view.
- **Settings & System Integration**
  - **One-Click Replace Windows Task Manager**: takes over `Ctrl+Shift+Esc`, `Ctrl+Alt+Del`, Taskbar right-click, `Win+X`, and `taskmgr.exe` CLI flags (`/0`..`/7`, `/d`) via official Windows IFEO (`Debugger` registry key), with clean one-click restore.
  - **Multi-Language UI**: automatically follows Windows UI language with instant live switching across **简体中文**, **繁體中文**, **English**, and **日本語**.
  - **5 Built-in Themes**: Fluent 11 Dark, Fluent 11 Light, Catppuccin Mocha, Catppuccin Macchiato, and Catppuccin Latte.
  - **Customizable Default Start Page**, **Customizable Keyboard Shortcuts**, smooth cubic-bezier page/hardware/sidebar animations (**0 KB retained idle RAM**), Always on Top, and Minimize to System Tray.

## Benchmarks

Measured on the same Windows 11 x64 system (Intel Core Ultra 7 255H, 16 logical cores, 32 GB DDR5-5600, Intel Arc 140T GPU, Intel AI Boost NPU, ~392–398 live processes):

### Steady-State Footprint & Disk Size

| Metric | **HyperTask v1.4.0** | **Windows 11 `Taskmgr.exe`** | Ratio |
| --- | :---: | :---: | :---: |
| Standalone Executable Size (x64) | **536.5 KB** | 5,791.3 KB | **10.8× smaller** |
| Loaded DLL Modules (Processes tab) | **63** (8 static OS DLLs) | 157 | **2.5× fewer** |
| Steady-State CPU (Processes tab) | **0.21–0.24%** | 5.823% | **~24–27× lower** |
| 165 Hz Smooth GPU Performance Tab | **2.44% CPU / 5.06 MB RAM** | 5.823% (1 FPS) / 93.75 MB | **2.4× CPU / 18.5× RAM** |
| Private Working Set (Active / Minimized) | **3.4–4.4 MB / 0.29 MB** | 93.75 MB | **~21–27× lower** |
| Native Architectures & OS | **Win 7 SP1–11 (x64 / x86 / ARM64)** | Win 11 (x64 / ARM64) | Universal |

### 4-Stage Startup Readiness

Because merely measuring window pop-in hides post-window UI freezes, HyperTask instruments four progressive milestones (`HyperTask.exe --bench-startup <file>`):

| Milestone | Description | **HyperTask** | **Win11 `Taskmgr.exe`** |
| --- | --- | :---: | :---: |
| **TTFW** | Process spawn → first visible window | **33–66 ms** (106 ms ext.) | 439 ms (**4.2× slower**) |
| **TTFP** | First painted frame with all ~395 processes & Memory | **52–92 ms** | — |
| **CPU / Disk / Net Live** | Parallel Wave 1: live CPU%, Memory, Disk & per-PID Net | **81–128 ms** | — |
| **TTI** | Consecutive `<16 ms` UI message loop responsiveness | **228 ms** | 486 ms (**2.1× slower**) |
| **All HW + GPU Live** | Parallel Wave 2: SMBIOS, GPU/NPU PDH, per-PID GPU%, icons | **511–611 ms** | — |

## Architecture & Compatibility

- **Universal x86-64 Compatibility**: Compiled with `-march=x86-64 -mtune=generic` plus runtime `__builtin_cpu_supports("avx2")` dispatch; Win10+ DPI/DWM APIs are dynamically resolved via `GetProcAddress` with clean fallbacks for **Windows 7 / 8 / 8.1 / 10 / 11 (x64)**.
- **8 Built-in OS Static Imports Only**: `KERNEL32.dll`, `USER32.dll`, `GDI32.dll`, `ADVAPI32.dll`, `MSIMG32.dll`, `dwmapi.dll`, `IPHLPAPI.DLL`, `msvcrt.dll`. Heavy optional DLLs (`pdh.dll`, `version.dll`, `wtsapi32.dll`, `powrprof.dll`, `wlanapi.dll`, `shell32.dll`) are loaded strictly on demand.
- **Zero-Allocation Hot Path**: Steady-state NT telemetry ticks perform **0 heap allocations** (verified by unit tests).

## Replacing Windows Task Manager (Safety & Recovery)

> [!IMPORTANT]
> Before enabling **Settings → General → Set as default Task Manager**, place `HyperTask.exe` in a permanent folder (e.g. `C:\Tools\HyperTask\HyperTask.exe`), not in `Downloads` or `Temp`.

- **Normal restore**: Toggle **Set as default Task Manager** OFF in Settings, or run `HyperTask.exe --uninstall-replace` as Administrator.
- **Emergency recovery** (if `HyperTask.exe` was moved or deleted while replacement was enabled): open an elevated Command Prompt / PowerShell and run:
  ```powershell
  reg delete "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\taskmgr.exe" /v Debugger /f
  ```

## Command-Line Flags

| Flag | Action |
| --- | --- |
| `/0` – `/7` | Open directly on tab 0 (Processes) through 7 (Settings) |
| `/d`, `-m`, `--minimized` | Start minimized |
| `--install-replace` / `--uninstall-replace` | Enable or disable IFEO Task Manager replacement (requires Admin) |
| `--force-new` | Launch a new instance instead of activating an existing window |
| `--bench-startup <path>` | Run 4-stage startup readiness telemetry and write JSON to `<path>` |

## Build from Source

### Prerequisites
- Windows 10 / 11 (x64)
- [MSYS2](https://www.msys2.org/) with MinGW64 toolchain:
  ```bash
  pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-binutils
  ```
- Python 3.9+ (for regenerating Catppuccin tokens, pre-baked Lucide icon masks, and multi-resolution `.ico`)

### Compile & Run Tests

```powershell
# Build Release portable binary (build\HyperTask.exe) and run all 54 unit tests
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests

# Launch HyperTask
.\build\HyperTask.exe
```

## Third-Party Design Credits

| Project | License | Usage |
| --- | --- | --- |
| [`microsoft/microsoft-ui-xaml`](https://github.com/microsoft/microsoft-ui-xaml) | MIT | Fluent 2 dark/light color tokens & native Windows 11 DWM integration |
| [`catppuccin/palette`](https://github.com/catppuccin/palette) | MIT | Official `palette.json` compiled into `src/theme/generated_catppuccin.hpp` |
| [`lucide-icons/lucide`](https://github.com/lucide-icons/lucide) | ISC / MIT | 29 SVG icons pre-rasterized into 24×24 SDF alpha masks in `.rdata` |

## License

Licensed under the [MIT License](LICENSE).
