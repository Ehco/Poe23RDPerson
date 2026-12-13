@echo off
setlocal
cd /d "%~dp0" || exit /b 1
if exist "%USERPROFILE%\.cargo\bin\cargo.exe" set "PATH=%USERPROFILE%\.cargo\bin;%PATH%"
where.exe cargo.exe >nul 2>&1 || (
    echo Install Rust for Windows x64 MSVC before rebuilding. The packaged launcher runs without Rust.
    exit /b 1
)
if defined POE2TPC_PYTHON goto :build
if exist ".venv\Scripts\python.exe" set "POE2TPC_PYTHON=%CD%\.venv\Scripts\python.exe"
if defined POE2TPC_PYTHON goto :build
where.exe py.exe >nul 2>&1
if not errorlevel 1 (
    py -3 src\launcher\build_steam10.py %*
    goto :end
)
for /f "delims=" %%I in ('where.exe python.exe 2^>nul ^| findstr.exe /i /v /c:"WindowsApps"') do if not defined POE2TPC_PYTHON set "POE2TPC_PYTHON=%%I"
if defined POE2TPC_PYTHON goto :build
for /d %%D in ("%LOCALAPPDATA%\Programs\Python\Python3*" "%LOCALAPPDATA%\hermes\tools\python-3.*-win32-x64") do if exist "%%~fD\python.exe" set "POE2TPC_PYTHON=%%~fD\python.exe"
if not defined POE2TPC_PYTHON (
    echo Set POE2TPC_PYTHON to your Python 3.9+ executable before rebuilding.
    exit /b 1
)
:build
"%POE2TPC_PYTHON%" src\launcher\build_steam10.py %*
:end
exit /b %ERRORLEVEL%
