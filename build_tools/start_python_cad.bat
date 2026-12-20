@echo off
setlocal
if "%~1"=="" (
    pwsh.exe -NoProfile -File "%~dp0Start-Oda.ps1" -WithPython
) else (
    pwsh.exe -NoProfile -File "%~dp0Start-Oda.ps1" -WithPython -Arguments "%~f1"
)
set "result=%errorlevel%"
if not "%result%"=="0" pause
exit /b %result%
