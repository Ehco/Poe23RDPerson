@echo off
rem Start Poe2Tpc: run this while Path of Exile 2 is at the main menu.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-Poe2Tpc.ps1" %*
echo.
pause
