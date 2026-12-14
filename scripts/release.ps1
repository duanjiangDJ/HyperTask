<#
.SYNOPSIS
  Local release helper for HyperTask.
  Verifies version consistency (assets/hypertask.rc & CHANGELOG.md), builds Release + unit tests + PE gate,
  and optionally creates & pushes the annotated Git tag vX.Y.Z to trigger GitHub Actions auto-release.
#>
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^\d+\.\d+\.\d+$')]
    [string]$Version,
    [switch]$Push
)

$ErrorActionPreference = "Stop"
$tag = "v$Version"

# 1. Verify assets/hypertask.rc matches target version
$rcText = Get-Content "assets\hypertask.rc" -Raw
if ($rcText -notmatch ("ProductVersion`",\s*`"" + [regex]::Escape($Version) + "`"")) {
    throw "assets/hypertask.rc ProductVersion does not match $Version. Please update assets/hypertask.rc first."
}

# 2. Verify CHANGELOG.md has an entry for this version
python scripts/extract_release_notes.py --version $tag --changelog CHANGELOG.md --out build/release_notes_preview.md
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 3. Run full Release build + unit tests
powershell -ExecutionPolicy Bypass -File build.ps1 -Release -Tests
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 4. Run PE zero-external-DLL & Win7+ compatibility gate
$imports = (& objdump -p build\HyperTask.exe | Select-String "DLL Name:") -join "`n"
$forbidden = @("libwinpthread", "libstdc++", "libgcc", "d2d1", "dwrite", "dxgi", "gdiplus", "shell32", "pdh", "version", "wtsapi32", "powrprof")
foreach ($dll in $forbidden) {
    if ($imports -match [regex]::Escape($dll)) {
        throw "Forbidden static DLL import detected: $dll"
    }
}
$win10Only = (& objdump -p build\HyperTask.exe | Select-String "SetProcessDpiAwarenessContext|GetDpiForWindow|GetDpiForSystem|GetSystemMetricsForDpi")
if ($win10Only) {
    throw "Hard-imported Win10-only DPI API detected: $win10Only"
}
Write-Host "Pre-release checks passed for $tag!" -ForegroundColor Green

if ($Push) {
    $dirty = git status --porcelain
    if ($dirty) {
        throw "Working tree is not clean. Commit all changes before running with -Push."
    }
    git tag -a $tag -m "HyperTask $tag"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git push origin main
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git push origin $tag
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Pushed main and tag $tag -> GitHub Actions will automatically publish the Release!" -ForegroundColor Cyan
}
