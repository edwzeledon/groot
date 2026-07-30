#include "GoldenHelper.h"
#include "IrHelper.h"
#include "regalloc/RegAlloc.h"
#include "vm/Machine.h"
#include <sstream>
#include <stdexcept>
using namespace groot;

// A function with exactly `n` SIMULTANEOUSLY live vregs: define all n up front,
// then read them all back, so every interval is [i, n+i] and all n overlap.
//
// Note the brief's "10 sequential independent values" function is NOT this: its
// %2i+1 is defined and never read, so its peak pressure is 2, not 10, and it
// cannot exercise the over-pressure or cap paths.
static IRFunc pressureFunc(int n) {
  IRFunc f; f.name = "pressure"; f.numVRegs = n;
  for (int i = 0; i < n; i++) f.code.push_back({Op::LOADI, i, 0, 0, i});
  for (int i = 0; i < n; i++) f.code.push_back({Op::PRINTI, i, 0, 0, 0});
  f.code.push_back({Op::RETV});
  return f;
}

TEST_CASE("liveness: simple def-use ranges") {
  IRFunc f; f.numVRegs = 3;
  f.code = {{Op::LOADI,0,0,0,1},{Op::LOADI,1,0,0,2},
            {Op::ADD,2,0,1,0},{Op::PRINTI,2,0,0,0},{Op::RETV}};
  auto iv = computeLiveness(f);
  REQUIRE(iv[0].start == 0); REQUIRE(iv[0].end == 2);
  REQUIRE(iv[2].start == 2); REQUIRE(iv[2].end == 3);
}

TEST_CASE("back-edge extends loop-carried interval") {
  // %0 defined before loop, used at 2, redefined at 3, back-jump 4 -> 1
  IRFunc f; f.numVRegs = 2;
  f.code = {{Op::LOADI,0,0,0,0},          // 0: def %0
            {Op::LOADI,1,0,0,1},          // 1: def %1   <- loop head
            {Op::ADD,0,0,1,0},            // 2: %0 = %0 + %1
            {Op::JMP,0,0,0,1},            // 3: back edge to 1
            {Op::RETV}};                  // 4
  auto iv = computeLiveness(f);
  REQUIRE(iv[0].end >= 3);                // must survive the whole loop
}

TEST_CASE("linear scan reuses registers after expiry") {
  // 10 sequential independent values -> few registers
  IRFunc f; f.name = "main"; f.numVRegs = 20;
  for (int i = 0; i < 10; i++) {
    f.code.push_back({Op::LOADI, 2*i, 0, 0, i});
    f.code.push_back({Op::MOV, 2*i+1, 2*i, 0, 0});     // use then both die
  }
  f.code.push_back({Op::RETV});
  auto r = allocate(f);
  for (auto& ins : r.code) { REQUIRE(ins.a < 6); REQUIRE(ins.b < 6); }
  REQUIRE(r.frameSize == 0);                            // no spills
}

// Task 11 made these two REQUIRE_THROWS on over-pressure. Task 12 turns the
// throw into real spilling, so they now assert the *replacement* behaviour:
// allocation succeeds, the excess is spilled, and nothing leaks past r7.

TEST_CASE("exceeding maxRegs spills instead of failing") {
  // 3 values live at once cannot fit in 2 registers — one of them must spill.
  auto tight = allocate(pressureFunc(3), 2);
  REQUIRE(tight.dump.find("spill") != std::string::npos);
  REQUIRE(tight.frameSize > 0);                         // spill slots appended
  for (auto& ins : tight.code) { REQUIRE(ins.a < 8); REQUIRE(ins.b < 8); REQUIRE(ins.c < 8); }

  // ...but the budget is not over-tight: exactly 2 in 2 registers still fits
  // with no spill code and no frame growth at all.
  auto exact = allocate(pressureFunc(2), 2);
  REQUIRE(exact.dump.find("spill") == std::string::npos);
  REQUIRE(exact.frameSize == 0);
  REQUIRE(exact.code.size() == pressureFunc(2).code.size());

  auto wide = allocate(pressureFunc(10), 6);
  REQUIRE(wide.dump.find("spill") != std::string::npos);
  REQUIRE(wide.frameSize == 4);                         // 10 live, 6 allocatable
  for (auto& ins : wide.code) { REQUIRE(ins.a < 8); REQUIRE(ins.b < 8); REQUIRE(ins.c < 8); }
}

