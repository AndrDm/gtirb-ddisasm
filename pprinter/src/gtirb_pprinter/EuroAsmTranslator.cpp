//===- EuroAsmTranslator.cpp ------------------------------------*- C++ -*-===//
//
// MASM listing -> EuroAssembler (PE x64) translator. See the header.
//
//===----------------------------------------------------------------------===//
#include "EuroAsmTranslator.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace gtirb_pprint {
namespace {

std::string upper(std::string S) {
  for (auto& C : S)
    C = static_cast<char>(std::toupper(static_cast<unsigned char>(C)));
  return S;
}

std::string trim(const std::string& S) {
  size_t B = 0, E = S.size();
  while (B < E && std::isspace(static_cast<unsigned char>(S[B])))
    ++B;
  while (E > B && std::isspace(static_cast<unsigned char>(S[E - 1])))
    --E;
  return S.substr(B, E - B);
}

bool startsWith(const std::string& S, const std::string& P) {
  return S.compare(0, P.size(), P) == 0;
}

bool isIdChar(char C) {
  return std::isalnum(static_cast<unsigned char>(C)) || C == '_' || C == '$' ||
         C == '@' || C == '?' || C == '.';
}

/// Replace every whole-word occurrence of From by To (outside of quotes).
std::string replaceWord(const std::string& S, const std::string& From,
                        const std::string& To) {
  std::string R;
  char Q = 0;
  for (size_t I = 0; I < S.size();) {
    char C = S[I];
    if (Q) {
      R += C;
      if (C == Q)
        Q = 0;
      ++I;
      continue;
    }
    if (C == '\'' || C == '"') {
      Q = C;
      R += C;
      ++I;
      continue;
    }
    if (S.compare(I, From.size(), From) == 0 &&
        (I == 0 || !isIdChar(S[I - 1])) &&
        (I + From.size() >= S.size() || !isIdChar(S[I + From.size()]))) {
      R += To;
      I += From.size();
      continue;
    }
    R += C;
    ++I;
  }
  return R;
}

/// Convert MASM hex literals (0ccH) into EuroAssembler ones (0CCh),
/// leaving quoted strings alone.
std::string fixNumbers(const std::string& S) {
  std::string R;
  char Q = 0;
  for (size_t I = 0; I < S.size();) {
    char C = S[I];
    if (Q) {
      R += C;
      if (C == Q)
        Q = 0;
      ++I;
      continue;
    }
    if (C == '\'' || C == '"') {
      Q = C;
      R += C;
      ++I;
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(C)) &&
        (I == 0 || !isIdChar(S[I - 1]))) {
      size_t J = I;
      while (J < S.size() && std::isxdigit(static_cast<unsigned char>(S[J])))
        ++J;
      if (J < S.size() && (S[J] == 'h' || S[J] == 'H') &&
          (J + 1 >= S.size() || !isIdChar(S[J + 1]))) {
        R += upper(S.substr(I, J - I));
        R += 'h';
        I = J + 1;
        continue;
      }
      // plain number / identifier tail: copy the whole word
      J = I;
      while (J < S.size() && isIdChar(S[J]))
        ++J;
      R += S.substr(I, J - I);
      I = J;
      continue;
    }
    R += C;
    ++I;
  }
  return R;
}

/// Split at top-level commas (outside quotes and brackets/parentheses).
std::vector<std::string> splitOperands(const std::string& S) {
  std::vector<std::string> Out;
  std::string Cur;
  int Depth = 0;
  char Q = 0;
  for (char C : S) {
    if (Q) {
      Cur += C;
      if (C == Q)
        Q = 0;
      continue;
    }
    if (C == '\'' || C == '"') {
      Q = C;
      Cur += C;
    } else if (C == '[' || C == '(') {
      ++Depth;
      Cur += C;
    } else if (C == ']' || C == ')') {
      --Depth;
      Cur += C;
    } else if (C == ',' && Depth == 0) {
      Out.push_back(trim(Cur));
      Cur.clear();
    } else
      Cur += C;
  }
  if (!trim(Cur).empty() || !Out.empty())
    Out.push_back(trim(Cur));
  return Out;
}

bool isReg(const std::string& Raw) {
  static const std::set<std::string> Names = {
      "AL",  "AH",  "BL",  "BH",  "CL",  "CH",  "DL",  "DH",  "AX",   "BX",
      "CX",  "DX",  "SI",  "DI",  "SP",  "BP",  "EAX", "EBX", "ECX",  "EDX",
      "ESI", "EDI", "ESP", "EBP", "RAX", "RBX", "RCX", "RDX", "RSI",  "RDI",
      "RSP", "RBP", "SIL", "DIL", "SPL", "BPL"};
  std::string S = upper(Raw);
  if (Names.count(S))
    return true;
  if (S.size() >= 2 && S[0] == 'R' && std::isdigit(static_cast<unsigned char>(S[1]))) {
    size_t I = 1;
    while (I < S.size() && std::isdigit(static_cast<unsigned char>(S[I])))
      ++I;
    return I == S.size() || (I + 1 == S.size() && std::string("DWB").find(S[I]) != std::string::npos);
  }
  for (const char* P : {"XMM", "YMM", "ZMM", "MM"}) {
    std::string Pre = P;
    if (startsWith(S, Pre) && S.size() > Pre.size() &&
        std::all_of(S.begin() + Pre.size(), S.end(), [](char C) {
          return std::isdigit(static_cast<unsigned char>(C));
        }))
      return true;
  }
  return false;
}

