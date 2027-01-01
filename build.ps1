param(
    [switch]$Release = $true,
    [switch]$Tests = $false,
    [ValidateSet("x64", "x86", "arm64")]
    [string]$Arch = "x64",
    [string]$OutExe = ""
)

$ErrorActionPreference = "Stop"

Write-Host "[1/3] Generating GitHub design tokens, pre-baked Lucide masks & app icon..." -ForegroundColor Cyan
python scripts/gen_design_assets.py
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

New-Item -ItemType Directory -Force -Path "build" | Out-Null

$isArm64 = ($Arch -eq "arm64")
$isX86 = ($Arch -eq "x86")
$cxx = if ($isArm64) { "aarch64-w64-mingw32-clang++" } else { "g++" }
$windresTool = if ($isArm64) { "aarch64-w64-mingw32-windres" } else { "windres" }
$resOut = if ($isArm64) { "build/hypertask_arm64.res" } elseif ($isX86) { "build/hypertask_x86.res" } else { "build/hypertask.res" }
if (-not $OutExe) {
    $OutExe = if ($isArm64) { "build/HyperTask-arm64.exe" } elseif ($isX86) { "build/HyperTask-x86.exe" } else { "build/HyperTask.exe" }
}

# Compile custom branded HyperTask ICO + VS_VERSION_INFO + RT_MANIFEST resource
& $windresTool "assets/hypertask.rc" -O coff -o $resOut
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$archFlags = if ($isArm64) {
    @()
} elseif ($isX86) {
    # Universal 32-bit x86 baseline (SSE2, every Win7+ 32-bit CPU from Pentium 4 / Core 2 / Atom / Athlon onward)
    @("-march=pentium4", "-msse2", "-mtune=generic")
} else {
    @("-march=x86-64", "-mtune=generic")
}

$optFlags = if ($Release) {
    if ($isArm64) {
        @("-Oz", "-DNDEBUG", "-flto",
          "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
          "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-ident",
          "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants",
          "-Wl,--gc-sections", "-Wl,--icf=all", "-Wl,--strip-all",
          "-Xlinker", "--stack", "-Xlinker", "524288,16384")
    } else {
        $linkFlags = if ($isX86) { @("-fno-semantic-interposition") } else { @("-flto", "-flto-partition=none") }
        @("-Oz", "-DNDEBUG") + $archFlags + $linkFlags + @(
          "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
          "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-ident",
          "-fomit-frame-pointer",
          "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants", "-s",
          "-Wl,--gc-sections", "-Wl,--strip-all", "-Wl,--build-id=none",
          "-Xlinker", "--stack", "-Xlinker", "524288,16384")
    }
} else {
    @("-O1", "-g") + $archFlags + @("-fno-exceptions", "-fno-rtti")
}
$commonFlags = @("-std=c++23", "-D__USE_MINGW_ANSI_STDIO=0", "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00", "-DNTDDI_VERSION=0x0A00000C", "-Wall", "-Wextra", "-Wno-unknown-pragmas", "-Isrc") + $optFlags

$coreSources = @(
    "src/core/nt_engine.cpp",
    "src/core/process_ops.cpp",
    "src/core/process_model.cpp",
    "src/core/system_info.cpp",
    "src/core/telemetry_service.cpp",
    "src/core/auto_updater.cpp",
    "src/theme/i18n.cpp"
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
    $testExe = if ($isX86) { "build/test_core_x86.exe" } else { "build/test_core.exe" }
    Write-Host "[3/3] Compiling & running unit test suite ($Arch)..." -ForegroundColor Cyan
    & $cxx @commonFlags @coreSources "tests/test_core.cpp" -o $testExe @libs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & ".\$testExe"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