TEST_CASE("r6/r7 stay reserved for spill scratch whatever maxRegs says") {
  // High pressure (6 simultaneously live) so the cap actually binds, and an
  // absurd maxRegs so only the cap can keep the result inside r0..r5.
  auto r = allocate(pressureFunc(6), 99);
  bool sawR5 = false;
  for (auto& ins : r.code) {
    REQUIRE(ins.a < 6); REQUIRE(ins.b < 6); REQUIRE(ins.c < 6);
    if (ins.a == 5) sawR5 = true;
  }
  REQUIRE(sawR5);   // pressure really did reach the top of the allocatable range
  REQUIRE(r.dump.find("spill") == std::string::npos);   // 6 fits exactly

  // The load-bearing assertion: with 7 live values and maxRegs=99, a broken cap
  // would happily hand out r6 as a normal allocatable register. A correct cap
  // has nothing left to give, so the seventh value spills and r6/r7 show up
  // only as scratch inside the spill code — never bound to a vreg in the dump.
  auto over = allocate(pressureFunc(7), 99);
  REQUIRE(over.dump.find("spill") != std::string::npos);
  REQUIRE(over.dump.find("-> r6") == std::string::npos);
  REQUIRE(over.dump.find("-> r7") == std::string::npos);
  REQUIRE(over.frameSize == 1);
  bool sawScratch = false;
  for (auto& ins : over.code) {
    REQUIRE(ins.a < 8); REQUIRE(ins.b < 8); REQUIRE(ins.c < 8);
    if (ins.op == Op::LOADSLOT || ins.op == Op::STORESLOT) {
      REQUIRE(ins.a >= 6);                              // scratch only
      sawScratch = true;
    }
  }
  REQUIRE(sawScratch);
}

TEST_CASE("fib IR allocates within 6 registers, dump matches golden") {
  auto ir = irOf(
    "fn fib(int n) -> int { if (n < 2) { return n; } return fib(n-1) + fib(n-2); }\n"
    "fn main() { print(fib(10)); }");
  auto r = allocate(ir.funcs[0]);
  checkGolden(r.dump, "regs/fib_alloc.txt");
}

// Regression guard for the flattening contract: jump immediates are
// function-local absolute indices. The VM fetches mod.code[codeOffset + pc] and
// JMP/JT/JF assign pc = imm, so codeOffset is applied exactly once by the fetch.
// Rebasing imm by codeOffset in lower() would double-offset every branch in
// every function past the first. The loop lives in funcs[1] on purpose.
TEST_CASE("lower keeps jump immediates function-local across concatenation") {
  auto ir = irOf(
    "fn noop() -> int { return 0; }\n"
    "fn main() { int i = 0; int s = 0; while (i < 5) { s = s + i; i = i + 1; } print(s); }");
  Module m = lower(ir);
  REQUIRE(m.funcs.size() == 2);
  REQUIRE(m.funcs[1].codeOffset > 0);         // main really is concatenated after noop
  REQUIRE(m.funcs[1].codeLen == ir.funcs[1].code.size());
  bool sawBackEdge = false;
  for (uint32_t k = 0; k < m.funcs[1].codeLen; ++k) {
    const Instr& in = m.code[m.funcs[1].codeOffset + k];
    REQUIRE(in.op == ir.funcs[1].code[k].op);
    // The exact contract: lower() must not touch imm at all.
    REQUIRE(in.imm == ir.funcs[1].code[k].imm);
    if (in.op == Op::JMP || in.op == Op::JT || in.op == Op::JF) {
      REQUIRE(in.imm <= (int32_t)m.funcs[1].codeLen);  // local, not rebased
      if (in.imm <= (int32_t)k) sawBackEdge = true;
    }
  }
  REQUIRE(sawBackEdge);
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "10\n");               // 0+1+2+3+4
}

TEST_CASE("lower produces a runnable module: fib(10) == 55") {
  auto ir = irOf(
    "fn fib(int n) -> int { if (n < 2) { return n; } return fib(n-1) + fib(n-2); }\n"
    "fn main() { print(fib(10)); }");
  Module m = lower(ir);
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "55\n");
}
