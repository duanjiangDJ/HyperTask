# Changelog

All notable changes to **HyperTask** are documented in this file.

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