struct Operand {
  std::string Text;   // translated text
  bool IsMem = false; // memory reference
  char Size = 0;      // B W D Q X(xmm) Y(ymm) or 0
  bool IsReg = false;
};

char sizeLetter(const std::string& Kw) {
  std::string K = upper(Kw);
  if (K == "BYTE")
    return 'B';
  if (K == "WORD")
    return 'W';
  if (K == "DWORD")
    return 'D';
  if (K == "QWORD")
    return 'Q';
  if (K == "XMMWORD" || K == "OWORD")
    return 'X';
  if (K == "YMMWORD")
    return 'Y';
  if (K == "FWORD" || K == "TBYTE")
    return 'T';
  return 0;
}

const std::string ImageBaseExpr = "__TextStart-1000h";

class Translator {
public:
  Translator(const EuroAsmOptions& O) : Opt(O) {}

  /// Regenerate the PE TLS directory (thread_local data, _tls_index and TLS
  /// callbacks). Without it every access to thread-local storage is wrong.
  void emitTlsDirectory() {
    const EuroAsmTlsInfo& T = Opt.Tls;
    if (!T.Valid)
      return;
    const std::string Text = Out.str();
    auto Sym = [&](uint64_t V, bool Required, std::string& Res) {
      if (V == 0) {
        Res = "0";
        return !Required;
      }
      char B[40];
      std::snprintf(B, sizeof B, "$L_%llx", static_cast<unsigned long long>(V));
      std::string Name = B;
      if (Text.find(Name + ":") == std::string::npos)
        return false;
      Res = Name;
      return true;
    };
    std::string S, E, I, C;
    if (!Sym(T.StartRawData, true, S) || !Sym(T.EndRawData, true, E) ||
        !Sym(T.AddressOfIndex, true, I) || !Sym(T.AddressOfCallbacks, false, C)) {
      Out << "; TLS directory of the original image could not be recreated\n";
      return;
    }
    char B[64];
    Out << "[.tls] SEGMENT PURPOSE=TLS\n";
    Out << "          ALIGN 8\n";
    Out << "          DQ " << S << "\n";
    Out << "          DQ " << E << "\n";
    Out << "          DQ " << I << "\n";
    Out << "          DQ " << C << "\n";
    Out << "          DD " << T.SizeOfZeroFill << "\n";
    std::snprintf(B, sizeof B, "%08Xh", T.Characteristics);
    Out << "          DD 0" << B << "\n";
  }


