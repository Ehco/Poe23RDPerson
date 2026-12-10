@echo off
cd /d C:\Users\Administrator\Hermes-Projects\active\poe2-third-person\src\native
set "PATH=C:\Windows\System32"
call C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat >nul 2>&1
if not exist build_obj_test mkdir build_obj_test
cl /nologo /std:c++20 /EHsc /W3 /O2 /D_CRT_SECURE_NO_WARNINGS /I. /Fobuild_obj_test\ /Febuild_obj_test\test_stub.exe tests\test_camera_hook_stub.cpp
if errorlevel 1 (
  echo STUB BUILD FAILED
  exit /b 1
)
build_obj_test\test_stub.exe
if errorlevel 1 (
  echo STUB TEST FAILED
  exit /b 1
)
echo STUB TEST PASS
