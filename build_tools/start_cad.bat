@echo off
setlocal
if "%~1"=="" (
    pwsh.exe -NoProfile -File "%~dp0Start-Oda.ps1"
) else (
    pwsh.exe -NoProfile -File "%~dp0Start-Oda.ps1" -Arguments "%~f1"
)
set "result=%errorlevel%"
if not "%result%"=="0" pause
exit /b %result%