  /// Rebuild the PE resource directory (.rsrc) from the .res-style headers
  /// kept in the "peResources" aux data: type/name/language tree + data.
  void emitResources() {
    struct Key {
      bool Named = false;
      std::u16string Name;
      uint32_t Id = 0;
      bool operator<(const Key& O) const {
        if (Named != O.Named)
          return Named; // named entries first
        return Named ? Name < O.Name : Id < O.Id;
      }
    };
    struct Item {
      Key Type, Name;
      uint16_t Lang = 0;
      size_t Idx = 0;
    };
    auto rd16 = [](const std::vector<uint8_t>& B, size_t O) {
      return static_cast<uint32_t>(B[O] | (B[O + 1] << 8));
    };
    auto rd32 = [&](const std::vector<uint8_t>& B, size_t O) {
      return rd16(B, O) | (rd16(B, O + 2) << 16);
    };
    std::vector<Item> Items;
    for (size_t I = 0; I < Opt.Resources.size(); ++I) {
      const auto& H = Opt.Resources[I].Header;
      if (H.size() < 32)
        continue;
      size_t Pos = 8;
      Key K[2];
      bool Ok = true;
      for (int J = 0; J < 2 && Ok; ++J) {
        if (Pos + 2 > H.size()) {
          Ok = false;
          break;
        }
        if (rd16(H, Pos) == 0xFFFF) {
          if (Pos + 4 > H.size()) {
            Ok = false;
            break;
          }
          K[J].Id = rd16(H, Pos + 2);
          Pos += 4;
        } else {
          K[J].Named = true;
          while (Pos + 2 <= H.size() && rd16(H, Pos) != 0) {
            K[J].Name.push_back(static_cast<char16_t>(rd16(H, Pos)));
            Pos += 2;
          }
          Pos += 2;
        }
      }
      Pos = (Pos + 3) & ~size_t(3);
      if (!Ok || Pos + 16 > H.size())
        continue;
      Item It;
      It.Type = K[0];
      It.Name = K[1];
      It.Lang = static_cast<uint16_t>(rd16(H, Pos + 6));
      It.Idx = I;
      Items.push_back(It);
    }
    if (Items.empty())
      return;
    (void)rd32;

    std::map<Key, std::map<Key, std::map<uint16_t, size_t>>> Tree;
    for (const auto& It : Items)
      Tree[It.Type][It.Name][It.Lang] = It.Idx;

    std::vector<uint8_t> Buf;
    std::vector<std::pair<size_t, size_t>> Fix;     // buf offset -> resource
    std::vector<std::pair<size_t, size_t>> BlobPos; // buf offset -> resource
    auto put16 = [&](uint32_t V) {
      Buf.push_back(V & 255);
      Buf.push_back((V >> 8) & 255);
    };
    auto put32 = [&](uint32_t V) {
      put16(V & 0xFFFF);
      put16(V >> 16);
    };
    auto setv = [&](size_t O, uint32_t V) {
      for (int B = 0; B < 4; ++B)
        Buf[O + B] = (V >> (8 * B)) & 255;
    };
    // Pending name strings: (entry offset, name)
    std::vector<std::pair<size_t, std::u16string>> Names;
    auto dirHeader = [&](size_t Named, size_t Ids) {
      put32(0);
      put32(0);
      put16(0);
      put16(0);
      put16(static_cast<uint32_t>(Named));
      put16(static_cast<uint32_t>(Ids));
    };
    auto countNamed = [](const auto& M) {
      size_t N = 0;
      for (const auto& E : M)
        if (E.first.Named)
          ++N;
      return N;
    };
    // Directory tables are written breadth-first; offsets patched later.
    struct Pending {
      size_t EntryOff;
      int Level;
      const void* Map;
    };
    std::vector<Pending> Queue;
    // Level 1
    dirHeader(countNamed(Tree), Tree.size() - countNamed(Tree));
    std::vector<size_t> L1Entries;
    for (const auto& [K1, M2] : Tree) {
      size_t E = Buf.size();
      put32(0);
      put32(0);
      if (K1.Named)
        Names.push_back({E, K1.Name});
      else
        setv(E, K1.Id);
      Queue.push_back({E, 2, &M2});
    }
    size_t Head = 0;
    while (Head < Queue.size()) {
      Pending P = Queue[Head++];
      size_t Dir = Buf.size();
      setv(P.EntryOff + 4, 0x80000000u | static_cast<uint32_t>(Dir));
      if (P.Level == 2) {
        const auto& M =
            *static_cast<const std::map<Key, std::map<uint16_t, size_t>>*>(
                P.Map);
        dirHeader(countNamed(M), M.size() - countNamed(M));
        for (const auto& [K2, M3] : M) {
          size_t E = Buf.size();
          put32(0);
          put32(0);
          if (K2.Named)
            Names.push_back({E, K2.Name});
          else
            setv(E, K2.Id);
          Queue.push_back({E, 3, &M3});
        }
      } else {
        const auto& M = *static_cast<const std::map<uint16_t, size_t>*>(P.Map);
        dirHeader(0, M.size());
        for (const auto& [Lang, Idx] : M) {
          size_t E = Buf.size();
          put32(Lang);
          put32(0); // patched below: offset of IMAGE_RESOURCE_DATA_ENTRY
          Fix.push_back({E + 4, Idx});
        }
      }
    }
    // Data entries (16 bytes each).
    std::vector<size_t> DataEntryOff;
    for (auto& F : Fix) {
      size_t E = Buf.size();
      setv(F.first, static_cast<uint32_t>(E));
      DataEntryOff.push_back(E);
      put32(0); // RVA of data, emitted as RVA# fixup
      put32(static_cast<uint32_t>(Opt.Resources[F.second].Data.size()));
      put32(0); // code page
      put32(0);
    }
    // Name strings.
    for (auto& [E, Name] : Names) {
      setv(E, 0x80000000u | static_cast<uint32_t>(Buf.size()));
      put16(static_cast<uint32_t>(Name.size()));
      for (char16_t C : Name)
        put16(C);
    }
    while (Buf.size() % 4)
      Buf.push_back(0);
    size_t TableEnd = Buf.size();
    // Data blobs.
    for (size_t I = 0; I < Fix.size(); ++I) {
      BlobPos.push_back({Buf.size(), Fix[I].second});
      const auto& D = Opt.Resources[Fix[I].second].Data;
      Buf.insert(Buf.end(), D.begin(), D.end());
      while (Buf.size() % 4)
        Buf.push_back(0);
    }
    (void)TableEnd;

    // Events sorted by offset: RVA fixups and blob labels.
    std::map<size_t, std::string> Ev;
    for (size_t I = 0; I < DataEntryOff.size(); ++I)
      Ev[DataEntryOff[I]] = "          DD RVA#rsrc_d" + std::to_string(I) + "\n";
    std::map<size_t, std::string> Lab;
    for (size_t I = 0; I < BlobPos.size(); ++I)
      Lab[BlobPos[I].first] = "rsrc_d" + std::to_string(I) + ":\n";

    Out << "[.rsrc] SEGMENT PURPOSE=RESOURCE\n";
    size_t Pos = 0;
    auto bytes = [&](size_t From, size_t To) {
      while (From < To) {
        size_t N = std::min<size_t>(16, To - From);
        Out << "          DB ";
        for (size_t I = 0; I < N; ++I) {
          char B[8];
          std::snprintf(B, sizeof B, "%u", Buf[From + I]);
          Out << (I ? "," : "") << B;
        }
        Out << "\n";
        From += N;
      }
    };
    std::set<size_t> Stops;
    for (auto& E : Ev)
      Stops.insert(E.first);
    for (auto& E : Lab)
      Stops.insert(E.first);
    for (size_t Stop : Stops) {
      bytes(Pos, Stop);
      Pos = Stop;
      if (Lab.count(Stop))
        Out << Lab[Stop];
      if (Ev.count(Stop)) {
        Out << Ev[Stop];
        Pos = Stop + 4; // the DWORD placeholder is replaced by DD RVA#
      }
    }
    bytes(Pos, Buf.size());
  }

