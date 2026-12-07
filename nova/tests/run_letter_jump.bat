@echo off
setlocal
pushd "%~dp0..\.."
if not exist build\letter-jump mkdir build\letter-jump
cl /nologo /std:c++17 /EHsc /W4 /WX /Iinclude nova/tests/letter_jump_test.cpp /Fo:build/letter-jump/test.obj /Fe:build/letter-jump/test.exe
if errorlevel 1 (popd & exit /b 1)
build\letter-jump\test.exe
set "TEST_RESULT=%errorlevel%"
popd
exit /b %TEST_RESULT%
