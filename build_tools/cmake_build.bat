@echo off
setlocal
set "preset=%~1"
if not defined preset set "preset=vs2022-x64-oda-release"
pushd "%~dp0..\coding" || exit /b 1
cmake --build --preset "%preset%"
set "result=%errorlevel%"
popd
exit /b %result%
