# One-time setup of third-party dependencies into <root>\.deps (about 20 minutes with a warm vcpkg binary cache,
# 1-2 hours without). Safe to re-run: finished steps are skipped (marker files in .deps\build).
#   vcpkg   : boost, protobuf 3.21.12, mimalloc, zlib   (pinned vcpkg commit)
#   source  : mcpp 2.7.2, capstone 5.0.6, libehp (+ELFIO), LIEF 0.17.6, win_flex_bison 2.5.25
. "$PSScriptRoot\common.ps1"
Write-Status 'DEPS start'

function Get-Ninja {
    $n = Get-Command ninja -ErrorAction SilentlyContinue
    if ($n) { return $n.Source }
    $cand = Join-Path (Get-VsInstallPath) 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
    if (Test-Path $cand) { return $cand }
    throw 'ninja not found'
}

# Configure + build + install one CMake project with Ninja into $PREFIX.
function Build-Component([string]$Name, [string]$SourceDir, [string[]]$ExtraArgs) {
    $marker = Join-Path $BLD "$Name.done"
    if (Test-Path $marker) { Write-Status "$Name already built (skip)"; return }
    Write-Status "build $Name"
    $bdir = Join-Path $BLD $Name
    $log = "deps_$Name.log"
    $common = @(
        "-S `"$SourceDir`"", "-B `"$bdir`"", '-G Ninja', "-DCMAKE_MAKE_PROGRAM=`"$NINJA`"",
        "-DCMAKE_BUILD_TYPE=$CONFIG", "-DCMAKE_INSTALL_PREFIX=`"$PREFIX`"", "-DCMAKE_PREFIX_PATH=`"$PREFIX`"",
        "-DCMAKE_TOOLCHAIN_FILE=`"$VCPKG\scripts\buildsystems\vcpkg.cmake`"",
        '-DVCPKG_MANIFEST_MODE=OFF', "-DVCPKG_INSTALLED_DIR=`"$VCPKG_INST`"", "-DVCPKG_TARGET_TRIPLET=$TRIPLET",
        '-DCMAKE_POLICY_DEFAULT_CMP0090=NEW'   # no writes to the user package registry
    )
    Invoke-Logged $log ("cmake " + (($common + $ExtraArgs) -join ' '))
    Invoke-Logged $log "cmake --build `"$bdir`" --config $CONFIG --parallel"
    Invoke-Logged $log "cmake --install `"$bdir`" --config $CONFIG"
    New-Item -ItemType File -Force -Path $marker | Out-Null
    Write-Status "build $Name OK"
}

