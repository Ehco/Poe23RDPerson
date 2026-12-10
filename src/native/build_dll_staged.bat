@echo off
rem Build the Poe2Tpc runtime DLL with MSVC x64 (fail-closed release build, /Brepro for byte-identical reproducibility).
cd /d C:\Users\Administrator\Hermes-Projects\active\poe2-third-person\src\native
set "PATH=C:\Windows\System32"
call C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat >nul 2>&1
if not exist build_obj mkdir build_obj
cl /nologo /std:c++20 /EHsc /W3 /O2 /Brepro /D_CRT_SECURE_NO_WARNINGS /DPOE2TPC_RUNTIME_EXPORTS /Fobuild_obj\ runtime.cpp culling_model.cpp camera_scanner.cpp camera_memory_model.cpp camera_collision_model.cpp mouse_look_model.cpp profile_switch_model.cpp runtime_config.cpp discovery_model.cpp telemetry_queue.cpp /Febuild_obj\poe2tpc_runtime_fixed.dll /link /DLL bcrypt.lib user32.lib kernel32.lib
if errorlevel 1 (
  echo BUILD FAILED
  exit /b 1
)
echo BUILD OK
dumpbin /exports build_obj\poe2tpc_runtime_fixed.dll | findstr Poe2Tpc
