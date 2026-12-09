@echo off
setlocal
pushd "%~dp0..\.." || exit /b 1
rem x64 VS prompt: [shared-data fresh-user-dir runtime-dir]. No IME registration.
rem runtime-dir may contain rime.dll directly, or output\rime.dll.
set "API_INCLUDE=%RIME_API_INCLUDE%"
if not defined API_INCLUDE set "API_INCLUDE=include"
if not exist "%API_INCLUDE%\rime_api.h" if exist ".cache\rime_api.h" set "API_INCLUDE=.cache"
rem Read-only reference fallback; never copy headers or DLLs into system locations.
if not exist "%API_INCLUDE%\rime_api.h" if exist "..\nova-windows\.cache\rime_api.h" set "API_INCLUDE=..\nova-windows\.cache"
if not exist "%API_INCLUDE%\rime_api.h" (echo Missing rime_api.h; set RIME_API_INCLUDE & popd & exit /b 1)
if /i "%~1"=="--compile-only" goto compile_only
set "DATA_DIR=%~f1"
if not defined DATA_DIR set "DATA_DIR=%CD%\.cache\locator-data"
set "USER_DIR=%~f2"
if not defined USER_DIR set "USER_DIR=%CD%\build\letter-jump-engine\user-%RANDOM%-%RANDOM%"
set "RUNTIME_DIR=%~f3"
if not defined RUNTIME_DIR set "RUNTIME_DIR=%CD%\output"
if not exist "%DATA_DIR%\build\nova.schema.yaml" (echo Missing compiled shared data: %DATA_DIR% & popd & exit /b 1)
if exist "%USER_DIR%" (echo User directory must be fresh: %USER_DIR% & popd & exit /b 1)
if not exist "%RUNTIME_DIR%\rime.dll" if not exist "%RUNTIME_DIR%\output\rime.dll" (echo Missing runtime rime.dll: %RUNTIME_DIR% & popd & exit /b 1)
if not exist build\letter-jump-engine mkdir build\letter-jump-engine
cl /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /UNDEBUG /Iinclude /I"%API_INCLUDE%" nova/tests/letter_jump_engine_test.cpp /Fo:build/letter-jump-engine/test.obj /Fe:build/letter-jump-engine/test.exe
if errorlevel 1 (popd & exit /b 1)
build\letter-jump-engine\test.exe "%DATA_DIR%" "%USER_DIR%" "%RUNTIME_DIR%"
set "TEST_RESULT=%errorlevel%"
echo Rime test user data and logs: %USER_DIR%
popd
exit /b %TEST_RESULT%
:compile_only
cl /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /UNDEBUG /Zs /Iinclude /I"%API_INCLUDE%" nova/tests/letter_jump_engine_test.cpp
set "TEST_RESULT=%errorlevel%"
popd
exit /b %TEST_RESULT%
