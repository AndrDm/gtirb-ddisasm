//===- EuroAsmTranslator.hpp ------------------------------------*- C++ -*-===//
//
// Text-to-text translator: MASM listing (as produced by MasmPrettyPrinter)
// -> EuroAssembler source for a PE x64 executable (PROGRAM Format=PE).
//
//===----------------------------------------------------------------------===//
#ifndef GTIRB_PP_EUROASM_TRANSLATOR_H
#define GTIRB_PP_EUROASM_TRANSLATOR_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace gtirb_pprint {

/// Contents of the PE TLS directory (IMAGE_TLS_DIRECTORY64) of the input.
struct EuroAsmTlsInfo {
  bool Valid = false;
  uint64_t StartRawData = 0;
  uint64_t EndRawData = 0;
  uint64_t AddressOfIndex = 0;
  uint64_t AddressOfCallbacks = 0;
  uint32_t SizeOfZeroFill = 0;
  uint32_t Characteristics = 0;
};

/// One PE resource: .res-style header (sizes, type, name, language) and data.
struct EuroAsmResource {
  std::vector<uint8_t> Header;
  std::vector<uint8_t> Data;
};

struct EuroAsmOptions {
  /// Name of the PROGRAM (must be a valid EuroAssembler symbol).
  std::string ProgramName = "prog";
  /// Entry point label.
  std::string Entry = "__EntryPoint";
  /// Image base used by the generated PE. Kept below 4 GB, because
  /// EuroAssembler emits some absolute 32-bit addresses.
  uint64_t ImageBase = 0x400000;
  /// "CON" or "GUI".
  std::string Subsystem = "CON";
  /// Imported function name -> DLL name ("kernel32.dll").
  std::map<std::string, std::string> ImportDll;
  /// DLL used for imported functions that have no entry in ImportDll.
  std::string DefaultDll = "kernel32.dll";
  /// TLS directory of the original image. EuroAssembler cannot copy it, so
  /// it is regenerated as a segment with PURPOSE=TLS.
  EuroAsmTlsInfo Tls;
  /// Resources (icons, bitmaps, version info ...) of the original image.
  std::vector<EuroAsmResource> Resources;
};

/// Translate a complete MASM listing into EuroAssembler source.
std::string translateMasmToEuroAsm(const std::string& Masm,
                                   const EuroAsmOptions& Options);

} // namespace gtirb_pprint

#endif // GTIRB_PP_EUROASM_TRANSLATOR_H
