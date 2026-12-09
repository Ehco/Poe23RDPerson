[CmdletBinding()]
param(
    # Path of Exile 2 install folder (the one containing PathOfExile_x64Steam.exe). Optional: detected from Steam when omitted.
    [string]$GameRoot,
    # Skip the "press Enter at the main menu" pause (for players who start this after the menu is already up).
    [switch]$NoPrompt
)

# Poe2Tpc player launcher. Verifies the package files, checks your settings, finds Path of Exile 2, and loads the camera
# runtime into the running game. Nothing is installed or copied into the game folder.
$ErrorActionPreference = 'Stop'
$packageRoot = $PSScriptRoot
$bin = Join-Path $packageRoot 'bin'
$injector = Join-Path $bin 'Poe2Tpc.Injector.exe'
$runtime = Join-Path $bin 'poe2tpc_runtime.dll'
$config = Join-Path $packageRoot 'config\runtime.ini'
$logs = Join-Path $packageRoot 'logs'

function Stop-WithMessage([string]$Message) {
    Write-Host ''
    Write-Host "Poe2Tpc did not start: $Message" -ForegroundColor Red
    exit 1
}

# 1. Package integrity: every shipped binary and script must match the manifest it was built with.
$manifestPath = Join-Path $bin 'package-manifest.json'
if (-not (Test-Path -LiteralPath $manifestPath)) { Stop-WithMessage 'bin\package-manifest.json is missing. Re-extract the download.' }
$manifest = Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
foreach ($entry in $manifest.files) {
    $file = Join-Path $packageRoot $entry.path
    if (-not (Test-Path -LiteralPath $file)) { Stop-WithMessage "$($entry.path) is missing. Re-extract the download." }
    if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
        Stop-WithMessage "$($entry.path) does not match this release (damaged download or modified file). Re-extract the download."
    }
}
Write-Host "Poe2Tpc $($manifest.version): package files verified."

# The signed-off defaults are checked above. The trainer owns the writable settings.
if (-not (Test-Path -LiteralPath $config)) {
    Copy-Item -LiteralPath (Join-Path $packageRoot 'config\runtime.defaults.ini') -Destination $config
}
# 2. Settings: checked with the runtime's own strict parser before anything touches the game.
if (-not (Test-Path -LiteralPath $config)) { Stop-WithMessage 'config\runtime.ini is missing. Copy it back from the download (it starts as runtime.example.ini in the config folder).' }
$ErrorActionPreference = 'Continue'
& $injector --check-config $runtime $config 2>&1 | ForEach-Object { Write-Host "  $_" }
$checked = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($checked -ne 0) {
    Stop-WithMessage 'config\runtime.ini has an invalid value (see the message above). Fix it or restore the original from the download; every key must be present.'
}

# The command-line launcher shares discovery with the single-file Windows launcher.
Add-Type -Path (Join-Path $packageRoot 'SteamLibrary.cs')
if (-not [Poe2Tpc.SteamLibrary]::IsGame($GameRoot)) {
    $GameRoot = [Poe2Tpc.SteamLibrary]::Find()
}
if (-not $GameRoot) {
    $deadline = [Threading.CancellationTokenSource]::new([TimeSpan]::FromSeconds(45))
    try { $GameRoot = [Poe2Tpc.SteamLibrary]::SearchDrives([Poe2Tpc.SteamLibrary]::Drives(), $deadline.Token) }
    finally { $deadline.Dispose() }
}
if (-not $GameRoot) { Stop-WithMessage 'Open the installed Steam copy of Path of Exile 2 and try again.' }
Write-Host "Path of Exile 2: $GameRoot"

# 4. The game must already be running and sitting at the main menu.
if (-not (Get-Process -Name 'PathOfExileSteam' -ErrorAction SilentlyContinue) -and
    -not (Get-Process -Name 'PathOfExile_x64Steam' -ErrorAction SilentlyContinue)) {
    Stop-WithMessage 'Path of Exile 2 is not running. Start the game from Steam, wait for the main menu, then run this again.'
}
if (-not $NoPrompt) {
    Write-Host ''
    Read-Host 'Wait until the Path of Exile 2 main menu is showing, then press Enter here'
}

# 5. Load the runtime.
New-Item -ItemType Directory -Force -Path $logs | Out-Null
$log = Join-Path $logs ('session-' + [DateTimeOffset]::Now.ToString('yyyyMMdd-HHmmss') + '.csv')
# Windows PowerShell 5.1 turns a native program's error output into terminating errors under 'Stop'; the exit code is what
# decides here, so let the injector's messages through as text.
$ErrorActionPreference = 'Continue'
& $injector $GameRoot $runtime $config $log 2>&1 | ForEach-Object { Write-Host "  $_" }
$code = $LASTEXITCODE
if ($code -eq 0) {
    Write-Host ''
    Write-Host 'Poe2Tpc is running. Load your character; third person engages automatically. F8 toggles the camera, F4 swaps shoulders, F5/F6/F7 switch presets.' -ForegroundColor Green
    Write-Host 'Run "Stop Poe2Tpc" if you want the normal camera back without quitting (optional; quitting the game is safe).'
    exit 0
}
switch ($code) {
    3 { Stop-WithMessage 'a required file is missing. Re-extract the download.' }
    4 { Stop-WithMessage 'this Path of Exile 2 client is not a supported build (the game was probably updated). Nothing was loaded; the mod refuses to run against an unpinned client. Check for a Poe2Tpc update.' }
    5 { Stop-WithMessage 'Path of Exile 2 is not running.' }
    6 { Stop-WithMessage 'Poe2Tpc is already loaded in this game session. To start it again, quit Path of Exile 2 completely and relaunch the game.' }
    7 { Stop-WithMessage 'Windows did not allow access to Path of Exile 2. Run the game and Poe2Tpc as the same user (both normal, or both as administrator).' }
    default { Stop-WithMessage "Poe2Tpc could not be activated (code $code). It is inactive for this session. Do not run Start again now: quit Path of Exile 2 normally, relaunch, and try once more. If it keeps happening, report the message above." }
}
