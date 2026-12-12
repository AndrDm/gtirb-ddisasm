# Copies the built executables and every DLL they need into <root>\bin\release.
# DLL closure is computed with dumpbin, so only DLLs that are really needed are copied.
param([string]$Install = '', [string]$Out = '')
. "$PSScriptRoot\common.ps1"
if (-not $Install) { $Install = $INSTALL }
if (-not $Out) { $Out = $OUT }
Import-VsDevEnv

$exes = 'ddisasm.exe','gtirb-pprinter.exe','gtirb-compare.exe','souffle.exe'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
# Only remove the build products (exe/dll) so user files in bin\release (example.exe, disasm.cmd, *.gtirb, *.s ...) survive a rebuild.
Get-ChildItem (Join-Path $Out "*.dll") -File -ErrorAction SilentlyContinue | Remove-Item -Force
@('ddisasm','gtirb-pprinter','gtirb-compare','souffle','mcpp') | ForEach-Object { Remove-Item (Join-Path $Out "$_.exe") -Force -ErrorAction SilentlyContinue }

foreach ($e in $exes) {
    $p = Join-Path $Install "bin\$e"
    if (Test-Path $p) { Copy-Item $p $Out -Force } else { Write-Warning "missing $p" }
}
# DLLs built by the suite itself
Get-ChildItem (Join-Path $Install 'bin') -Filter *.dll -ErrorAction SilentlyContinue | Copy-Item -Destination $Out -Force
# mcpp is needed by souffle.exe (datalog preprocessing) when somebody runs souffle from this folder
$mcpp = Join-Path $PREFIX 'bin\mcpp.exe'
if (Test-Path $mcpp) { Copy-Item $mcpp $Out -Force }

# Third-party DLLs: resolve imports of everything in $Out against the dependency prefixes until nothing new appears.
$search = @((Join-Path $PREFIX 'bin'), (Join-Path $VCPKG_TREE 'bin'), (Join-Path $Install 'bin'))
$seen = @{}
do {
    $added = $false
    foreach ($f in Get-ChildItem $Out -Include *.exe,*.dll -Recurse) {
        if ($seen.ContainsKey($f.Name)) { continue }
        $seen[$f.Name] = $true
        $deps = & dumpbin.exe /nologo /dependents $f.FullName | Where-Object { $_ -match '^\s+\S+\.dll\s*$' } | ForEach-Object { $_.Trim() }
        foreach ($d in $deps) {
            if (Test-Path (Join-Path $Out $d)) { continue }
            foreach ($dir in $search) {
                $c = Join-Path $dir $d
                if (Test-Path $c) { Copy-Item $c $Out -Force; $added = $true; break }
            }
        }
    }
} while ($added)
Get-ChildItem $Out | Sort-Object Name | ForEach-Object { "{0,12:N0}  {1}" -f $_.Length, $_.Name }
Write-Host "Collected into $Out"