  std::string run(const std::string& Masm) {
    std::vector<std::string> Lines;
    {
      std::istringstream In(Masm);
      std::string L;
      while (std::getline(In, L)) {
        if (!L.empty() && L.back() == '\r')
          L.pop_back();
        Lines.push_back(L);
      }
    }
    // Pass 1: imports.
    std::map<std::string, std::vector<std::string>> ByDll;
    std::set<std::string> Seen;
    for (const auto& L : Lines) {
      if (!startsWith(L, "EXTERN __imp_"))
        continue;
      size_t E = L.find(':');
      std::string Name = L.substr(13, E - 13);
      if (!Seen.insert(Name).second)
        continue;
      auto It = Opt.ImportDll.find(Name);
      ByDll[It != Opt.ImportDll.end() ? It->second : Opt.DefaultDll]
          .push_back(Name);
    }
    Imports = Seen;

    Out << "; Generated by gtirb-pprinter (euroasm syntax)\n";
    Out << "EUROASM CPU=X64, SIMD=AVX2, FMA=ENABLED, AMD=ENABLED, AUTOALIGN=NO, NOWARN=2101\n";
    char Buf[64];
    std::snprintf(Buf, sizeof Buf, "%llXh",
                  static_cast<unsigned long long>(Opt.ImageBase));
    Out << Opt.ProgramName << " PROGRAM Format=PE,Width=64,Entry=" << Opt.Entry
        << ",ImageBase=0" << Buf << ",Subsystem=" << Opt.Subsystem << "\n";
    for (auto& [Dll, Names] : ByDll) {
      std::sort(Names.begin(), Names.end());
      for (size_t I = 0; I < Names.size(); I += 8) {
        Out << "          IMPORT ";
        for (size_t J = I; J < Names.size() && J < I + 8; ++J)
          Out << Names[J] << ",";
        Out << " LIB=\"" << Dll << "\"\n";
      }
    }

    for (const auto& L : Lines)
      line(L);
    flushBytes();
    emitTlsDirectory();
    emitResources();
    Out << "          ENDPROGRAM " << Opt.ProgramName << "\n";
    return Out.str();
  }

private:
  const EuroAsmOptions& Opt;
  std::ostringstream Out;
  std::set<std::string> Imports;
  bool TextStarted = false;

  // pending DB group
  std::string PendLabel;
  std::vector<std::string> PendBytes;

  void flushBytes() {
    if (PendBytes.empty() && PendLabel.empty())
      return;
    if (PendBytes.empty()) {
      Out << PendLabel << ":\n";
    } else {
      std::string Lab = PendLabel.empty() ? "" : PendLabel + ":";
      Out << Lab;
      if (Lab.size() < 10)
        Out << std::string(10 - Lab.size(), ' ');
      else
        Out << ' ';
      Out << "DB ";
      for (size_t I = 0; I < PendBytes.size(); ++I)
        Out << (I ? "," : "") << PendBytes[I];
      Out << "\n";
    }
    PendLabel.clear();
    PendBytes.clear();
  }

  void emit(const std::string& Label, const std::string& Body) {
    flushBytes();
    if (!Label.empty())
      Out << Label << ":\n";
    if (!Body.empty())
      Out << "          " << Body << "\n";
  }

  bool IdataMode = false;
  std::vector<std::string> IdataLabels; // labels waiting for an instruction

