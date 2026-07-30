#include "codegen/Ir.h"
#include <string>

namespace groot {

namespace {

// Opcodes whose imm field carries meaning; everything else prints registers only.
bool usesImm(Op op) {
  switch (op) {
    case Op::LOADI:
    case Op::LOADK:
    case Op::JMP:
    case Op::JT:
    case Op::JF:
    case Op::LOADSLOT:
    case Op::STORESLOT:
    case Op::LOADIDX:
    case Op::STOREIDX:
    case Op::CALL:
      return true;
    default:
      return false;
  }
}

}  // namespace

std::string printIR(const IRProgram& p) {
  std::string out;
  for (const IRFunc& f : p.funcs) {
    out += "fn " + f.name + "(arity=" + std::to_string(static_cast<int>(f.arity)) +
           ", slots=" + std::to_string(f.numSlots) + ")";
    if (f.retType != Type::Void) out += " -> " + std::string(typeName(f.retType));
    out += "\n";
    for (size_t i = 0; i < f.code.size(); i++) {
      const VInstr& in = f.code[i];
      const OpInfo& info = opInfo(in.op);
      out += "  " + std::to_string(i) + ": " + info.name;
      const int regs[3] = {in.a, in.b, in.c};
      const Role roles[3] = {info.a, info.b, info.c};
      bool first = true;
      for (int k = 0; k < 3; k++) {
        if (roles[k] == Role::N) continue;   // unused operand slot
        out += (first ? " " : ", ") + ("%" + std::to_string(regs[k]));
        first = false;
      }
      if (usesImm(in.op)) {
        out += (first ? " " : ", ") + std::to_string(in.imm);
      }
      out += "\n";
    }
  }
  return out;
}

}  // namespace groot
