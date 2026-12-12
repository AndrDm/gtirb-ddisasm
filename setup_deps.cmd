@echo off
rem One-time setup of third-party dependencies into .deps (vcpkg + capstone, LIEF, libehp, mcpp).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\setup_deps.ps1"
set RC=%ERRORLEVEL%
echo.
echo setup_deps.cmd finished with exit code %RC% (see build\logs\status.txt)
if /i not "%~1"=="nopause" pause
exit /b %RC%