  void section(const std::string& Name, const std::string& Attr = "") {
    flushBytes();
    IdataLabels.clear();
    {
      std::string U = upper(Name);
      IdataMode = U.find("IDATA") != std::string::npos;
    }
    if (IdataMode) {
      // The import tables are rebuilt by EuroAssembler (IMPORT). Only code
      // stubs (jmp [IAT]) found in this segment are kept, inside .text.
      return;
    }
    // Any other segment that holds code (e.g. "fothk" thunks of MSVC images)
    // must stay executable: put it into .text.
    const std::string AU = upper(Attr);
    const bool ExecSeg = AU.find("EXECUTE") != std::string::npos ||
                         AU.find("'CODE'") != std::string::npos;
    if (Name == "_TEXT" || Name == "CONST" || Name == ".text" ||
        Name == ".rdata" ||
        (ExecSeg && Name != "_DATA" && Name != ".data" && Name != "_BSS")) {
      Out << "[.text]\n";
      if (!TextStarted) {
        TextStarted = true;
        Out << "__TextStart:\n";
      }
    } else if (Name == "_DATA" || Name == ".data") {
      Out << "[.data]\n";
    } else if (Name == "PDATA" || Name == ".pdata") {
      Out << "[.pdata] SEGMENT PURPOSE=EXCEPTION\n";
    } else if (Name == "_BSS" || Name == ".bss") {
      Out << "[.bss]\n";
    } else if (upper(Name) == "_FPTABLE" || Name == ".fptable") {
      // The UCRT toggles the page protection of this table with
      // VirtualProtect, so it needs a page of its own.
      Out << "[.fptable] SEGMENT PURPOSE=DATA\n";
    } else {
      Out << "[.data] ; MASM segment " << Name << "\n";
    }
  }

  // ---- operands ---------------------------------------------------------
  Operand operand(const std::string& Mn, const std::string& Raw) {
    Operand Op;
    std::string S = trim(Raw);
    std::string Mnu = upper(Mn);
    bool Branch = (Mnu == "CALL" || Mnu == "JMP");
    // size PTR prefix
    size_t Sp = S.find_first_of(" \t");
    if (Sp != std::string::npos) {
      char Sz = sizeLetter(S.substr(0, Sp));
      if (Sz) {
        std::string Rest = trim(S.substr(Sp));
        if (startsWith(upper(Rest), "PTR")) {
          Op.Size = Sz;
          S = trim(Rest.substr(3));
          Op.IsMem = true;
        }
      }
    }
    // imported symbol used directly
    if (startsWith(S, "__imp_") && S.find('[') == std::string::npos) {
      std::string Fn = S.substr(6);
      if (Branch) {
        Op.Text = Fn;
        Op.IsMem = false;
        Op.Size = 0;
      } else {
        Op.Text = "[" + Fn + "]";
        Op.IsMem = false;
        Op.Size = 0;
        Op.Text = "@IMPLOAD:" + Fn;
      }
      return Op;
    }
    // memory operand with segment override  GS:[88]
    if (S.size() > 4 && S[2] == ':' && S[3] == '[' && S.back() == ']' &&
        std::isalpha(static_cast<unsigned char>(S[0]))) {
      S = "[" + upper(S.substr(0, 2)) + ":" + S.substr(4);
      Op.IsMem = true;
    } else if (!S.empty() && S[0] == '[') {
      Op.IsMem = true;
    } else if (Op.IsMem) {
      // "QWORD PTR sym" -> [sym]
      S = "[" + S + "]";
    }
    if (startsWith(upper(S), "OFFSET ")) {
      // address of a label as immediate: "sym" or "sym+n" -> "sym:" / "sym:+n"
      std::string R = trim(S.substr(7));
      if (startsWith(R, "__ImageBase")) {
        // The image is linked at a fixed base, so use the literal value:
        // `__TextStart:-1000h` is evaluated as -1000h inside 32-bit
        // immediates (e.g. flag masks like `or DWORD PTR [x],OFFSET __ImageBase`).
        char IB[40];
        std::snprintf(IB, sizeof IB, "0%llXh",
                      static_cast<unsigned long long>(Opt.ImageBase));
        R = IB + R.substr(11);
        S = R;
        R.clear();
      }
      size_t E = 0;
      while (E < R.size() && isIdChar(R[E]))
        ++E;
      if (!R.empty() || S.compare(0, 6, "OFFSET") == 0)
        S = R.empty() ? S : R.substr(0, E) + ":" + R.substr(E);
      Op.IsMem = false;
      Op.Size = 0;
    }
    S = replaceWord(S, "__ImageBase", ImageBaseExpr);
    S = fixNumbers(S);
    // image-relative displacement:  [R13+RDI*8+(IMAGEREL sym)]
    for (size_t P; (P = S.find("IMAGEREL ")) != std::string::npos;)
      S.replace(P, 9, "RVA#");
    if (isReg(S))
      Op.IsReg = true;
    Op.Text = S;
    return Op;
  }

