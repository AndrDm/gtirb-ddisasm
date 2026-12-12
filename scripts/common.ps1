# Shared settings and helpers for the gtirb suite build scripts.
# Third-party dependencies live in <root>\.deps (override: set GTIRB_DEPS to another folder, keep it short).

$ErrorActionPreference = 'Stop'
$ROOT        = Split-Path -Parent $PSScriptRoot
$DEPS        = if ($env:GTIRB_DEPS) { $env:GTIRB_DEPS } else { Join-Path $ROOT '.deps' }
$SRC         = Join-Path $DEPS 'src'            # third-party sources
$BLD         = Join-Path $DEPS 'build'          # third-party build trees + .done markers
$PREFIX      = Join-Path $DEPS 'prefix'         # install prefix: mcpp, capstone, libehp, LIEF
$TOOLS       = Join-Path $DEPS 'tools'          # win_flex_bison
$VCPKG       = Join-Path $DEPS 'vcpkg'
$VCPKG_INST  = Join-Path $DEPS 'vcpkg_installed'
$TRIPLET     = 'x64-windows'
$VCPKG_TREE  = Join-Path $VCPKG_INST $TRIPLET
# vcpkg commit the dependency versions are pinned to (Boost 1.92, protobuf 3.21.12 ...)
$VCPKG_BASELINE = 'db20020a4860fff83f4345c0f67f24eba553b7d7'
$BUILD       = Join-Path $ROOT 'build'          # superbuild tree (gtirb.slnx is generated here)
$INSTALL     = Join-Path $BUILD 'install'       # install prefix of souffle/gtirb/pprinter/ddisasm/compare
$OUT         = Join-Path $ROOT 'bin\release'    # final executables + DLLs
$LOGS        = Join-Path $BUILD 'logs'
$CONFIG      = 'Release'

New-Item -ItemType Directory -Force -Path $DEPS,$SRC,$BLD,$PREFIX,$TOOLS,$LOGS | Out-Null

# CMake 4.x refuses projects declaring cmake_minimum_required < 3.5 (googletest, some dependencies).
$env:CMAKE_POLICY_VERSION_MINIMUM = '3.5'

function Write-Status([string]$msg) {
    $line = "{0:yyyy-MM-dd HH:mm:ss}  {1}" -f (Get-Date), $msg
    Add-Content -Path (Join-Path $LOGS 'status.txt') -Value $line
    Write-Host $line -ForegroundColor Cyan
}

# Run a native command, mirror output to console and a log file, fail on non-zero exit.
function Invoke-Logged([string]$Log, [string]$CmdLine, [string]$WorkDir = $null) {
    $logPath = Join-Path $LOGS $Log
    Add-Content -Encoding UTF8 -Path $logPath -Value "`r`n>>> [$((Get-Date).ToString('HH:mm:ss'))] $CmdLine"
    $old = Get-Location
    if ($WorkDir) { Set-Location $WorkDir }
    try {
        $ErrorActionPreference = 'Continue'
        & cmd.exe /d /c "$CmdLine 2>&1" | ForEach-Object {
            Add-Content -Path $logPath -Value $_ -Encoding UTF8
            Write-Host $_
        }
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = 'Stop'
        Set-Location $old
    }
    if ($code -ne 0) { throw "Command failed (exit $code): $CmdLine  -- see build\logs\$Log" }
}

# Import the MSVC x64 environment (cl, link, dumpbin...) into this PowerShell session.
function Import-VsDevEnv {
    if ($env:VSCMD_ARG_TGT_ARCH -eq 'x64') { return }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Visual Studio with C++ tools not found' }
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    $envDump = & cmd.exe /d /c "`"$vcvars`" >nul && set"
    foreach ($l in $envDump) {
        if ($l -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
    }
    Write-Host "MSVC environment loaded from $vs"
}

function Get-VsInstallPath {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    & $vswhere -latest -prerelease -products * -property installationPath
}

# Clone a repo at a given branch/tag (shallow) unless it is already there.
function Get-GitSource([string]$Name, [string]$Url, [string]$Ref, [switch]$NoSubmodules) {
    $dir = Join-Path $SRC $Name
    if (Test-Path (Join-Path $dir '.git')) { Write-Host "$Name already cloned"; return $dir }
    $sub = if ($NoSubmodules) { '' } else { '--recurse-submodules --shallow-submodules' }
    Invoke-Logged 'deps_fetch.log' "git clone --depth 1 --branch $Ref $sub $Url `"$dir`""
    return $dir
}

# Replace $Find by $Replace in a file (idempotent: skipped when $Replace is already there).
function Edit-File([string]$Path, [string]$Find, [string]$Replace) {
    $t = [IO.File]::ReadAllText($Path)
    if ($t.Contains($Find) -and -not $t.Contains($Replace)) {
        [IO.File]::WriteAllText($Path, $t.Replace($Find, $Replace))
        Write-Host "patched $Path"
    }
}
