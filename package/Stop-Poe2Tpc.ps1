[CmdletBinding()]
param([string]$GameRoot)

# Poe2Tpc: returns the camera to normal and ends the session's logging while the game keeps running. Optional; quitting
# Path of Exile 2 is also safe. The runtime stays loaded but inactive until the game exits.
$ErrorActionPreference = 'Stop'
$packageRoot = $PSScriptRoot
$bin = Join-Path $packageRoot 'bin'
$injector = Join-Path $bin 'Poe2Tpc.Injector.exe'
$runtime = Join-Path $bin 'poe2tpc_runtime.dll'
Add-Type -Path (Join-Path $packageRoot 'SteamLibrary.cs')
if (-not [Poe2Tpc.SteamLibrary]::IsGame($GameRoot)) { $GameRoot = [Poe2Tpc.SteamLibrary]::Find() }
if (-not $GameRoot) { Write-Host 'Path of Exile 2 is not running.'; exit 1 }
$ErrorActionPreference = 'Continue'
& $injector --stop $GameRoot $runtime 2>&1 | ForEach-Object { Write-Host "  $_" }
$code = $LASTEXITCODE
if ($code -eq 0) {
    Write-Host 'Poe2Tpc stopped: camera restored. You can keep playing in the normal camera or quit the game.' -ForegroundColor Green
    exit 0
}
if ($code -eq 16) {
    Write-Host 'Poe2Tpc is not loaded in this game session. Nothing to stop.' -ForegroundColor Yellow
    exit 1
}
Write-Host "Stop did not complete (code $code). Do not retry; quit Path of Exile 2 normally." -ForegroundColor Red
exit 1
