# Full build: dependencies (first run only) -> configure -> build all components -> bin\release.
. "$PSScriptRoot\common.ps1"
Write-Status 'BUILD start'
try {
    if (-not (Test-Path (Join-Path $DEPS 'deps.ok'))) {
        & "$PSScriptRoot\setup_deps.ps1"
        if (-not (Test-Path (Join-Path $DEPS 'deps.ok'))) { throw 'dependency setup failed (see build\logs\status.txt)' }
    }
    Import-VsDevEnv
    if (-not (Test-Path (Join-Path $BUILD 'gtirb.slnx'))) {
        Invoke-Logged 'build.log' "cmake -S `"$ROOT`" -B `"$BUILD`" -G `"Visual Studio 18 2026`" -A x64"
    }
    & "$PSScriptRoot\make_root_slnx.ps1"
    Invoke-Logged 'build.log' "cmake --build `"$BUILD`" --config $CONFIG --parallel"
    Write-Status "BUILD DONE -> $OUT"
}
catch {
    Write-Status "BUILD FAILED: $($_.Exception.Message)"
    exit 1
}
