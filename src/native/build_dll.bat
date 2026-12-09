@echo off
rem Build the Poe2Tpc runtime DLL with MSVC x64 (fail-closed release build, /Brepro for byte-identical reproducibility).
setlocal
cd /d "%~dp0" || exit /b 1
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto :toolchain_ready
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_INSTALL=%%i"
if not defined VS_INSTALL exit /b 1
call "%VS_INSTALL%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
:toolchain_ready
if not exist build_obj mkdir build_obj
cl /nologo /std:c++20 /EHsc /W3 /O2 /Brepro /D_CRT_SECURE_NO_WARNINGS /DPOE2TPC_RUNTIME_EXPORTS /Fobuild_obj\ rig.c runtime.cpp on_axis_adapter.cpp camera_hook.cpp culling_model.cpp camera_scanner.cpp camera_memory_model.cpp camera_collision_model.cpp mouse_look_model.cpp profile_switch_model.cpp runtime_config.cpp discovery_model.cpp telemetry_queue.cpp world_witness.cpp axis_hook.cpp reticle_overlay.cpp view_offset_hook.cpp cursor_vis_hook.cpp depth_arm.cpp trainer_ui.cpp /Febuild_obj\poe2tpc_runtime.dll /link /DLL build_obj\minhook.lib bcrypt.lib user32.lib gdi32.lib kernel32.lib
if errorlevel 1 (
  echo BUILD FAILED
  exit /b 1
)
echo BUILD OK
dumpbin /exports build_obj\poe2tpc_runtime.dll | findstr Poe2Tpc
