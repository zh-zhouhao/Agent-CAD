@echo off
call "%~dp0cmake_configure.bat" vs2022-x64-release
exit /b %errorlevel%
