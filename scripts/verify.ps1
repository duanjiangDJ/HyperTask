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
$sizeBytes = (Get-Item $exePath).Length
$sizeKb = [math]::Round($sizeBytes / 1KB, 1)

if ($Arch -eq "x64" -and $sizeBytes -gt (550 * 1024)) {
    throw "x64 binary size budget exceeded: $sizeKb KB ($sizeBytes B) > 550.0 KB"
}

# Strict exact 8-DLL static import allowlist & Win7 SP1+ gate
$dllLines = @(& objdump -p $exePath | Select-String "DLL Name:")
$actualDlls = @($dllLines | ForEach-Object { ($_.Line -replace '.*DLL Name:\s*', '').Trim().ToLowerInvariant() } | Sort-Object -Unique)
$expectedDlls = @("advapi32.dll", "dwmapi.dll", "gdi32.dll", "iphlpapi.dll", "kernel32.dll", "msimg32.dll", "msvcrt.dll", "user32.dll")
$diff = Compare-Object -ReferenceObject $expectedDlls -DifferenceObject $actualDlls
if ($diff) {
    throw "Static DLL import set drifted from exact 8-DLL allowlist! Actual: $($actualDlls -join ', ')"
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
