#pragma once
#include <string>
#include <vector>
#include "bytecode/Bytecode.h"
#include "ast/Ast.h"
namespace groot {
struct VInstr { Op op; int a = 0, b = 0, c = 0; int32_t imm = 0; };  // a/b/c are vreg numbers
struct IRFunc {
  std::string name; uint8_t arity = 0; Type retType = Type::Void;
  int numSlots = 0;       // params + array storage (spill slots appended later by regalloc)
  int numVRegs = 0;
  std::vector<VInstr> code;
};
struct IRProgram { std::vector<IRFunc> funcs; std::vector<int64_t> consts; uint16_t entry = 0; };
std::string printIR(const IRProgram& p);
}
