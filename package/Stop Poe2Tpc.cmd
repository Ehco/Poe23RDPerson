@echo off
rem Stop Poe2Tpc (optional): restores the normal camera while the game keeps running.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Stop-Poe2Tpc.ps1" %*
echo.
pause
