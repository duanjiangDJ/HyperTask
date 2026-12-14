param(
    [switch]$Release = $true,
    [switch]$Tests = $false,
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",
    [string]$OutExe = ""
)

$ErrorActionPreference = "Stop"

Write-Host "[1/3] Generating GitHub design tokens, pre-baked Lucide masks & app icon..." -ForegroundColor Cyan
python scripts/gen_design_assets.py
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

New-Item -ItemType Directory -Force -Path "build" | Out-Null

$isArm64 = ($Arch -eq "arm64")
$cxx = if ($isArm64) { "aarch64-w64-mingw32-clang++" } else { "g++" }
$windresTool = if ($isArm64) { "aarch64-w64-mingw32-windres" } else { "windres" }
$resOut = if ($isArm64) { "build/hypertask_arm64.res" } else { "build/hypertask.res" }
if (-not $OutExe) {
    $OutExe = if ($isArm64) { "build/HyperTask-arm64.exe" } else { "build/HyperTask.exe" }
}

# Compile custom branded HyperTask ICO + VS_VERSION_INFO + RT_MANIFEST resource
& $windresTool "assets/hypertask.rc" -O coff -o $resOut
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$archFlags = if ($isArm64) {
    @()
} else {
    @("-march=x86-64", "-mtune=generic")
}

$optFlags = if ($Release) {
    if ($isArm64) {
        @("-Os", "-DNDEBUG", "-flto",
          "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
          "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-ident",
          "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants",
          "-Wl,--gc-sections", "-Wl,--icf=all", "-Wl,--strip-all")
    } else {
        @("-Os", "-DNDEBUG") + $archFlags + @(
          "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
          "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-ident",
          "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants", "-s",
          "-Wl,--gc-sections", "-Wl,--strip-all", "-Wl,--build-id=none")
    }
} else {
    @("-O1", "-g") + $archFlags + @("-fno-exceptions", "-fno-rtti")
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

# Zero static Direct2D, DirectWrite, DXGI, GDI+, Shell32, OLE32, WS2_32, WlanAPI, PDH, Version, WTS, PowrProf, or external runtime DLLs!
$libs = @(
    "-static",
    "-lmsimg32", "-ldwmapi", "-lntdll", "-liphlpapi",
    "-lpsapi", "-ladvapi32", "-luser32", "-lgdi32"
)

Write-Host "[2/3] Compiling HyperTask ($Arch, C++23 + Pure Win32 GDI + Lazy D2D GPU Smooth Charts + Native NT Engine)..." -ForegroundColor Cyan
& $cxx @commonFlags -mwindows @coreSources @uiSources $resOut -o $OutExe @libs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exeSizeKb = [math]::Round((Get-Item $OutExe).Length / 1KB, 1)
Write-Host "Built $OutExe ($exeSizeKb KB)" -ForegroundColor Green

if ($Tests -and -not $isArm64) {
    Write-Host "[3/3] Compiling & running unit test suite..." -ForegroundColor Cyan
    & $cxx @commonFlags @coreSources "tests/test_core.cpp" -o "build/test_core.exe" @libs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & ".\build\test_core.exe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
