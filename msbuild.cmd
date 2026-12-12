@echo off
rem Builds gtirb.slnx (Release|x64) with MSBuild - the same thing "Build Solution" does in the IDE.
rem Log: build\logs\msbuild.log
setlocal
cd /d "%~dp0"
set "MSB="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -all -prerelease -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\amd64\MSBuild.exe`) do set "MSB=%%i"
if not defined MSB ( echo MSBuild not found & exit /b 1 )
if not exist build\logs mkdir build\logs
"%MSB%" gtirb.slnx /m /nologo /v:m /p:Configuration=Release /p:Platform=x64 > build\logs\msbuild.log 2>&1
set RC=%ERRORLEVEL%
type build\logs\msbuild.log
echo msbuild.cmd exit code %RC%
if /i not "%~1"=="nopause" pause
exit /b %RC%
