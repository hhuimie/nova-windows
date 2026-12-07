@echo off
setlocal
pushd "%~dp0..\.."
rem Use an x64 VS Developer Command Prompt; never load an installed Rime.
set "API_INCLUDE=include"
if not exist include\rime_api.h set "API_INCLUDE=.cache"
if not exist "%API_INCLUDE%\rime_api.h" (echo Missing rime_api.h & popd & exit /b 1)
if /i "%~1"=="--compile-only" goto compile_only
if not exist build\letter-jump-engine mkdir build\letter-jump-engine
cl /nologo /std:c++17 /EHsc /W4 /WX /Iinclude /I"%API_INCLUDE%" nova/tests/letter_jump_engine_test.cpp /Fo:build/letter-jump-engine/test.obj /Fe:build/letter-jump-engine/test.exe
if errorlevel 1 (popd & exit /b 1)
set "DATA_DIR=%~1"
if not defined DATA_DIR set "DATA_DIR=%CD%\output\nova-data"
set "USER_DIR=%~2"
if not defined USER_DIR set "USER_DIR=%CD%\build\letter-jump-engine\user-%RANDOM%-%RANDOM%"
build\letter-jump-engine\test.exe "%DATA_DIR%" "%USER_DIR%"
set "TEST_RESULT=%errorlevel%"
echo Rime test user data and logs: %USER_DIR%
popd
exit /b %TEST_RESULT%
:compile_only
cl /nologo /std:c++17 /EHsc /W4 /WX /Zs /Iinclude /I"%API_INCLUDE%" nova/tests/letter_jump_engine_test.cpp
set "TEST_RESULT=%errorlevel%"
popd
exit /b %TEST_RESULT%
