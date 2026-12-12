@echo off
rem Builds everything (Release x64) and puts executables + DLLs into bin\release.
rem First run also sets up third-party dependencies in .deps (see scripts\setup_deps.ps1).
rem Log: build\logs\build.log, progress: build\logs\status.txt
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1"
set RC=%ERRORLEVEL%
echo.
echo build.cmd finished with exit code %RC% (see build\logs\status.txt)
if /i not "%~1"=="nopause" pause
exit /b %RC%
