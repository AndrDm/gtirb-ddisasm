#include "EuroAsmPrettyPrinter.hpp"
#include "AuxDataUtils.hpp"
#include "EuroAsmTranslator.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <sstream>

namespace gtirb_pprint {

/// Read IMAGE_TLS_DIRECTORY64 of the original PE image.
void EuroAsmPrettyPrinter::readTlsDirectory(EuroAsmTlsInfo& Tls) const {
  const auto* Dirs =
      module.getAuxData<gtirb::schema::PPrinterPeDataDirectories>();
  if (!Dirs)
    return;
  for (const auto& [Name, Addr, Size] : *Dirs) {
    if (Name != "TLS_TABLE" || Size < 0x28 || Addr == 0)
      continue;
    for (const auto& BI : module.findByteIntervalsOn(gtirb::Addr(Addr))) {
      auto Base = BI.getAddress();
      if (!Base || Addr < static_cast<uint64_t>(*Base))
        continue;
      uint64_t Off = Addr - static_cast<uint64_t>(*Base);
      if (Off + 0x28 > BI.getInitializedSize())
        continue;
      const uint8_t* P = BI.rawBytes<uint8_t>() + Off;
      uint64_t Q[4];
      uint32_t D[2];
      std::memcpy(Q, P, 32);
      std::memcpy(D, P + 32, 8);
      Tls.Valid = true;
      Tls.StartRawData = Q[0];
      Tls.EndRawData = Q[1];
      Tls.AddressOfIndex = Q[2];
      Tls.AddressOfCallbacks = Q[3];
      Tls.SizeOfZeroFill = D[0];
      Tls.Characteristics = D[1];
      return;
    }
  }
}

std::ostream& EuroAsmPrettyPrinter::print(std::ostream& out) {
  std::ostringstream Masm;
  MasmPrettyPrinter::print(Masm);

  EuroAsmOptions Opt;
  std::string Name = module.getName();
  auto Dot = Name.rfind('.');
  if (Dot != std::string::npos)
    Name = Name.substr(0, Dot);
  for (auto& C : Name)
    if (!std::isalnum(static_cast<unsigned char>(C)))
      C = '_';
  if (Name.empty() || std::isdigit(static_cast<unsigned char>(Name[0])))
    Name = "p_" + Name;
  // EuroAssembler writes <ProgramName>.exe; do not overwrite the input exe.
  Opt.ProgramName = Name + "_euro";

  auto Types = aux_data::getBinaryType(module);
  if (std::find(Types.begin(), Types.end(), "WINDOWS_GUI") != Types.end())
    Opt.Subsystem = "GUI";

  for (const auto& E : aux_data::getImportEntries(module)) {
    const std::string& Fn = std::get<2>(E);
    std::string Lib = std::get<3>(E);
    if (Fn.empty() || Lib.empty())
      continue;
    std::string Low = Lib;
    for (auto& C : Low)
      C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
    if (Low.size() < 4 || Low.compare(Low.size() - 4, 4, ".dll") != 0)
      Lib += ".dll";
    Opt.ImportDll[Fn] = Lib;
  }

  readTlsDirectory(Opt.Tls);

  for (const auto& [Header, Offset, Size] : aux_data::getPEResources(module)) {
    const auto* BI = gtirb::dyn_cast_or_null<gtirb::ByteInterval>(
        gtirb::Node::getByUUID(context, Offset.ElementId));
    if (!BI || Offset.Displacement + Size > BI->getInitializedSize())
      continue;
    EuroAsmResource R;
    R.Header = Header;
    const uint8_t* D = BI->rawBytes<const uint8_t>() + Offset.Displacement;
    R.Data.assign(D, D + Size);
    Opt.Resources.push_back(std::move(R));
  }

  out << translateMasmToEuroAsm(Masm.str(), Opt);
  return out;
}

std::unique_ptr<PrettyPrinterBase>
EuroAsmPrettyPrinterFactory::create(gtirb::Context& context,
                                    const gtirb::Module& module,
                                    const PrintingPolicy& policy) {
  static const MasmSyntax syntax{};
  return std::make_unique<EuroAsmPrettyPrinter>(context, module, syntax,
                                                policy);
}

} // namespace gtirb_pprint