  static bool isStringOp(const std::string& M) {
    static const std::set<std::string> S = {
        "movsb", "movsw", "movsd_str", "movsq", "stosb", "stosw", "stosd",
        "stosq", "lodsb", "lodsw", "lodsd", "lodsq", "scasb", "scasw",
        "scasd", "scasq", "cmpsb", "cmpsw", "cmpsq"};
    return S.count(M) != 0;
  }

  // EuroAssembler warns (W2356) about LOCK on every instruction, although the
  // prefix is accepted. Emit the prefix byte separately instead.
  std::string instruction(std::string Text) {
    std::string T = trim(Text);
    if (T.size() > 5 && (T[4] == ' ' || T[4] == '\t')) {
      std::string W = T.substr(0, 4);
      for (auto& C : W)
        C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
      if (W == "lock")
        return "DB 0F0h\n          " + instructionNoLock(trim(T.substr(5)));
    }
    return instructionNoLock(Text);
  }

  std::string instructionNoLock(std::string Text) {
    // prefixes
    std::string Prefix;
    for (;;) {
      size_t Sp = Text.find_first_of(" \t");
      std::string W = Sp == std::string::npos ? Text : Text.substr(0, Sp);
      std::string Wl = W;
      for (auto& C : Wl)
        C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
      if (Wl == "lock" || Wl == "rep" || Wl == "repe" || Wl == "repne" ||
          Wl == "repz" || Wl == "repnz") {
        Prefix += upper(Wl) + " ";
        Text = Sp == std::string::npos ? "" : trim(Text.substr(Sp));
        continue;
      }
      break;
    }
    size_t Sp = Text.find_first_of(" \t");
    std::string Mn = Sp == std::string::npos ? Text : Text.substr(0, Sp);
    std::string Mnl = Mn;
    for (auto& C : Mnl)
      C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
    std::string Rest = Sp == std::string::npos ? "" : trim(Text.substr(Sp));

    if (Mnl == "int" && Rest == "3")
      return Prefix + "INT3";
    if (isStringOp(Mnl))
      return Prefix + upper(Mnl);

    std::vector<Operand> Ops;
    if (!Rest.empty())
      for (const auto& O : splitOperands(Rest))
        Ops.push_back(operand(Mn, O));

    // import loads:  mov R,__imp_X -> lea R,[X]
    for (size_t I = 0; I < Ops.size(); ++I) {
      if (startsWith(Ops[I].Text, "@IMPLOAD:")) {
        std::string Fn = Ops[I].Text.substr(9);
        if (Mnl == "mov" && I == 1 && Ops.size() == 2 && Ops[0].IsReg &&
            Ops[0].Text.size() >= 2 && Ops[0].Text.size() <= 3 &&
            (upper(Ops[0].Text)[0] == 'R')) {
          // The original loads the *content* of the IAT slot (the address of
          // an imported function or, for CRT data like _fmode, the address of
          // the variable). The thunk generated by IMPORT is `jmp [slot]`
          // (FF 24 25 abs32), so the slot address is the dword at thunk+3.
          std::string R64 = upper(Ops[0].Text), R32;
          if (R64.size() >= 2 && isdigit(static_cast<unsigned char>(R64[1])))
            R32 = R64 + "D";
          else
            R32 = "E" + R64.substr(1);
          return Prefix + "MOV " + R32 + ",[" + Fn + "+3]\n          MOV " +
                 R64 + ",[" + R64 + "]";
        }
        if (Mnl == "mov") {
          Mnl = "lea";
          Ops[I].Text = "[" + Fn + "]";
        } else {
          Ops[I].Text = "[" + Fn + "]";
        }
      }
    }

    // EuroAssembler omits the REX prefix for MOVZX/MOVSX with SPL/BPL/SIL/DIL
    // as source (it assembles to BH/CH/DH/..), so emit the bytes directly.
    if ((Mnl == "movzx" || Mnl == "movsx") && Ops.size() == 2 &&
        Ops[0].IsReg && Ops[1].IsReg) {
      std::string Src = upper(Ops[1].Text), Dst = upper(Ops[0].Text);
      int SrcNo = Src == "SPL" ? 4 : Src == "BPL" ? 5 : Src == "SIL" ? 6
                  : Src == "DIL" ? 7 : -1;
      if (SrcNo >= 0) {
        static const char* R16[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI",
                                    "DI"};
        static const char* R32[] = {"EAX", "ECX", "EDX", "EBX",
                                    "ESP", "EBP", "ESI", "EDI"};
        static const char* R64[] = {"RAX", "RCX", "RDX", "RBX",
                                    "RSP", "RBP", "RSI", "RDI"};
        int DstNo = -1, Width = 0;
        for (int I = 0; I < 8; ++I) {
          if (Dst == R16[I]) { DstNo = I; Width = 16; }
          if (Dst == R32[I]) { DstNo = I; Width = 32; }
          if (Dst == R64[I]) { DstNo = I; Width = 64; }
        }
        if (DstNo < 0 && Dst.size() >= 2 && Dst[0] == 'R' &&
            std::isdigit(static_cast<unsigned char>(Dst[1]))) {
          char Suf = Dst.back();
          std::string Num = Dst.substr(1);
          if (Suf == 'W' || Suf == 'D')
            Num.pop_back();
          int N = std::atoi(Num.c_str());
          if (N >= 8 && N <= 15) {
            DstNo = N;
            Width = Suf == 'W' ? 16 : Suf == 'D' ? 32 : 64;
          }
        }
        if (DstNo >= 0) {
          char B[160];
          int Rex = 0x40 | (Width == 64 ? 8 : 0) | (DstNo >= 8 ? 4 : 0);
          int Modrm = 0xC0 | ((DstNo & 7) << 3) | SrcNo;
          int Op2 = Mnl == "movzx" ? 0xB6 : 0xBE;
          if (Width == 16)
            std::snprintf(B, sizeof B, "DB 066h,0%02Xh,00Fh,0%02Xh,0%02Xh",
                          Rex, Op2, Modrm);
          else
            std::snprintf(B, sizeof B, "DB 0%02Xh,00Fh,0%02Xh,0%02Xh", Rex,
                          Op2, Modrm);
          return Prefix + B + "  ; " + upper(Mnl) + " " + Dst + "," + Src;
        }
      }
    }

    // DATA= size hint
    std::string Data;
    int MemIdx = -1;
    for (size_t I = 0; I < Ops.size(); ++I)
      if (Ops[I].IsMem && Ops[I].Size)
        MemIdx = static_cast<int>(I);
    if (MemIdx >= 0 && Mnl != "lea") {
      char Sz = Ops[MemIdx].Size;
      bool NeedData;
      bool Shift = (Mnl == "shl" || Mnl == "sal" || Mnl == "shr" ||
                    Mnl == "sar" || Mnl == "rol" || Mnl == "ror" ||
                    Mnl == "rcl" || Mnl == "rcr");
      if (Mnl == "movzx" || Mnl == "movsx" || Mnl == "cvtsi2ss" ||
          Mnl == "cvtsi2sd") {
        NeedData = true;
      } else if (Mnl == "movsxd") {
        NeedData = false;
      } else {
        bool RegSizes = false;
        for (size_t I = 0; I < Ops.size(); ++I) {
          if (static_cast<int>(I) == MemIdx || !Ops[I].IsReg)
            continue;
          if (Shift && upper(Ops[I].Text) == "CL")
            continue;
          RegSizes = true;
        }
        NeedData = !RegSizes;
      }
      if (NeedData && Sz != 'X' && Sz != 'Y' && Sz != 'T')
        Data = std::string(",DATA=") + Sz;
      else if (NeedData && Sz == 'X')
        Data = ",DATA=X";
    }

    std::string R = Prefix + upper(Mnl);
    for (size_t I = 0; I < Ops.size(); ++I)
      R += (I ? "," : " ") + Ops[I].Text;
    R += Data;
    return R;
  }

