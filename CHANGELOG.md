# Changelog

All notable changes to **HyperTask** are documented in this file.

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
