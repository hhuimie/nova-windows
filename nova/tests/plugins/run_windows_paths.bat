@echo off
setlocal
pushd "%~dp0..\..\.."
if not exist build\plugin-paths mkdir build\plugin-paths
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /Iinclude /IWeaselDeployer nova/tests/plugins/windows_paths_test.cpp WeaselDeployer/NovaAuxGen.cpp /Fo:build/plugin-paths/ /Fe:build/plugin-paths/test.exe
if errorlevel 1 (popd & exit /b 1)
python -I nova/tests/plugins/windows_paths_fixtures.py build/plugin-paths/test.exe
set "TEST_RESULT=%errorlevel%"
popd
exit /b %TEST_RESULT%
