@echo off
call "%~dp0cmake_configure.bat" vs2022-x64-relwithdebinfo
exit /b %errorlevel%