  // ---- data directives --------------------------------------------------
  /// EuroAssembler's preprocessor expands %name even inside strings, so a
  /// quoted string with '%' is split into pieces with the byte 025h.
  static std::string escapePercent(const std::string& E) {
    if (E.size() < 2 || (E[0] != '\'' && E[0] != '"') ||
        E.find('%') == std::string::npos)
      return E;
    char Q = E[0];
    std::vector<std::string> Parts;
    std::string Cur;
    for (size_t I = 1; I + 1 < E.size(); ++I) {
      if (E[I] == '%') {
        if (!Cur.empty())
          Parts.push_back(Q + Cur + Q);
        Cur.clear();
        Parts.push_back("025h");
      } else
        Cur += E[I];
    }
    if (!Cur.empty())
      Parts.push_back(Q + Cur + Q);
    std::string R;
    for (size_t I = 0; I < Parts.size(); ++I)
      R += (I ? "," : "") + Parts[I];
    return R;
  }

  std::string dataValues(const std::string& Rest) {
    std::vector<std::string> V = splitOperands(Rest);
    std::string R;
    for (size_t I = 0; I < V.size(); ++I) {
      std::string E = V[I];
      // IMAGEREL sym  -> RVA#sym
      size_t P;
      while ((P = E.find("IMAGEREL ")) != std::string::npos) {
        E.replace(P, 9, "RVA#");
      }
      E = replaceWord(E, "__ImageBase", ImageBaseExpr);
      R += (I ? "," : "") + escapePercent(fixNumbers(E));
    }
    return R;
  }

