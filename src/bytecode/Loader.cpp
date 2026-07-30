#include "bytecode/Bytecode.h"

namespace groot {
namespace {

// Bounds-checking read cursor: every read validates there are enough bytes
// remaining before touching the buffer, throwing LoadError("truncated file")
// otherwise. No raw pointer arithmetic happens outside this class.
class ReadCursor {
 public:
  explicit ReadCursor(const std::vector<uint8_t>& bytes) : bytes_(bytes) {}

  uint8_t u8() {
    require(1);
    return bytes_[pos_++];
  }

  uint16_t u16() {
    require(2);
    uint16_t v = static_cast<uint16_t>(static_cast<uint16_t>(bytes_[pos_]) |
                                        static_cast<uint16_t>(bytes_[pos_ + 1] << 8));
    pos_ += 2;
    return v;
  }

  uint32_t u32() {
    require(4);
    uint32_t v = 0;
    for (size_t i = 0; i < 4; ++i)
      v |= static_cast<uint32_t>(bytes_[pos_ + i]) << (8 * i);
    pos_ += 4;
    return v;
  }

  int32_t i32() { return static_cast<int32_t>(u32()); }

  int64_t i64() {
    require(8);
    uint64_t v = 0;
    for (size_t i = 0; i < 8; ++i)
      v |= static_cast<uint64_t>(bytes_[pos_ + i]) << (8 * i);
    pos_ += 8;
    return static_cast<int64_t>(v);
  }

  std::string str(size_t n) {
    require(n);
    std::string s(bytes_.begin() + static_cast<std::ptrdiff_t>(pos_),
                   bytes_.begin() + static_cast<std::ptrdiff_t>(pos_ + n));
    pos_ += n;
    return s;
  }

  size_t remaining() const { return bytes_.size() - pos_; }

 private:
  void require(size_t n) const {
    if (n > bytes_.size() - pos_) throw LoadError("truncated file");
  }

  const std::vector<uint8_t>& bytes_;
  size_t pos_ = 0;
};

}  // namespace

Module loadModule(const std::vector<uint8_t>& bytes) {
  ReadCursor cur(bytes);

  char magic[4];
  for (char& ch : magic) ch = static_cast<char>(cur.u8());
  if (magic[0] != 'G' || magic[1] != 'R' || magic[2] != 'U' || magic[3] != 'T')
    throw LoadError("bad magic");

  uint16_t version = cur.u16();
  if (version != kBytecodeVersion) throw LoadError("unsupported version");

  Module m;
  m.entry = cur.u16();

  uint32_t constCount = cur.u32();
  for (uint32_t i = 0; i < constCount; ++i) m.consts.push_back(cur.i64());

  uint16_t funcCount = cur.u16();
  for (uint16_t i = 0; i < funcCount; ++i) {
    FuncInfo f;
    uint8_t nameLen = cur.u8();
    f.name = cur.str(nameLen);
    f.arity = cur.u8();
    f.frameSize = cur.u16();
    f.codeOffset = cur.u32();
    f.codeLen = cur.u32();
    m.funcs.push_back(std::move(f));
  }

  uint32_t instrCount = cur.u32();
  for (uint32_t i = 0; i < instrCount; ++i) {
    uint8_t opByte = cur.u8();
    if (opByte >= static_cast<uint8_t>(Op::COUNT)) throw LoadError("invalid opcode");
    Instr instr;
    instr.op = static_cast<Op>(opByte);
    instr.a = cur.u8();
    instr.b = cur.u8();
    instr.c = cur.u8();
    instr.imm = cur.i32();
    m.code.push_back(instr);
  }

  if (cur.remaining() != 0) throw LoadError("trailing bytes after last section");

  for (const auto& f : m.funcs) {
    if (f.codeOffset > m.code.size() || f.codeLen > m.code.size() - f.codeOffset)
      throw LoadError("function code range out of bounds");
  }

  if (m.entry >= m.funcs.size()) throw LoadError("entry index out of range");

  return m;
}

}  // namespace groot
