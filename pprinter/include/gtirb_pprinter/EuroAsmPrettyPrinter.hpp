//===- EuroAsmPrettyPrinter.hpp ---------------------------------*- C++ -*-===//
//
// EuroAssembler (https://euroassembler.eu) output for PE x64 modules.
// The module is rendered with the MASM printer and then translated to
// EuroAssembler syntax (PROGRAM Format=PE).
//
//===----------------------------------------------------------------------===//
#ifndef GTIRB_PP_EUROASM_PRINTER_H
#define GTIRB_PP_EUROASM_PRINTER_H

#include "MasmPrettyPrinter.hpp"

namespace gtirb_pprint {

class DEBLOAT_PRETTYPRINTER_EXPORT_API EuroAsmPrettyPrinter
    : public MasmPrettyPrinter {
public:
  EuroAsmPrettyPrinter(gtirb::Context& context, const gtirb::Module& module,
                       const MasmSyntax& syntax, const PrintingPolicy& policy)
      : MasmPrettyPrinter(context, module, syntax, policy) {}

  std::ostream& print(std::ostream& out) override;

private:
  void readTlsDirectory(struct EuroAsmTlsInfo& Tls) const;
};

class DEBLOAT_PRETTYPRINTER_EXPORT_API EuroAsmPrettyPrinterFactory
    : public PePrettyPrinterFactory {
public:
  std::unique_ptr<PrettyPrinterBase>
  create(gtirb::Context& context, const gtirb::Module& module,
         const PrintingPolicy& policy) override;
};

} // namespace gtirb_pprint

#endif // GTIRB_PP_EUROASM_PRINTER_H
