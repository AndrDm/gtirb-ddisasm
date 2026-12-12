@echo off
rem Opens gtirb.slnx in Visual Studio 2026 (configures it first if needed).
cd /d "%~dp0"
if not exist ".deps\deps.ok" (
  echo Third-party dependencies are not set up yet. Run build.cmd or setup_deps.cmd first.
  pause
  exit /b 1
)
if not exist "gtirb.slnx" (
  cmake -S . -B build -G "Visual Studio 18 2026" -A x64 || ( pause & exit /b 1 )
  powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\make_root_slnx.ps1" || ( pause & exit /b 1 )
)
set "DEVENV="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -all -prerelease -products * -property productPath`) do if exist "%%i" set "DEVENV=%%i"
if defined DEVENV ( start "" "%DEVENV%" "%~dp0gtirb.slnx" ) else ( start "" "%~dp0gtirb.slnx" )
