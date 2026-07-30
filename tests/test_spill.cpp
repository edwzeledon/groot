#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>
#include <vector>

#include "IrHelper.h"
#include "regalloc/RegAlloc.h"
#include "vm/Machine.h"

using namespace groot;

namespace {

// Wrap a hand-built IRFunc as a one-function program so it can be lowered and
// actually executed. Hand-built IR is the only way to pin down operand-level
// spill shapes (all-three-spilled ADD, in-place ADD with both sources spilled)
// that the front end never happens to emit.
Module lowerOne(IRFunc f, int maxRegs) {
  IRProgram p;
  p.entry = 0;
  p.funcs.push_back(std::move(f));
  return lower(p, maxRegs);
}

std::string runOut(const Module& m) {
  std::ostringstream out;
  Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  return out.str();
}

}  // namespace

// --- The four behavioural tests from the task brief (verbatim) --------------

TEST_CASE("maxRegs=2 forces spills and still computes correctly") {
  // sum of 8 simultaneously-live values — needs 8 regs without spilling
  std::string src =
    "fn main() {\n"
    "  int a = 1; int b = 2; int c = 3; int d = 4;\n"
    "  int e = 5; int f = 6; int g = 7; int h = 8;\n"
    "  print(a + b + c + d + e + f + g + h);\n"      // 36
    "}\n";
  auto ir = irOf(src);
  auto r = allocate(ir.funcs[0], /*maxRegs=*/2);
  REQUIRE(r.frameSize > ir.funcs[0].numSlots);        // spill slots appended
  REQUIRE(r.dump.find("spill") != std::string::npos);
  Module m = lower(ir, 2);
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "36\n");
}

TEST_CASE("spilled program produces identical output at every register count") {
  std::string src =
    "fn main() { int s = 0; for (int i = 1; i <= 10; i = i + 1) {"
    " int q = i * i; s = s + q; } print(s); }";        // 385
  auto ir = irOf(src);
  for (int regs = 1; regs <= 6; regs++) {
    Module m = lower(ir, regs);
    std::ostringstream out; Machine vm(m, out);
    INFO("maxRegs=" << regs);
    REQUIRE(vm.run().fault == Fault::None);
    REQUIRE(out.str() == "385\n");
  }
}

TEST_CASE("jumps are remapped after spill-code insertion") {
  // loop under maxRegs=1 — back edge must still land on the loop head
  std::string src = "fn main() { int i = 0; while (i < 5) { i = i + 1; } print(i); }";
  Module m = lower(irOf(src), 1);
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "5\n");
}

TEST_CASE("spilling at full 8-register pressure (real, no maxRegs override)") {
  // 9 values all live across a use point — exceeds 6 allocatable even at default
  std::string src =
    "fn main() {\n"
    "  int a=1; int b=2; int c=3; int d=4; int e=5; int f=6; int g=7; int h=8; int i=9;\n"
    "  print(a+b+c+d+e+f+g+h+i);\n"                    // 45
    "}\n";
  Module m = lower(irOf(src));
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "45\n");
}

// --- Operand-level shapes the source-level tests above cannot force ---------

// ADD %x, %x, %y with BOTH sources and the destination spilled, where the
// destination *is* one of the sources. The def substitution (r6) must not
// disturb the loads that already happened: r6 holds %x, r7 holds %y, the ADD
// reads both before writing r6, and only then is r6 stored back to %x's slot.
TEST_CASE("in-place ADD with destination aliasing a spilled source") {
  IRFunc f; f.name = "main"; f.numVRegs = 3; f.numSlots = 0;
  f.code = {
    {Op::LOADI,  0, 0, 0, 3},   // 0: %0 = 3        (x)
    {Op::LOADI,  1, 0, 0, 4},   // 1: %1 = 4        (y)
    {Op::LOADI,  2, 0, 0, 7},   // 2: %2 = 7        (short-lived, keeps a reg)
    {Op::PRINTI, 2, 0, 0, 0},   // 3
    {Op::ADD,    0, 0, 1, 0},   // 4: %0 = %0 + %1  <- all three operands spilled
    {Op::PRINTI, 1, 0, 0, 0},   // 5
    {Op::PRINTI, 0, 0, 0, 0},   // 6
    {Op::RETV},                 // 7
  };
  auto r = allocate(f, 1);
  REQUIRE(r.dump.find("%0: [0,6] -> spill") != std::string::npos);
  REQUIRE(r.dump.find("%1: [1,5] -> spill") != std::string::npos);
  Module m = lowerOne(f, 1);
  REQUIRE(runOut(m) == "7\n4\n7\n");
}

