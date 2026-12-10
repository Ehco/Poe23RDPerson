@echo off
setlocal
cd /d "%~dp0..\src\native" || exit /b 1
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto :build
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_INSTALL=%%i"
if not defined VS_INSTALL exit /b 1
call "%VS_INSTALL%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
:build
if not exist build_obj\tests mkdir build_obj\tests
cl /nologo /std:c++20 /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /Fobuild_obj\tests\ /Febuild_obj\tests\test_render_pose.exe tests\test_render_pose.cpp || exit /b 1
build_obj\tests\test_render_pose.exe || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /Fobuild_obj\tests\ /Febuild_obj\tests\test_models.exe tests\test_models.cpp camera_memory_model.cpp mouse_look_model.cpp profile_switch_model.cpp camera_collision_model.cpp discovery_model.cpp runtime_config.cpp || exit /b 1
build_obj\tests\test_models.exe || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /Fobuild_obj\tests\ /Febuild_obj\tests\test_culling.exe tests\test_culling_telemetry.cpp culling_model.cpp camera_memory_model.cpp telemetry_queue.cpp || exit /b 1
build_obj\tests\test_culling.exe
exit /b %ERRORLEVEL%
