#include "bytecode/Bytecode.h"

namespace groot {
namespace {

void writeU8(std::vector<uint8_t>& out, uint8_t v) { out.push_back(v); }

void writeU16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>(v & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void writeU32(std::vector<uint8_t>& out, uint32_t v) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}

void writeI32(std::vector<uint8_t>& out, int32_t v) { writeU32(out, static_cast<uint32_t>(v)); }

void writeI64(std::vector<uint8_t>& out, int64_t v) {
  uint64_t u = static_cast<uint64_t>(v);
  for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((u >> (8 * i)) & 0xFF));
}

}  // namespace

std::vector<uint8_t> serialize(const Module& m) {
  std::vector<uint8_t> out;

  out.push_back('G');
  out.push_back('R');
  out.push_back('U');
  out.push_back('T');

  writeU16(out, kBytecodeVersion);
  writeU16(out, m.entry);

  writeU32(out, static_cast<uint32_t>(m.consts.size()));
  for (int64_t c : m.consts) writeI64(out, c);

  writeU16(out, static_cast<uint16_t>(m.funcs.size()));
  for (const auto& f : m.funcs) {
    writeU8(out, static_cast<uint8_t>(f.name.size()));
    out.insert(out.end(), f.name.begin(), f.name.end());
    writeU8(out, f.arity);
    writeU16(out, f.frameSize);
    writeU32(out, f.codeOffset);
    writeU32(out, f.codeLen);
  }

  writeU32(out, static_cast<uint32_t>(m.code.size()));
  for (const auto& instr : m.code) {
    writeU8(out, static_cast<uint8_t>(instr.op));
    writeU8(out, instr.a);
    writeU8(out, instr.b);
    writeU8(out, instr.c);
    writeI32(out, instr.imm);
  }

  return out;
}

}  // namespace groot
