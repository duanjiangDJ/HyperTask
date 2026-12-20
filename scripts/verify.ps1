<#
.SYNOPSIS
  Fast local verification gate for HyperTask bug-fix and optimization iterations.
  Builds Release, runs all unit tests, and checks strict Win7 SP1+ / zero-external-DLL PE imports
  WITHOUT bumping version numbers, editing CHANGELOG.md, creating tags, or pushing to GitHub.
#>
param(
    [ValidateSet("x64", "x86")]
    [string]$Arch = "x64",
    [string]$OutExe = ""
)

$ErrorActionPreference = "Stop"

if (-not $OutExe) {
    $OutExe = if ($Arch -eq "x86") { "build/HyperTask-x86.exe" } else { "build/HyperTask.exe" }
}

powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests -Arch $Arch -OutExe $OutExe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exePath = Resolve-Path $OutExe
$sizeKb = [math]::Round((Get-Item $exePath).Length / 1KB, 1)

# Strict zero-external-DLL & Win7 SP1+ static import gate
$dllLines = @(& objdump -p $exePath | Select-String "DLL Name:")
$importsText = $dllLines -join "`n"
$forbidden = @(
    "libwinpthread", "libstdc++", "libgcc", "ucrtbase", "api-ms-win-crt",
    "d2d1", "dwrite", "dxgi", "gdiplus", "shell32", "pdh", "version",
    "wtsapi32", "powrprof"
)
foreach ($dll in $forbidden) {
    if ($importsText -match [regex]::Escape($dll)) {
        throw "Forbidden static DLL import detected: $dll"
    }
}
$win8PlusOnly = @(& objdump -p $exePath | Select-String "SetProcessInformation|SetProcessDpiAwarenessContext|GetDpiForWindow|GetDpiForSystem|GetSystemMetricsForDpi")
if ($win8PlusOnly.Count -gt 0) {
    throw "Hard-imported Win8/Win10-only API detected (breaks Windows 7 SP1 compatibility): $($win8PlusOnly -join '; ')"
}

Write-Host ""
Write-Host "=== Local Verify Summary ($Arch) ===" -ForegroundColor Cyan
Write-Host "Binary : $OutExe ($sizeKb KB)" -ForegroundColor Green
Write-Host "DLLs   : $($dllLines.Count) static system DLL imports (Win7 SP1+ gate OK)" -ForegroundColor Green
foreach ($line in $dllLines) {
    Write-Host "  $($line.Line.Trim())"
}
Write-Host "Git    :" -ForegroundColor Cyan
git status -s
