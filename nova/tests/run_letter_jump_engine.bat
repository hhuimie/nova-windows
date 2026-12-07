@echo off
setlocal
pushd "%~dp0..\.."
rem Use an x64 VS prompt; runtime-dir must contain output\rime.dll. No IME registration.
set "API_INCLUDE=include"
if not exist include\rime_api.h set "API_INCLUDE=.cache"
if not exist "%API_INCLUDE%\rime_api.h" (echo Missing rime_api.h & popd & exit /b 1)
if /i "%~1"=="--compile-only" goto compile_only
if not exist build\letter-jump-engine mkdir build\letter-jump-engine
cl /nologo /std:c++17 /EHsc /W4 /WX /Iinclude /I"%API_INCLUDE%" nova/tests/letter_jump_engine_test.cpp /Fo:build/letter-jump-engine/test.obj /Fe:build/letter-jump-engine/test.exe
if errorlevel 1 (popd & exit /b 1)
set "TEST_EXE=%CD%\build\letter-jump-engine\test.exe"
set "DATA_DIR=%~f1"
if not defined DATA_DIR set "DATA_DIR=%CD%\output\nova-data"
set "USER_DIR=%~f2"
if not defined USER_DIR set "USER_DIR=%CD%\build\letter-jump-engine\user-%RANDOM%-%RANDOM%"
set "RUNTIME_DIR=%~f3"
if not defined RUNTIME_DIR set "RUNTIME_DIR=%CD%"
if not exist "%RUNTIME_DIR%\output\rime.dll" (echo Missing runtime output\rime.dll & popd & exit /b 1)
pushd "%RUNTIME_DIR%"
if errorlevel 1 (popd & exit /b 1)
"%TEST_EXE%" "%DATA_DIR%" "%USER_DIR%"
set "TEST_RESULT=%errorlevel%"
popd
echo Rime test user data and logs: %USER_DIR%
popd
exit /b %TEST_RESULT%
:compile_only
cl /nologo /std:c++17 /EHsc /W4 /WX /Zs /Iinclude /I"%API_INCLUDE%" nova/tests/letter_jump_engine_test.cpp
set "TEST_RESULT=%errorlevel%"
popd
exit /b %TEST_RESULT%
