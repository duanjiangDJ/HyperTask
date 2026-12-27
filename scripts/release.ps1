<#
.SYNOPSIS
  Local release helper for HyperTask.
  Optionally bumps version numbers (-Bump), prints unreleased commits since the latest tag,
  validates CHANGELOG.md, delegates build + unit tests + strict Win7 SP1+ PE gate to scripts/verify.ps1,
  and optionally creates & pushes the annotated Git tag vX.Y.Z (auto-detecting Windows HTTPS proxy).
#>
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^\d+\.\d+\.\d+$')]
    [string]$Version,
    [switch]$Bump,
    [switch]$Push
)

$ErrorActionPreference = "Stop"
$tag = "v$Version"

# 0. Show unreleased commits since latest tag to help review bilingual CHANGELOG notes
$lastTag = (& git describe --tags --abbrev=0 2>$null)
if ($LASTEXITCODE -eq 0 -and $lastTag) {
    Write-Host "Unreleased commits since ${lastTag}:" -ForegroundColor Cyan
    git log "$lastTag..HEAD" --oneline
    Write-Host ""
} else {
    Write-Host "No previous Git tag found." -ForegroundColor DarkGray
}

# Optional -Bump: sync assets/hypertask.rc and assets/hypertask.manifest to X.Y.Z
if ($Bump) {
    $parts = $Version.Split('.')
    $commaVer = "$($parts[0]),$($parts[1]),$($parts[2]),0"
    $dotVer4 = "$Version.0"

    $rcPath = "assets\hypertask.rc"
    $rcText = Get-Content $rcPath -Raw
    $rcText = $rcText -replace '(FILEVERSION\s+)\d+,\d+,\d+,\d+', "`${1}$commaVer"
    $rcText = $rcText -replace '(PRODUCTVERSION\s+)\d+,\d+,\d+,\d+', "`${1}$commaVer"
    $rcText = $rcText -replace '("FileVersion",\s*")[^"]+"', "`${1}$Version`""
    $rcText = $rcText -replace '("ProductVersion",\s*")[^"]+"', "`${1}$Version`""
    Set-Content -Path $rcPath -Value $rcText -NoNewline

    $manPath = "assets\hypertask.manifest"
    $manText = Get-Content $manPath -Raw
    $manText = $manText -replace '(assemblyIdentity\s+version=")\d+\.\d+\.\d+\.\d+(")', "`${1}$dotVer4`${2}"
    Set-Content -Path $manPath -Value $manText -NoNewline

    $verPath = "src\core\app_version.hpp"
    $verText = Get-Content $verPath -Raw
    $verText = $verText -replace '(kAppVersion\s*=\s*")[^"]+(")', "`${1}$Version`${2}"
    Set-Content -Path $verPath -Value $verText -NoNewline

    Write-Host "Bumped assets/hypertask.rc, assets/hypertask.manifest & src/core/app_version.hpp to $Version ($dotVer4)" -ForegroundColor Green
}

# 1. Verify assets/hypertask.rc and src/core/app_version.hpp match target version
$rcText = Get-Content "assets\hypertask.rc" -Raw
if ($rcText -notmatch ("ProductVersion`",\s*`"" + [regex]::Escape($Version) + "`"")) {
    throw "assets/hypertask.rc ProductVersion does not match $Version. Pass -Bump or update assets/hypertask.rc first."
}
$appVerText = Get-Content "src\core\app_version.hpp" -Raw
if ($appVerText -notmatch ('kAppVersion\s*=\s*"' + [regex]::Escape($Version) + '"')) {
    throw "src/core/app_version.hpp kAppVersion does not match $Version. Pass -Bump or update src/core/app_version.hpp first."
}

# 2. Verify CHANGELOG.md has an entry for this version
python scripts/extract_release_notes.py --version $tag --changelog CHANGELOG.md --out build/release_notes_preview.md
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 3. Delegate full Release build + unit tests + strict Win7 SP1+ PE gate to scripts/verify.ps1
$running = Get-Process HyperTask -ErrorAction SilentlyContinue
if ($running) {
    $tempExe = "build/HyperTask-verify.exe"
    Write-Host "HyperTask.exe is currently running (PID=$($running.Id -join ',')); verifying via $tempExe..." -ForegroundColor Yellow
    powershell -ExecutionPolicy Bypass -File scripts/verify.ps1 -Arch x64 -OutExe $tempExe
    $ec = $LASTEXITCODE
    Remove-Item $tempExe -Force -ErrorAction SilentlyContinue
    if ($ec -ne 0) { exit $ec }
} else {
    powershell -ExecutionPolicy Bypass -File scripts/verify.ps1 -Arch x64
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Pre-release checks passed for $tag (Win7 SP1+ gate OK)!" -ForegroundColor Green

if ($Push) {
    $dirty = git status --porcelain
    if ($dirty) {
        throw "Working tree is not clean. Commit all changes before running with -Push."
    }
    if (-not $env:HTTPS_PROXY) {
        $proxy = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Internet Settings' -ErrorAction SilentlyContinue).ProxyServer
        if ($proxy) {
            if ($proxy -notmatch '^https?://') { $proxy = "http://$proxy" }
            $env:HTTPS_PROXY = $proxy
            Write-Host "Using Windows system proxy: $proxy" -ForegroundColor DarkGray
        }
    }
    git tag -a $tag -m "HyperTask $tag"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git push origin main
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git push origin $tag
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Pushed main and tag $tag -> GitHub Actions will automatically publish the Release!" -ForegroundColor Cyan
}