try {
    if (Test-Path (Join-Path $DEPS 'deps.ok')) { Write-Status 'DEPS already complete'; exit 0 }
    Import-VsDevEnv
    $NINJA = Get-Ninja

    # ------------------------------------------------------------ fetch sources
    Write-Status 'fetch third-party sources'
    # libehp's ELFIO submodule points at a deleted mirror; take ELFIO from upstream instead.
    Get-GitSource 'libehp' 'https://github.com/GrammaTech/libehp.git' 'master' -NoSubmodules | Out-Null
    $elfio = Join-Path $SRC 'libehp\third-party\elfio-code'
    if (-not (Test-Path (Join-Path $elfio 'elfio'))) {
        if (Test-Path $elfio) { Remove-Item -Recurse -Force $elfio }
        Invoke-Logged 'deps_fetch.log' "git clone --depth 1 https://github.com/serge1/ELFIO.git `"$elfio`""
    }
    Get-GitSource 'capstone' 'https://github.com/capstone-engine/capstone.git' '5.0.6'  | Out-Null
    Get-GitSource 'LIEF'     'https://github.com/lief-project/LIEF.git'        '0.17.6' | Out-Null
    $mcppDir = Join-Path $SRC 'mcpp-2.7.2'
    if (-not (Test-Path $mcppDir)) {
        $tgz = Join-Path $SRC 'mcpp_2.7.2.orig.tar.gz'
        Invoke-Logged 'deps_fetch.log' "curl.exe -L --fail -o `"$tgz`" https://deb.debian.org/debian/pool/main/m/mcpp/mcpp_2.7.2.orig.tar.gz"
        Invoke-Logged 'deps_fetch.log' "tar.exe -xzf `"$tgz`" -C `"$SRC`""
    }
    # win_flex / win_bison: needed to build souffle
    $wfb = Join-Path $TOOLS 'winflexbison'
    if (-not (Test-Path (Join-Path $wfb 'win_bison.exe'))) {
        New-Item -ItemType Directory -Force -Path $wfb | Out-Null
        $zip = Join-Path $TOOLS 'win_flex_bison-2.5.25.zip'
        Invoke-Logged 'deps_fetch.log' "curl.exe -L --fail -o `"$zip`" https://github.com/lexxmark/winflexbison/releases/download/v2.5.25/win_flex_bison-2.5.25.zip"
        Invoke-Logged 'deps_fetch.log' "tar.exe -xf `"$zip`" -C `"$wfb`""
    }

    # -------------------------------------------------------------------- vcpkg
    if (-not (Test-Path (Join-Path $VCPKG '.git'))) {
        Invoke-Logged 'deps_vcpkg.log' "git clone https://github.com/microsoft/vcpkg.git `"$VCPKG`""
    }
    Invoke-Logged 'deps_vcpkg.log' "git -C `"$VCPKG`" checkout $VCPKG_BASELINE"
    if (-not (Test-Path (Join-Path $VCPKG 'vcpkg.exe'))) {
        Invoke-Logged 'deps_vcpkg.log' "`"$VCPKG\bootstrap-vcpkg.bat`" -disableMetrics"
    }
    $manifestDir = Join-Path $DEPS 'vcpkg-manifest'
    New-Item -ItemType Directory -Force -Path $manifestDir | Out-Null
    Copy-Item -Force (Join-Path $ROOT 'cmake\vcpkg.json') (Join-Path $manifestDir 'vcpkg.json')
    Write-Status 'vcpkg install (boost, protobuf, mimalloc, zlib)'
    $env:VCPKG_ROOT = $VCPKG
    Invoke-Logged 'deps_vcpkg.log' "`"$VCPKG\vcpkg.exe`" install --triplet $TRIPLET --x-install-root=`"$VCPKG_INST`" --clean-after-build" $manifestDir

    # ------------------------------------------------------ source-built deps
    $env:PATH = "$PREFIX\bin;$VCPKG_TREE\bin;$env:PATH"

    # mcpp: souffle runs "mcpp.exe" to preprocess the datalog sources.
    $mcpp = Join-Path $SRC 'mcpp-2.7.2\src'
    Edit-File "$mcpp\noconfig.H" '#define SYSTEM              SYS_FREEBSD' '#define SYSTEM              SYS_WIN32'
    Edit-File "$mcpp\noconfig.H" '#define HOST_COMPILER       GNUC' '#define HOST_COMPILER       MSC'
    @'
cmake_minimum_required(VERSION 3.10)
project(mcpp C)
add_executable(mcpp main.c directive.c eval.c expand.c support.c system.c mbchar.c)
target_compile_definitions(mcpp PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
install(TARGETS mcpp RUNTIME DESTINATION bin)
'@ | Set-Content -Encoding ascii "$mcpp\CMakeLists.txt"
    Build-Component 'mcpp' $mcpp @()

    Build-Component 'capstone' (Join-Path $SRC 'capstone') @(
        '-DBUILD_SHARED_LIBS=ON', '-DBUILD_STATIC_LIBS=OFF',
        '-DCAPSTONE_BUILD_CSTOOL=ON', '-DCAPSTONE_BUILD_TESTS=OFF', '-DCAPSTONE_INSTALL=ON')

    $ehp = Join-Path $SRC 'libehp'
    Edit-File "$ehp\CMakeLists.txt" 'add_compile_options(-fPIC)' "if(NOT MSVC)`n  add_compile_options(-fPIC)`nendif()"
    Edit-File "$ehp\CMakeLists.txt" 'add_compile_options(/WX)' '# /WX removed for newer MSVC'
    Build-Component 'libehp' $ehp @('-DEHP_BUILD_SHARED_LIBS=OFF')

    Build-Component 'LIEF' (Join-Path $SRC 'LIEF') @(
        '-DBUILD_SHARED_LIBS=OFF', '-DLIEF_PYTHON_API=OFF', '-DLIEF_C_API=OFF',
        '-DLIEF_EXAMPLES=OFF', '-DLIEF_TESTS=OFF', '-DLIEF_DOC=OFF', '-DLIEF_USE_CCACHE=OFF', '-DLIEF_INSTALL=ON')

    New-Item -ItemType File -Force -Path (Join-Path $DEPS 'deps.ok') | Out-Null
    Write-Status 'DEPS DONE'
}
catch {
    Write-Status "DEPS FAILED: $($_.Exception.Message)"
    exit 1
}
