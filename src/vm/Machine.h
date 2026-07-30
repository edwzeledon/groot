#pragma once
#include <array>
#include <ostream>
#include "bytecode/Bytecode.h"
namespace groot {
enum class Fault { None, DivByZero, ModByZero, OutOfBounds, CallDepth, BadOpcode, MissingReturn };
const char* faultName(Fault f);
struct RunResult {
  Fault fault = Fault::None;
  bool overflow = false;                  // the non-fatal ex flag
  std::string faultFunc; uint32_t faultPc = 0;   // set when fault != None
};
class Machine {
public:
  Machine(const Module& m, std::ostream& out, int maxDepth = 1024);
  RunResult run();                        // starts at m.funcs[m.entry]
private:
  struct Frame {
    std::array<int64_t, 8> regs{};
    std::vector<int64_t> slots;           // frameSize entries
    uint32_t pc = 0;                      // function-local
    uint16_t funcIdx = 0;
    uint8_t dstReg = 0;                   // where RET writes in the CALLER
  };
  const Module& mod_; std::ostream& out_; int maxDepth_;
  std::vector<Frame> stack_; std::vector<int64_t> argStage_;
  bool overflow_ = false;
};
}
