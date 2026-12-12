# VS generates build\gtirb.slnx; AGENTS.md wants gtirb.slnx in the repository root.
# The root copy is the same solution with every project path prefixed by "build\".
. "$PSScriptRoot\common.ps1"
$src = Join-Path $BUILD 'gtirb.slnx'
if (-not (Test-Path $src)) { throw "$src not found - run the CMake configure step first" }
$t = [IO.File]::ReadAllText($src)
# Project paths ("Path=") and dependency references ("Project=") are relative to the solution file.
$t = [regex]::Replace($t, '(\b(?:Path|Project)=")([^"]+\.vcxproj)(")', {
    param($m)
    $p = $m.Groups[2].Value
    if ([IO.Path]::IsPathRooted($p)) { return $m.Value }
    return $m.Groups[1].Value + 'build\' + $p + $m.Groups[3].Value
})
[IO.File]::WriteAllText((Join-Path $ROOT 'gtirb.slnx'), $t)
Write-Host "wrote $ROOT\gtirb.slnx"