  void line(const std::string& Raw) {
    if (trim(Raw).empty())
      return;
    std::string L = Raw;
    if (L[0] == ';')
      return;
    // split label
    std::string Label;
    std::string Rest;
    if (!std::isspace(static_cast<unsigned char>(L[0]))) {
      size_t E = 0;
      while (E < L.size() && !std::isspace(static_cast<unsigned char>(L[E])))
        ++E;
      Label = L.substr(0, E);
      Rest = trim(L.substr(E));
      // "Name::" or "Name:"
      while (!Label.empty() && Label.back() == ':')
        Label.pop_back();
    } else {
      Rest = trim(L);
    }

    if (IdataMode) {
      std::string Body = Rest;
      std::string W = Body.substr(0, Body.find_first_of(" \t"));
      std::string Wu = upper(W);
      bool IsData = Wu == "BYTE" || Wu == "DB" || Wu == "WORD" || Wu == "DW" ||
                    Wu == "DWORD" || Wu == "DD" || Wu == "QWORD" ||
                    Wu == "DQ" || Wu == "ALIGN" || Label == "ALIGN" ||
                    Wu == "ENDS" || Label == "END";
      if (Wu == "SEGMENT" || Wu == "ENDS" || Label == "END" ||
          Label == "ALIGN" || Wu == "ALIGN")
        ; // fall through to the regular handling below
      else if (IsData) {
        IdataLabels.clear();
        return;
      } else if (Body.empty()) {
        IdataLabels.push_back(Label);
        return;
      } else if (Wu == "PROC") {
        IdataLabels.push_back(Label);
        return;
      } else if (Wu == "ENDP") {
        return;
      } else {
        // an instruction: keep it, together with the pending labels
        flushBytes();
        Out << "[.text]\n";
        if (!Label.empty())
          IdataLabels.push_back(Label);
        for (const auto& L2 : IdataLabels)
          Out << L2 << ":\n";
        IdataLabels.clear();
        Out << "          " << instruction(Body) << "\n";
        return;
      }
      if (Label == "ALIGN" || Wu == "ALIGN")
        return;
    }
    // directives that never produce output
    std::string Head = Label.empty() ? "" : Label;
    if (Label == "INCLUDELIB" || Label == "EXTERN" || Label == "PUBLIC")
      return;
    if (Label == "ALIGN") {
      emit("", "ALIGN " + fixNumbers(Rest));
      return;
    }
    if (Label == "END" && Rest.empty()) {
      return; // ENDPROGRAM emitted at the very end
    }
    if (!Rest.empty()) {
      size_t Sp = Rest.find_first_of(" \t");
      std::string W = Sp == std::string::npos ? Rest : Rest.substr(0, Sp);
      std::string Tail = Sp == std::string::npos ? "" : trim(Rest.substr(Sp));
      std::string Wu = upper(W);
      if (Wu == "SEGMENT") {
        section(Label, Tail);
        return;
      }
      if (Wu == "ENDS" || Wu == "ENDP")
        return;
      if (Wu == "PROC") {
        emit(Label, "");
        return;
      }
      if (Wu == "BYTE" || Wu == "DB") {
        // DUP forms
        size_t D = upper(Tail).find(" DUP(");
        if (D != std::string::npos && Tail.back() == ')') {
          std::string Cnt = trim(Tail.substr(0, D));
          std::string Val = Tail.substr(D + 5, Tail.size() - D - 6);
          emit(Label, "D " + fixNumbers(Cnt) + " * BYTE " + fixNumbers(trim(Val)));
          return;
        }
        std::vector<std::string> V = splitOperands(Tail);
        bool Simple = V.size() == 1 && Tail.find('\'') == std::string::npos &&
                      Tail.find('"') == std::string::npos;
        if (Simple && Wu == "BYTE") {
          if (!Label.empty() || PendBytes.size() >= 16) {
            flushBytes();
            PendLabel = Label;
          }
          PendBytes.push_back(fixNumbers(Tail));
          return;
        }
        emit(Label, "DB " + dataValues(Tail));
        return;
      }
      if (Wu == "WORD" || Wu == "DW") {
        emit(Label, "DW " + dataValues(Tail));
        return;
      }
      if (Wu == "DWORD" || Wu == "DD") {
        emit(Label, "DD " + dataValues(Tail));
        return;
      }
      if (Wu == "QWORD" || Wu == "DQ") {
        emit(Label, "DQ " + dataValues(Tail));
        return;
      }
      if (Wu == "ALIGN") {
        emit(Label, "ALIGN " + fixNumbers(Tail));
        return;
      }
      if (Wu == "=" || Wu == "EQU") {
        emit("", Label + " EQU " + fixNumbers(Tail));
        return;
      }
      emit(Label, instruction(Rest));
      return;
    }
    // label only, or a bare directive without label (e.g. "ALIGN 16" has
    // Label=="ALIGN" because it starts in column 0)
    if (Label == "ALIGN") {
      emit("", "ALIGN " + fixNumbers(Rest));
      return;
    }
    if (!Label.empty())
      emit(Label, "");
  }
};

} // namespace

std::string translateMasmToEuroAsm(const std::string& Masm,
                                   const EuroAsmOptions& Options) {
  Translator T(Options);
  return T.run(Masm);
}

} // namespace gtirb_pprint
