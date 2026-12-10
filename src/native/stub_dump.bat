@echo off
cd /d C:\Users\Administrator\Hermes-Projects\active\poe2-third-person\src\native
set "PATH=C:\Windows\System32"
call C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat >nul 2>&1
if not exist build_obj_test mkdir build_obj_test
cl /nologo /std:c++20 /EHsc /W3 /O2 /D_CRT_SECURE_NO_WARNINGS /Fobuild_obj_test\ stub_dump.cpp camera_hook.cpp /Febuild_obj_test\stub_dump.exe
if errorlevel 1 ( echo DUMP FAILED & exit /b 1 )
build_obj_test\stub_dump.exe
