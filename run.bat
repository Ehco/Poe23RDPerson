@echo off
setlocal
cd /d "%~dp0" || exit /b 1
set "APP=%~dp0build\Poe2Tpc-1.0.exe"
if exist "%APP%" goto play
if exist "%~dp0Poe2Tpc-1.0.exe" (
    set "APP=%~dp0Poe2Tpc-1.0.exe"
    goto play
)
if not exist "%~dp0BUILD.cmd" (
    echo Extract the entire player archive before starting the launcher.
    pause
    exit /b 1
)
call "%~dp0BUILD.cmd"
if errorlevel 1 (
    echo Build failed. See docs\BUILDING.md for prerequisites.
    pause
    exit /b 1
)
:play
start "" "%APP%"
