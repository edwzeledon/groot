#include "bytecode/Bytecode.h"

namespace groot {

const OpInfo& opInfo(Op op) {
  static const OpInfo table[] = {
#define OPCODE(name, a, b, c) OpInfo{#name, Role::a, Role::b, Role::c},
#include "bytecode/Opcodes.def"
#undef OPCODE
  };
  return table[static_cast<uint8_t>(op)];
}

}  // namespace groot
