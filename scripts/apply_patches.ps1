# Minimal, idempotent source patches that the clean clones need to build on Windows (MSVC 14.5x, Boost 1.9x).
# They are applied in place; each one is skipped when already applied. See CLAUDE.md ("Patches") for the reasons.
. "$PSScriptRoot\common.ps1"

# --- pprinter: the unit-test folder is added unconditionally although GTIRB_PPRINTER_ENABLE_TESTS=OFF skips googletest
Edit-File "$ROOT\pprinter\src\gtirb_pprinter\CMakeLists.txt" 'add_subdirectory(test)' "if(GTIRB_PPRINTER_ENABLE_TESTS)`n  add_subdirectory(test)`nendif()"

# --- pprinter: aux data schema used by ddisasm (PeCodeOperands, PeControlEntryRecovery) but missing in the pprinter fork.
# Type inferred from ddisasm's usage: symbol UUID -> { byte-interval offset, data width }.
Edit-File "$ROOT\pprinter\include\gtirb_pprinter\AuxDataSchema.hpp" '/// \brief MASM concrete data directive widths at exact byte-interval offsets.' @'
/// \brief MASM data labels at exact byte-interval offsets with their data width.
struct MasmDataLabelOffsets {
  static constexpr const char* Name = "masmDataLabelOffsets";
  typedef std::map<gtirb::UUID, std::tuple<gtirb::Offset, uint64_t>> Type;
};

/// \brief MASM concrete data directive widths at exact byte-interval offsets.
'@
$h = "$ROOT\pprinter\include\gtirb_pprinter\AuxDataSchema.hpp"
$t = [IO.File]::ReadAllText($h)
if ($t -notmatch '#include <tuple>') { [IO.File]::WriteAllText($h, $t.Replace('#include <map>', "#include <map>`n#include <tuple>")); Write-Host "patched $h (tuple)" }
Write-Host 'patches OK'