// ADD %z, %x, %y with all three distinct AND all three spilled: two scratch
// loads plus a scratch def, so r6 is written by the ADD while it still holds
// the first loaded source.
TEST_CASE("ADD with three distinct spilled operands") {
  IRFunc f; f.name = "main"; f.numVRegs = 4; f.numSlots = 0;
  f.code = {
    {Op::LOADI,  0, 0, 0, 3},   // 0: %0 = 3        (x)
    {Op::LOADI,  1, 0, 0, 4},   // 1: %1 = 4        (y)
    {Op::LOADI,  2, 0, 0, 7},   // 2: %2 = 7        (short-lived, keeps a reg)
    {Op::ADD,    3, 0, 1, 0},   // 3: %3 = %0 + %1  <- all three operands spilled
    {Op::PRINTI, 2, 0, 0, 0},   // 4
    {Op::PRINTI, 0, 0, 0, 0},   // 5
    {Op::PRINTI, 1, 0, 0, 0},   // 6
    {Op::PRINTI, 3, 0, 0, 0},   // 7
    {Op::RETV},                 // 8
  };
  auto r = allocate(f, 1);
  REQUIRE(r.dump.find("%0: [0,5] -> spill") != std::string::npos);
  REQUIRE(r.dump.find("%1: [1,6] -> spill") != std::string::npos);
  REQUIRE(r.dump.find("%3: [3,7] -> spill") != std::string::npos);
  Module m = lowerOne(f, 1);
  REQUIRE(runOut(m) == "7\n3\n4\n7\n");
}

// The same spilled vreg read twice by one instruction must be loaded once, into
// one scratch register — not once per operand slot.
TEST_CASE("a spilled vreg used twice in one instruction loads once") {
  IRFunc f; f.name = "main"; f.numVRegs = 3; f.numSlots = 0;
  f.code = {
    {Op::LOADI,  0, 0, 0, 5},   // 0: %0 = 5
    {Op::LOADI,  1, 0, 0, 9},   // 1: %1 = 9  (short-lived, keeps the reg)
    {Op::ADD,    2, 0, 0, 0},   // 2: %2 = %0 + %0
    {Op::PRINTI, 1, 0, 0, 0},   // 3
    {Op::PRINTI, 0, 0, 0, 0},   // 4
    {Op::PRINTI, 2, 0, 0, 0},   // 5
    {Op::RETV},                 // 6
  };
  auto r = allocate(f, 1);
  REQUIRE(r.dump.find("%0: [0,4] -> spill") != std::string::npos);
  Module m = lowerOne(f, 1);
  int loads = 0;
  for (const Instr& in : m.code) if (in.op == Op::LOADSLOT) ++loads;
  // 4 loads total: one per spilled *use site*, and the ADD's doubled use is one
  // site. %0 is read at 2 (once), 4; %2 is read at 5. %1 keeps a register.
  REQUIRE(loads == 3);
  REQUIRE(runOut(m) == "9\n5\n10\n");
}

// Structural invariants that hold for every spilled program: emitted registers
// stay inside the VM's 8, r6/r7 are never *allocated* to a vreg, and every
// slot index the spill code touches is inside the frame.
TEST_CASE("spill code stays inside the register file and the frame") {
  std::string src =
    "fn main() { int s = 0; for (int i = 1; i <= 10; i = i + 1) {"
    " int q = i * i; s = s + q; } print(s); }";
  auto ir = irOf(src);
  for (int regs = 1; regs <= 6; regs++) {
    INFO("maxRegs=" << regs);
    auto r = allocate(ir.funcs[0], regs);
    REQUIRE(r.dump.find("-> r6") == std::string::npos);
    REQUIRE(r.dump.find("-> r7") == std::string::npos);
    for (const Instr& in : r.code) {
      const OpInfo& info = opInfo(in.op);
      if (info.a != Role::N) REQUIRE(in.a < 8);
      if (info.b != Role::N) REQUIRE(in.b < 8);
      if (info.c != Role::N) REQUIRE(in.c < 8);
      if (in.op == Op::LOADSLOT || in.op == Op::STORESLOT) {
        REQUIRE(in.imm >= 0);
        REQUIRE(in.imm < (int32_t)r.frameSize);
      }
    }
    // Every jump target lands inside the rewritten body.
    for (const Instr& in : r.code) {
      if (in.op == Op::JMP || in.op == Op::JT || in.op == Op::JF) {
        REQUIRE(in.imm >= 0);
        REQUIRE(in.imm <= (int32_t)r.code.size());
      }
    }
  }
}

