param(
    [switch]$Release = $true,
    [switch]$Tests = $false
)

$ErrorActionPreference = "Stop"

Write-Host "[1/3] Generating GitHub design tokens, pre-baked Lucide masks & app icon..." -ForegroundColor Cyan
python scripts/gen_design_assets.py
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

New-Item -ItemType Directory -Force -Path "build" | Out-Null

# Compile custom branded HyperTask ICO resource (taskbar, Explorer, titlebar, tray)
& windres "assets/hypertask.rc" -O coff -o "build/hypertask.res"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$optFlags = if ($Release) {
    @("-Os", "-DNDEBUG", "-march=x86-64", "-mtune=generic",
      "-fno-exceptions", "-fno-rtti", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
      "-ffunction-sections", "-fdata-sections", "-s",
      "-Wl,--gc-sections")
} else {
    @("-O1", "-g", "-march=x86-64", "-fno-exceptions", "-fno-rtti")
}
$commonFlags = @("-std=c++23", "-D__USE_MINGW_ANSI_STDIO=0", "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00", "-DNTDDI_VERSION=0x0A00000C", "-Wall", "-Wextra", "-Wno-unknown-pragmas", "-Isrc") + $optFlags

$coreSources = @(
    "src/core/nt_engine.cpp",
    "src/core/process_ops.cpp",
    "src/core/process_model.cpp",
    "src/core/system_info.cpp"
)

$uiSources = @(
    "src/core/noexcept_runtime.cpp",
    "src/theme/theme.cpp",
    "src/ui/renderer.cpp",
    "src/ui/app_window.cpp",
    "src/main.cpp"
)

# Zero Direct2D, zero DirectWrite, zero DXGI, zero GDI+, zero static Shell32/OLE32/WS2_32/WlanAPI/PDH/Version/WTS/PowrProf, zero external MinGW DLLs!
$libs = @(
    "-static",
    "-lmsimg32", "-ldwmapi", "-lntdll", "-liphlpapi",
    "-lpsapi", "-ladvapi32", "-luser32", "-lgdi32"
)

Write-Host "[2/3] Compiling HyperTask (C++23 + Pure Win32 GDI + Native NT Engine)..." -ForegroundColor Cyan
& g++ @commonFlags -mwindows @coreSources @uiSources "build/hypertask.res" -o "build/HyperTask.exe" @libs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exeSizeKb = [math]::Round((Get-Item "build/HyperTask.exe").Length / 1KB, 1)
Write-Host "Built build/HyperTask.exe ($exeSizeKb KB)" -ForegroundColor Green

if ($Tests) {
    Write-Host "[3/3] Compiling & running unit test suite..." -ForegroundColor Cyan
    & g++ @commonFlags @coreSources "tests/test_core.cpp" -o "build/test_core.exe" @libs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & ".\build\test_core.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
