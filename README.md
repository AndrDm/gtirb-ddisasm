# gtirb suite for Windows x64

Builds the osadchi forks of **[gtirb](https://github.com/osadchi/gtirb)**, **[souffle](https://github.com/osadchi/souffle)**, **[gtirb-pprinter](https://github.com/osadchi/gtirb-pprinter)**, **[ddisasm](https://github.com/osadchi/gtirb-ddisasm)** and **[gtirb-compare](https://github.com/osadchi/gtirb-compare)** from source with Visual Studio 2026 (x64, Release) and puts all executables and DLLs into `bin\release`.

| Tool | Purpose |
|---|---|
| `ddisasm.exe` | Disassembler: binary (PE) -> GTIRB intermediate representation (`.gtirb`) |
| `gtirb-pprinter.exe` | Pretty printer: GTIRB -> assembly (MASM for PE), optionally assembles and links |
| `gtirb-compare.exe` | Compares two GTIRB files |
| `souffle.exe`, `mcpp.exe` | Datalog compiler / preprocessor used by the ddisasm build |

Supported architectures: x86_32 and x86_64 (ARM32, ARM64 and MIPS32 are switched off, see `CLAUDE.md`).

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

### 2. Print assembly: GTIRB -> MASM

```
gtirb-pprinter example.gtirb --asm example.s
```

Reads `example.gtirb` and writes assembly source `example.s`. For PE files this is MASM syntax for `ml64.exe`. Useful options: `--help`, `--layout` (re-layout code and data, fixes "overlapping element" warnings), `--keep-all`, `--module N` (IR with several modules).

`gtirb-pprinter example.gtirb --binary out.exe` can also assemble and link directly through `ml64`/`link` (run it from an "x64 Native Tools" prompt), but the MASM output needs the fixes below, so `disasm.cmd` does the steps itself.

### 3. Reassemble: MASM -> executable

The raw `example.s` does not assemble as it is: `ml64` rejects jump tables (`DWORD label_in_code - label_in_table` across segments), and the `INCLUDELIB api-ms-win-*.lib` lines name libraries that are not in the SDK. `disasm.cmd` fixes both:

1. `example.s` is copied to `example_masm.s`; the `CONST` segment is merged into `_TEXT`, and the `api-ms-win-*` / `VCRUNTIME140` `INCLUDELIB` lines are removed
2. `ml64 /c example_masm.s` -> `example_masm.obj`
3. `link /ENTRY:__EntryPoint /SUBSYSTEM:CONSOLE example_masm.obj kernel32.lib ntdll.lib synchronization.lib ucrt.lib vcruntime.lib` -> `example_rebuilt.exe`

### The whole round trip: `bin\release\disasm.cmd`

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
- GUI program: set `SUBSYSTEM=WINDOWS` at the top of the rebuild section
- edit the generated `example.s` (patch code, change strings) between steps 2 and 3 to get a modified exe

Verified with a Rust "Hello, world!" console exe: the rebuilt exe prints the same text and returns exit code 0. Larger programs may need further fixes (e.g. in the pprinter's MASM output); check `disasm_run.log`.

### Compare two IRs

```
gtirb-compare a.gtirb b.gtirb
```

## Notes

- `build.cmd` only replaces its own exe/dll files in `bin\release`; your own files there survive.
- `.deps\`, `build\`, `bin\` and `gtirb.slnx` are generated and git-ignored.
