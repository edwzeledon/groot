#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <stdexcept>
namespace groot {
enum class Op : uint8_t {
#define OPCODE(name, a, b, c) name,
#include "bytecode/Opcodes.def"
#undef OPCODE
  COUNT
};
enum class Role : uint8_t { N, D, U };
struct OpInfo { const char* name; Role a, b, c; };
const OpInfo& opInfo(Op op);

struct Instr { Op op; uint8_t a = 0, b = 0, c = 0; int32_t imm = 0; };
struct FuncInfo {
  std::string name; uint8_t arity = 0; uint16_t frameSize = 0;
  uint32_t codeOffset = 0, codeLen = 0;
};
struct Module {
  uint16_t entry = 0;
  std::vector<int64_t> consts;
  std::vector<FuncInfo> funcs;
  std::vector<Instr> code;
};
struct LoadError : std::runtime_error { using std::runtime_error::runtime_error; };
std::vector<uint8_t> serialize(const Module& m);
Module loadModule(const std::vector<uint8_t>& bytes);  // throws LoadError
constexpr uint16_t kBytecodeVersion = 1;
}