// Squeezing the register budget must never change what a program computes.
// These cover the shapes the four brief programs miss: nested loops, arrays
// (spill slots appended after array storage), short-circuit branches, calls
// nested inside argument lists, early returns and recursion.
TEST_CASE("spilling is output-preserving across program shapes") {
  struct Case { const char* name; const char* src; const char* want; };
  const Case cases[] = {
    {"recursion",
     "fn fib(int n) -> int { if (n < 2) { return n; } return fib(n-1) + fib(n-2); }\n"
     "fn main() { print(fib(12)); }", "144\n"},
    {"nested loops",
     "fn main() { int s = 0; for (int i = 0; i < 6; i = i + 1) {"
     " for (int j = 0; j < 6; j = j + 1) { s = s + i * j; } } print(s); }", "225\n"},
    {"arrays",
     "fn main() { int a[6]; int i = 0; while (i < 6) { a[i] = i * i; i = i + 1; }"
     " int s = 0; int k = 0; while (k < 6) { s = s + a[k]; k = k + 1; } print(s); }", "55\n"},
    {"short circuit",
     "fn main() { int a = 3; int b = 0; int c = 7;"
     " if (a > 1 && (b == 0 || c > 100)) { print(1); } else { print(0); }"
     " if (a > 100 || c > 1) { print(2); } print(a + b + c); }", "1\n2\n10\n"},
    {"calls in argument lists",
     "fn add3(int a, int b, int c) -> int { return a + b + c; }\n"
     "fn sq(int x) -> int { return x * x; }\n"
     "fn main() { print(add3(sq(2), sq(3), sq(4)));"
     " print(add3(add3(1,2,3), add3(4,5,6), add3(7,8,9))); }", "29\n45\n"},
    {"deep expressions",
     "fn main() { int a=1; int b=2; int c=3; int d=4; int e=5; int f=6; int g=7;"
     " int h=8; int i=9; int j=10;"
     " print(((a+b)*(c+d)) - ((e+f)*(g+h)) + (i*j) + a*b*c*d);"
     " print(a+b+c+d+e+f+g+h+i+j); }", "-30\n55\n"},
    {"early returns",
     "fn cls(int n) -> int { if (n < 0) { return -1; } if (n == 0) { return 0; }"
     " int s = 0; int i = 0; while (i < n) { s = s + i; i = i + 1; } return s; }\n"
     "fn main() { print(cls(-5)); print(cls(0)); print(cls(10)); }", "-1\n0\n45\n"},
  };
  for (const Case& c : cases) {
    auto ir = irOf(c.src);
    for (int regs = 1; regs <= 6; regs++) {
      INFO(c.name << " @ maxRegs=" << regs);
      REQUIRE(runOut(lower(ir, regs)) == c.want);
    }
  }
}

// Spill slots are strictly appended: the VM copies call arguments into slots
// 0..arity-1, so renumbering existing slots would silently corrupt parameters.
TEST_CASE("spill slots are appended after params and arrays") {
  auto ir = irOf(
    "fn addup(int a, int b, int c) -> int {\n"
    "  int p = a + b; int q = b + c; int r = a + c;\n"
    "  int s = p + q; int t = q + r; int u = p + r;\n"
    "  return p + q + r + s + t + u;\n"
    "}\n"
    "fn main() { print(addup(1, 2, 3)); }\n");
  const IRFunc& f = ir.funcs[0];
  auto r = allocate(f, 2);
  REQUIRE(r.frameSize > f.numSlots);
  // Codegen emits LOADSLOT only for the parameter prologue; STORESLOT is
  // exclusively spill code. So every store must land in the appended region,
  // and the loads below numSlots must still be exactly the param prologue.
  std::vector<int32_t> paramLoads;
  for (const Instr& in : r.code) {
    if (in.op == Op::STORESLOT) REQUIRE(in.imm >= f.numSlots);
    if (in.op == Op::LOADSLOT && in.imm < f.numSlots) paramLoads.push_back(in.imm);
  }
  REQUIRE(paramLoads.size() == f.arity);
  for (size_t i = 0; i < paramLoads.size(); ++i) REQUIRE(paramLoads[i] == (int32_t)i);
  Module m = lower(ir, 2);
  REQUIRE(runOut(m) == "36\n");   // 3+5+4 + 8+9+7 = 36
}
