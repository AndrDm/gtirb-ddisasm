# CLAUDE.md - gtirb suite (Windows x64, Visual Studio 2026)

Superbuild of the author's forks of GTIRB, gtirb-pprinter, souffle, ddisasm and gtirb-compare.
Goal of this folder: `build.cmd` produces all executables and DLLs in `bin\release`; `opensolution.cmd`
opens `gtirb.slnx` in Visual Studio 2026 (`AGENTS.md` states the same requirements).

## Layout

| Path | What |
|---|---|
| `gtirb\` | github.com/osadchi/gtirb - GTIRB library (gtirb.dll) |
| `pprinter\` | github.com/osadchi/gtirb-pprinter - gtirb_pprinter.dll, gtirb-pprinter.exe |
| `souffle\` | github.com/osadchi/souffle - datalog compiler, needed while building ddisasm (supports the `compact`/`diagonal` qualifiers) |
| `ddisasm\` | github.com/osadchi/gtirb-ddisasm - ddisasm.exe |
| `compare\` | github.com/osadchi/gtirb-compare - gtirb-compare.exe |
| `CMakeLists.txt` | superbuild: one ExternalProject per component (order: souffle, gtirb -> pprinter -> ddisasm, compare) + `collect` |
| `scripts\` | `setup_deps.ps1`, `build.ps1`, `collect.ps1`, `apply_patches.ps1`, `make_root_slnx.ps1`, `common.ps1` |
| `build.cmd`, `msbuild.cmd`, `setup_deps.cmd`, `opensolution.cmd`, `verify.cmd` | entry points (double-click or run from a console) |
| `.deps\` | third-party (generated, not versioned): vcpkg + Boost/protobuf/mimalloc/zlib, capstone, LIEF, libehp, mcpp, win_flex_bison |
| `build\` | generated: `build\gtirb.slnx` (+ `build\<component>\` trees, `build\install\`, `build\logs\`) |
| `bin\release\` | final output: exe + the DLLs they need (closure computed with dumpbin in `scripts\collect.ps1`) |
| `gtirb.slnx` | root solution = copy of `build\gtirb.slnx` with `build\` prefixed to every project path **and every BuildDependency reference** - unresolved dependencies make VS open the solution empty (`scripts\make_root_slnx.ps1`, run by build.cmd / opensolution.cmd) |

## How to build

- `build.cmd` - everything (Release, x64). First run sets up `.deps` (about 20 min with a warm vcpkg binary cache in
  `%LOCALAPPDATA%\vcpkg\archives`, 1-2 h without), later runs are incremental. `build.cmd nopause` for non-interactive use.
- One component only: `cmake --build build --config Release --target ddisasm` (targets: souffle, gtirb, pprinter, ddisasm,
  compare, collect). Each component also has its own solution for source-level work, e.g. `build\ddisasm\DDISASM.slnx`.
- Logs: `build\logs\status.txt` (one line per step), `build\logs\build.log`, `build\logs\deps_*.log`.
- Tools (souffle.exe, mcpp.exe, cstool.exe, DLLs) are put on PATH by the ExternalProject commands themselves
  (`cmake -E env --modify PATH=path_list_prepend:...`), so no special PATH is needed, also not in the IDE.
- `msbuild.cmd` builds `gtirb.slnx` (Release|x64) with MSBuild, exactly like Build Solution in the IDE; log `build\logs\msbuild.log`.
  In the IDE pick **Release | x64** (the inner builds are always Release anyway).
- Only Release is supported: the dependencies are Release builds, a Debug configuration would not link.
- Environment: Windows, Visual Studio 2026 (generator `Visual Studio 18 2026`), CMake 4.x, git, curl/tar from Windows. Use `cmd`/PowerShell
  for the scripts; `CMAKE_POLICY_VERSION_MINIMUM=3.5` is set for old third-party projects.
- `verify.cmd` runs ddisasm, gtirb-pprinter, gtirb-compare and souffle from `bin\release` with a minimal PATH (missing DLLs show up);
  output in `build\logs\verify.log`.

## Decisions and why

- **x86_32 / x86_64 only**: ARM32, ARM64 and MIPS32 are switched off (`-DDDISASM_ARM_32=OFF ...` in `CMakeLists.txt`).
  Their souffle code fails with `execution plan for version N` errors: the `.plan` hints in `ddisasm\src\datalog\*.dl`
  (use_def_analysis, boundary_value_analysis, code_inference, value_analysis, symbolization) only fit the x86 variants.
  To re-enable them, fix those plans for the other architectures first.
- **souffle** is built as 64-bit domain without curses/zlib/sqlite/libffi; flex/bison are win_flex_bison 2.5.25.
- **LIEF 0.17.6** (static): ddisasm's `PeReader.cpp` uses `LoadConfiguration::se_handler_table()` returning `std::optional`;
  0.16.x does not have that.
- **protobuf 3.21.12** (vcpkg override): gtirb is known to build with this pre-abseil version. The installed gtirb
  package exports `protobuf::libprotobuf` without loading protobuf, so consumers get
  `-DCMAKE_PROJECT_INCLUDE=cmake\preload_protobuf.cmake` (does `find_package(Protobuf CONFIG REQUIRED)`).
- **pprinter** is compiled with `/DBOOST_PROCESS_VERSION=1` (Boost >= 1.88 defaults to Process v2, the code uses v1).
- **gtirb-compare** has hard-coded `Y:/...` default paths; the superbuild passes `GTIRB_SOURCE_DIR` and `GTIRB_BUILD_DIR`
  pointing at the install prefix (same layout), and copies the exe itself (the project has no install rule).
- Tests are off by default (`-DGTIRB_SUITE_ENABLE_TESTS=ON` builds `TestDdisasm.exe`; downloads googletest at configure time).

## Patches (in-place edits of the clean clones, `scripts\apply_patches.ps1`, idempotent, run as pprinter PATCH step)

1. `pprinter\src\gtirb_pprinter\CMakeLists.txt`: `add_subdirectory(test)` wrapped in `if(GTIRB_PPRINTER_ENABLE_TESTS)`.
2. `pprinter\include\gtirb_pprinter\AuxDataSchema.hpp`: adds `gtirb::schema::MasmDataLabelOffsets`
   (`std::map<gtirb::UUID, std::tuple<gtirb::Offset, uint64_t>>`, name `masmDataLabelOffsets`). ddisasm uses it
   (`PeCodeOperands.cpp`, `PeControlEntryRecovery.cpp`, tests) but the pprinter fork does not define it. The type is
   inferred from ddisasm's usage - **the proper fix is to add this struct to the pprinter repository** and then drop
   patch 2 (and patch 1 if fixed upstream). `git status` in `pprinter\` shows these two modified files.

Third-party patches (in `.deps\src`, by `setup_deps.ps1`): mcpp `noconfig.H` set to Windows/MSVC plus a tiny CMakeLists;
libehp: `-fPIC` guarded for MSVC, `/WX` removed, ELFIO cloned from serge1/ELFIO (the original submodule mirror is gone).

## Rules for changes

- Edit sources only in the component folders; never in `build\` or `.deps\`. Keep the patches above minimal.
- After changing a header that other components include (gtirb, pprinter), rebuild downstream: just run `build.cmd` -
  all ExternalProject steps use BUILD_ALWAYS and MSBuild decides what is out of date.
- Do not reintroduce absolute paths (`C:\dd`, `Y:\`) in scripts or CMake files.
- Verify a change with `bin\release\ddisasm.exe --version` (expect `1.9.x ... IA32+X64`) and, for datalog changes, by
  disassembling a real PE/ELF sample; unit tests: `build.cmd` with `-DGTIRB_SUITE_ENABLE_TESTS=ON`
  (earlier result with the fork: 157 of 171 pass; failures need ARM or run from the wrong working directory for `inputs\...`).
- Long builds: the generated `ddisasm_datalog_x86_*` projects (souffle-generated C++) take many minutes and a lot of RAM.

## Troubleshooting

- `Third-party dependencies are not set up` -> run `setup_deps.cmd`.
- A dependency fails to build -> delete its marker `.deps\build\<name>.done` (or the whole `.deps\build\<name>`) and rerun `setup_deps.cmd`.
- Start from scratch: delete `build\` (keeps `.deps`), or `.deps\` too for the third-party libraries (vcpkg cache makes it fast).
- `souffle ... syntax error ... qualifier` -> the souffle clone is not the osadchi fork.
- `'MasmXxx' is not a member of 'gtirb::schema'` -> pprinter header changed/patch missing; run `scripts\apply_patches.ps1`
  and check the pprinter fork for the schema.

## Status (2026-12-12)

First full run on this machine: `build.cmd` OK (deps 15 min thanks to the vcpkg binary cache, components about 22 min),
`bin\release` holds ddisasm.exe, gtirb-pprinter.exe, gtirb-compare.exe, souffle.exe, mcpp.exe and 9 DLLs;
`verify.cmd` passes (ddisasm 1.9.6 IA32+X64, gtirb-pprinter 2.2.6). Not done: running ddisasm on a real binary, unit tests in this layout.

## MASM round trip (bin\release\disasm.cmd, user's own test script)

`disasm.cmd` = ddisasm -> gtirb-pprinter --asm (MASM) -> ml64 -> link -> `example_rebuilt.exe` (log: `disasm_run.log`).
Verified 2026-12-12 with a Rust "Hello, world!" exe (rebuilt exe prints the same, exit code 0). Needed workarounds on `example.s`:
- jump tables `DWORD $L_code-$L_table` in `CONST` fail with A2025 ("operands must be in same segment"): `CONST` is merged into `_TEXT`
  (real fix belongs into gtirb-pprinter's MASM printer);
- `INCLUDELIB api-ms-win-*.lib` / `VCRUNTIME140.lib` do not exist in the SDK: removed, link with `kernel32 ntdll synchronization ucrt vcruntime`;
- link flags: `/ENTRY:__EntryPoint` (symbol always emitted by the pprinter), `/SUBSYSTEM:CONSOLE`.
`scripts\collect.ps1` now only removes build products (dlls, ddisasm/gtirb-pprinter/gtirb-compare/souffle/mcpp .exe) in `bin\release`, so user files survive.
In batch files avoid `%ProgramFiles(x86)%` inside `for /f (...)`: the `)` breaks the parse (use pushd to the folder instead).

## EuroAssembler output (pprinter, syntax `euroasm`)
- `gtirb-pprinter x.gtirb --asm x.asm` now defaults to `euroasm` for PE; `--syntax masm` keeps the MASM output (`--binary` forces masm unless `--syntax` given).
- Implementation: `pprinter/src/gtirb_pprinter/EuroAsmPrettyPrinter.cpp` renders MASM via MasmPrettyPrinter and passes it through `EuroAsmTranslator.cpp` (text-to-text, line based). Imports come from `ImportEntries`; image base fixed 0x400000; CONST merged into `.text` (cross-section label differences are illegal in EuroAssembler); `__ImageBase` -> `__TextStart-1000h`; `call/jmp __imp_X` -> `CALL X`.
- Verified: example.exe -> euroasm.exe -> exe prints "Hello, world!". Standalone test: `bin\release\ea\t_main.cpp` + translator sources, build with g++.

### EuroAsm translator: things the original PE needs that EuroAssembler does not copy
- TLS directory (thread_local data, `_tls_index`, callbacks): regenerated at the end of the output as
  `[.tls] SEGMENT PURPOSE=TLS` from the `TLS_TABLE` entry of `peDataDirectories` (`EuroAsmPrettyPrinter::readTlsDirectory`).
  Without it Rust `thread::current()` hits `UD2`.
- MASM segment `_FPTABLE` is emitted as its own section `[.fptable]`: the UCRT calls VirtualProtect on its page,
  so it must not share a page with ordinary `.data`.
- `MOVZX/MOVSX r,SPL|BPL|SIL|DIL`: EuroAssembler drops the REX prefix (assembles BH/CH/DH/..), so the bytes are emitted with `DB`.
- `CVTSI2SS/SD xmm,[mem]` needs `,DATA=D|Q`, otherwise EuroAssembler emits no code at all.
- `IMAGEREL x` inside operands becomes `RVA#x`; header has `FMA=ENABLED, AMD=ENABLED`.
- Not reproduced: `.rsrc`, load config directory, unwind-info prolog sizes when EuroAssembler picks shorter encodings.
- Debug helper: `bin\release\ea\dbgx.ps1 <exe>` (PowerShell mini debugger: prints exception, registers, return addresses).

### EuroAsm translator: later findings (2026-12-13)
- `OFFSET __ImageBase` used as a 32-bit immediate (flag masks such as `or DWORD PTR [x],OFFSET __ImageBase`, ddisasm mistakes the constant 400000h for the image base) is now emitted as the literal image base. The former `__TextStart:-1000h` was evaluated as -1000h (0FFFFF000h) in 32-bit immediates and broke the calculator example (`syntax error`).
- `.rsrc` is rebuilt from the `peResources` aux data (`[.rsrc] SEGMENT PURPOSE=RESOURCE`, data entries use `DD RVA#rsrc_dN`).
- MASM/ml64: `bin\release\fix_masm.ps1` (called by disasm.cmd) fixes A2015 (single segment class) and A2084/A2070 (64-bit `OFFSET` immediates -> raw bytes + `DD IMAGEREL sym + base`, link with /BASE /FIXED). Hex constants need a leading 0 in MASM.
- Quick check for relocation problems: `objdump -d` both exes and compare instruction by instruction; differences other than a constant +1000h shift of data addresses are bugs.
