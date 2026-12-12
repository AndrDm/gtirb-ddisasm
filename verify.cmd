@echo off
rem Smoke test: runs the executables in bin\release with a minimal PATH (system folders only), so a missing DLL shows up.
setlocal
set "PATH=%SystemRoot%\System32;%SystemRoot%"
set "LOG=%~dp0build\logs\verify.log"
if not exist "%~dp0build\logs" mkdir "%~dp0build\logs"
cd /d "%~dp0bin\release"
echo ddisasm --version > "%LOG%"
ddisasm.exe --version >> "%LOG%" 2>&1
echo exit code %ERRORLEVEL% >> "%LOG%"
echo gtirb-pprinter --version >> "%LOG%"
gtirb-pprinter.exe --version >> "%LOG%" 2>&1
echo exit code %ERRORLEVEL% >> "%LOG%"
echo gtirb-compare --help >> "%LOG%"
gtirb-compare.exe --help >> "%LOG%" 2>&1
echo exit code %ERRORLEVEL% >> "%LOG%"
echo souffle --version >> "%LOG%"
souffle.exe --version >> "%LOG%" 2>&1
echo exit code %ERRORLEVEL% >> "%LOG%"
type "%LOG%"
if /i not "%~1"=="nopause" pause
