@echo off
setlocal
cd /d "%~dp0" || exit /b 1
call src\native\build_dll.bat || exit /b 1
dotnet build src\Poe2Tpc.Injector\Poe2Tpc.Injector.csproj -c Release -o src\native\build_obj\managed || exit /b 1
for %%f in (Poe2Tpc.Injector.exe Poe2Tpc.Injector.dll Poe2Tpc.Injector.deps.json Poe2Tpc.Injector.runtimeconfig.json) do copy /y "src\native\build_obj\managed\%%f" "package\bin\%%f" >nul || exit /b 1
python src\launcher\build_portable.py --stage-built --friend-zip || exit /b 1
copy /y "Poe2Tpc.exe" "install\Poe2Tpc\Poe2Tpc.exe" >nul || exit /b 1
if not exist dist mkdir dist
powershell -NoProfile -Command "Compress-Archive -LiteralPath 'install\Poe2Tpc' -DestinationPath 'dist\Poe2Tpc-0.5.5h-windows.zip' -Force" || exit /b 1
exit /b %ERRORLEVEL%