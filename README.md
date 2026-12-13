# gtirb ddisasm for Windows x64

Builds the osadchi forks of **gtirb**, **souffle**, **gtirb-pprinter**, **ddisasm** and **gtirb-compare** from source with Visual Studio 2026 (x64, Release) and puts all executables and DLLs into `bin\release`.

| Tool | Purpose |
|---|---|
| `ddisasm.exe` | Disassembler: binary (PE) -> GTIRB intermediate representation (`.gtirb`) |
| `gtirb-pprinter.exe` | Pretty printer: GTIRB -> assembly (EuroAssembler by default, or MASM, for PE), optionally assembles and links |
| `gtirb-compare.exe` | Compares two GTIRB files |
| `souffle.exe`, `mcpp.exe` | Datalog compiler / preprocessor used by the ddisasm build |

Supported architectures: x86_32 and x86_64 (ARM32, ARM64 and MIPS32 are switched off, see `CLAUDE.md`).

## Original Files

[https://github.com/osadchi/gtirb](https://github.com/osadchi/gtirb/)
https://github.com/osadchi/souffle
https://github.com/osadchi/gtirb-ddisasm
https://github.com/osadchi/gtirb-pprinter
https://github.com/osadchi/gtirb-compare

## Layout

| Path | Content |
|---|---|
| `gtirb\ souffle\ pprinter\ ddisasm\ compare\` | Cloned sources of the forks |
| `CMakeLists.txt` | Superbuild (CMake ExternalProject) |
| `scripts\` | PowerShell helpers (dependencies, build, collect, patches) |
| `.deps\` | Third-party libraries (vcpkg, capstone, LIEF, libehp, mcpp ...), created by the build |
| `build\` | CMake build tree and logs (`build\logs`) |
| `bin\release\` | Result: exe and dll files |
| `gtirb.slnx` | Solution for Visual Studio 2026 (generated) |

## Build

Requirements: Visual Studio 2026 with the "Desktop development with C++" workload, CMake 4.x, git, internet access for the first run.

| Command | What it does |
|---|---|
| `build.cmd` | Builds everything (dependencies first, then all components) and fills `bin\release`. First run about 40 min, later runs are incremental. |
| `setup_deps.cmd` | Only the third-party dependencies |
| `opensolution.cmd` | Opens `gtirb.slnx` in Visual Studio (Build -> Rebuild Solution, Release / x64) |
| `msbuild.cmd` | Builds `gtirb.slnx` Release x64 from the command line (log `build\logs\msbuild.log`) |
| `verify.cmd` | Starts the tools with a minimal PATH to check that all DLLs are there (log `build\logs\verify.log`) |

Run `build.cmd` once before `opensolution.cmd`, because it generates `gtirb.slnx`. See `CLAUDE.md` for details, patches and troubleshooting.

## Usage

All tools are in `bin\release` (DLLs next to them, no PATH setup needed). Run commands from that folder or add it to PATH.

### 1. Disassemble: executable -> GTIRB

```
ddisasm.exe example.exe --ir example.gtirb
```

Analyses `example.exe` and writes the result (code, data, symbols, symbolic expressions, PE metadata) to `example.gtirb`. Useful options: `--help`, `--version`, `--debug`. Takes seconds to minutes depending on size.

### 2. Print assembly: GTIRB -> EuroAssembler / MASM

```
gtirb-pprinter example.gtirb --asm example.s            # EuroAssembler (default)
gtirb-pprinter example.gtirb --syntax masm --asm example.s   # MASM
```

Reads `example.gtirb` and writes assembly source `example.s`. For PE files the default is EuroAssembler syntax (`--syntax euroasm`, builds a PE directly with `euroasm.exe`, see `disasm_euro.cmd`); `--syntax masm` gives MASM syntax for `ml64.exe`. Useful options: `--help`, `--layout` (re-layout code and data, fixes "overlapping element" warnings), `--keep-all`, `--module N` (IR with several modules).

`gtirb-pprinter example.gtirb --binary out.exe` can also assemble and link directly through `ml64`/`link` (run it from an "x64 Native Tools" prompt), but the MASM output needs the fixes below, so `disasm.cmd` does the steps itself.

### 3. Reassemble: MASM -> executable

The raw `example.s` does not assemble as it is. `disasm.cmd` prepares it (`fix_masm.ps1`) and builds the missing import libraries (`mkimplibs.ps1`):

1. `fix_masm.ps1 example.s example_masm.s 400000` writes `example_masm.s`:
   - the `CONST` segment is merged into `_TEXT` (`ml64` rejects `DWORD label_in_code - label_in_table` across segments)
   - all `INCLUDELIB` lines are removed (`bcryptprimitives.lib`, `api-ms-win-*.lib` ... are not in the SDK; the needed import libraries are generated in step 3)
   - only one class name per segment (`'CODE' 'DATA'` -> `'CODE'`, otherwise error A2015)
   - for images based below 4 GB (e.g. EuroAssembler-built exes at 0x400000), 64-bit operands with an address (`cmp r64,OFFSET sym`, `push OFFSET sym`: A2084/A2070) become raw bytes + `DD IMAGEREL sym + base`, and `mov QWORD PTR [m],OFFSET sym` becomes two DWORD moves. The file then ends with `; FIXBASE` and is linked with `/BASE:0x400000 /FIXED`.
2. `ml64 /c example_masm.s` -> `example_masm.obj`
3. `mkimplibs.ps1 example.exe` reads the import table of the original and writes one `imp_<dll>.def` per imported DLL; `lib /def` turns them into import libraries (the SDK has none for `msvcrt.dll`, `api-ms-win-*.dll` ...). They are linked before the standard libraries. It also detects the subsystem (CONSOLE or WINDOWS).
4. `link /ENTRY:__EntryPoint /SUBSYSTEM:<detected> example_masm.obj imp_*.lib kernel32.lib ntdll.lib synchronization.lib ucrt.lib vcruntime.lib` -> `example_rebuilt.exe`

### 3b. Reassemble with EuroAssembler: `bin\release\disasm_euro.cmd`

The default EuroAssembler output builds a PE exe directly, without `ml64`/`link`. Copy `euroasm.exe` ([euroassembler.eu](https://euroassembler.eu)) into `bin\release`, put the executable there as `example.exe` and run `disasm_euro.cmd`:

```
ddisasm:        example.exe -> example.gtirb
gtirb-pprinter: example.gtirb -> example_euro.asm
euroasm.exe:    example_euro.asm -> example_euro.exe   (the PROGRAM name is <module>_euro, the input exe is not overwritten)
```

The log is `disasm_euro.log`. The `.asm` is produced by translating the MASM listing, so it carries a few EuroAssembler-specific workarounds:

- Generated header: `EUROASM CPU=X64, SIMD=AVX2, FMA=ENABLED, AMD=ENABLED, AUTOALIGN=NO, NOWARN=2101` (unused-label warnings are off). `SIMD=AVX2` is the default; edit the line if the program needs AVX-512.
- Imports are rebuilt with `IMPORT ... LIB=`; calls go through EuroAssembler's stubs. `.rdata` is merged into `.text`.
- Addresses are written as `label:`, image-relative values as `RVA#label`. The image base stays at 0x400000 (no ASLR), because EuroAssembler emits some absolute 32-bit addresses.
- The TLS directory (thread-local data, `_tls_index`, callbacks) is regenerated as a `[.tls]` segment. Rust programs crash without it.
- The `_FPTABLE` segment gets its own section `.fptable` (the UCRT changes its page protection).
- Instructions EuroAssembler mis-assembles are emitted as bytes (`MOVZX r,DIL/SIL/BPL/SPL`, the `LOCK` prefix as `DB 0F0h`); `CVTSI2SS/SD xmm,[mem]` gets an explicit `DATA=`.
- Resources (`.rsrc`: icons, bitmaps, version info) are rebuilt from the `peResources` data as a `[.rsrc] SEGMENT PURPOSE=RESOURCE`; the manifest and the load-config directory are not reproduced.
- Other segments that hold code (e.g. the `fothk` thunks of MSVC images) are merged into `.text`, otherwise they would not be executable.
- `mov r64,__imp_X` loads the content of the import slot (needed for CRT data imports such as `_fmode`, `_commode`, `_wcmdln`); `OFFSET __ImageBase` used as a flag constant is written as the literal image base.

Verified: Rust "Hello, world!", the minimal EuroAssembler hello, EuroCalc, a Rust Mandelbrot GUI program, a Win32 GUI calculator and a small msvcrt-based launcher rebuild, start and behave like the originals. Larger programs may still need fixes; send the `euroasm` log when something fails.

### The whole MASM round trip: `bin\release\disasm.cmd`

Put the executable as `example.exe` next to `disasm.cmd` and double-click it (or run it). Steps:

```
[1/4] ddisasm: example.exe -> example.gtirb
[2/4] gtirb-pprinter: example.gtirb -> example.s (MASM)
[3/4] prepare MASM source: example.s -> example_masm.s
[4/4] ml64 + link -> example_rebuilt.exe
```

Output: `example.gtirb`, `example.s`, `example_masm.s`, `example_masm.obj`, `example_rebuilt.exe`, and the full console output in `disasm_run.log`. Visual Studio is found automatically with `vswhere` / `vcvars64`.

Adapting it:
- other input file: replace `example` in the script (or copy and rename it)
- GUI/console: the subsystem is taken from the original exe automatically
- edit the generated `example.s` (patch code, change strings) between steps 2 and 3 to get a modified exe

Verified with a Rust "Hello, world!" console exe: the rebuilt exe prints the same text and returns exit code 0. Larger programs may need further fixes (e.g. in the pprinter's MASM output); check `disasm_run.log`.

### Compare two IRs

```
gtirb-compare a.gtirb b.gtirb
```

## Notes

- `build.cmd` only replaces its own exe/dll files in `bin\release`; your own files there survive.
- `.deps\`, `build\`, `bin\` and `gtirb.slnx` are generated and git-ignored.
