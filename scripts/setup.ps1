# Initialize pinned dependencies using a local UEPseudo source checkout.
[CmdletBinding()]
param([string] $UePseudoSource = '')
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path $PSScriptRoot -Parent
. (Join-Path $PSScriptRoot 'kh3-local-environment.ps1')
. (Join-Path $PSScriptRoot 'toolchain.ps1')
if (-not $UePseudoSource) {
    $UePseudoSource = Get-Kh3LocalSetting -Name 'KH3AP_UEPSEUDO_SOURCE' -SettingsRoot $ProjectRoot
}
if (-not $UePseudoSource) {
    throw 'Set KH3AP_UEPSEUDO_SOURCE or pass -UePseudoSource with a local checkout of the official Re-UE4SS/UEPseudo repository. See README.md for access and clone instructions.'
}
if (-not [IO.Path]::IsPathRooted($UePseudoSource)) { $UePseudoSource = Join-Path $ProjectRoot $UePseudoSource }
$UePseudoSource = (Resolve-Path -LiteralPath $UePseudoSource).Path
Invoke-CheckedCommand git @('-C', $UePseudoSource, 'rev-parse', '--git-dir')
$Cmake = Get-Content -LiteralPath (Join-Path $ProjectRoot 'CMakeLists.txt') -Raw
if ($Cmake -notmatch 'set\(KH3AP_PINNED_UE4SS_REPOSITORY "(https://github\.com/[^"\s]+)"\)') {
    throw 'Missing reviewed UE4SS repository.'
}
$Repository = $Matches[1]
if ($Cmake -notmatch 'set\(KH3AP_PINNED_UE4SS_COMMIT "([0-9a-f]{40})"\)') { throw 'Missing UE4SS revision pin.' }
$Revision = $Matches[1]
if ($Cmake -notmatch 'set\(KH3AP_PINNED_UEPSEUDO_COMMIT "([0-9a-f]{40})"\)') { throw 'Missing upstream UEPseudo revision pin.' }
$UnrealRevision = $Matches[1]
$Destination = Join-Path $ProjectRoot 'vendor/ue4ss-goa'
if (-not (Test-Path -LiteralPath $Destination)) {
    & git -c core.longpaths=true clone -- $Repository $Destination
    if ($LASTEXITCODE -ne 0) { throw 'UE4SS clone failed.' }
    & git -C $Destination checkout --detach $Revision
    if ($LASTEXITCODE -ne 0) { throw 'UE4SS revision checkout failed.' }
} else {
    $Existing = & git -C $Destination rev-parse HEAD
    if ($LASTEXITCODE -ne 0 -or $Existing -ne $Revision) {
        throw 'Existing vendor checkout does not match the reviewed revision; preserve it and resolve the mismatch.'
    }
}
$UnrealPath = Join-Path $Destination 'deps/first/Unreal'
if ([IO.Path]::GetFullPath($UnrealPath).TrimEnd('\') -eq $UePseudoSource.TrimEnd('\')) {
    throw 'UePseudoSource must be a separate checkout, not the destination submodule.'
}
& git -C $UePseudoSource cat-file -e "$UnrealRevision^{commit}"
if ($LASTEXITCODE -ne 0) {
    throw "The local UEPseudo source lacks pinned commit $UnrealRevision. Fetch it from the official Re-UE4SS/UEPseudo repository."
}
# KH3Runtime pins official UEPseudo independently of the older gitlink
# recorded by the reviewed ue4ss-goa commit.
Invoke-CheckedCommand git @('-C', $Destination, 'config', 'submodule.deps/first/Unreal.url', $UePseudoSource)
if (Test-Path -LiteralPath (Join-Path $UnrealPath '.git')) {
    $UnrealChanges = & git -C $UnrealPath status --porcelain --untracked-files=all
    if ($LASTEXITCODE -ne 0 -or $UnrealChanges) { throw 'Preserve local changes in the UEPseudo checkout before setup.' }
    Invoke-CheckedCommand git @('-C', $UnrealPath, 'remote', 'set-url', 'origin', $UePseudoSource)
} else {
    Invoke-CheckedCommand git @('-c', 'core.longpaths=true', 'clone', '--no-checkout', '--', $UePseudoSource, $UnrealPath)
}
Invoke-CheckedCommand git @('-C', $UnrealPath, 'fetch', '--no-tags', 'origin', $UnrealRevision)
Invoke-CheckedCommand git @('-C', $UnrealPath, 'checkout', '--detach', $UnrealRevision)
Invoke-CheckedCommand git @('-C', $UnrealPath, '-c', 'core.longpaths=true', 'submodule', 'update', '--init', '--recursive')
Invoke-CheckedCommand git @('-C', $Destination, '-c', 'core.longpaths=true', 'submodule', 'update', '--init',
    '--recursive', '--jobs', '8', '--', '.', ':(exclude)deps/first/Unreal')
Write-Host "Reviewed UE4SS sources ready: $Revision"
Write-Host "Official UEPseudo sources ready: $UnrealRevision"
