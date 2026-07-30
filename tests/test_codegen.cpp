#include "GoldenHelper.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "sema/Sema.h"
#include "codegen/CodeGen.h"
#include "common/CompileError.h"
#include <stdexcept>
#include <vector>
using namespace groot;

static IRProgram irOf(const std::string& src) {
  auto p = parseProgram(Lexer(src).tokenize()); analyze(p); return genIR(p);
}

TEST_CASE("straight-line arithmetic IR") {
  auto ir = irOf("fn main() { int x = 2 + 3 * 4; print(x); }");
  checkGolden(printIR(ir), "ir/arith.txt");
  // Pinned for regalloc, which sizes its per-vreg arrays from numVRegs:
  // highest vreg is %5 (x's dedicated vreg), so the count is 6.
  REQUIRE(ir.funcs[0].numVRegs == 6);
}

TEST_CASE("params load from slots; return works") {
  checkGolden(printIR(irOf(
    "fn add(int a, int b) -> int { return a + b; }\n"
    "fn main() { print(add(2, 3)); }")), "ir/add_call.txt");
}

TEST_CASE("big literal goes through const pool") {
  auto ir = irOf("fn main() { int x = 4000000000; print(x); }");
  REQUIRE(ir.consts.size() == 1);
  REQUIRE(ir.consts[0] == 4000000000LL);
  REQUIRE(ir.funcs[0].code[0].op == Op::LOADK);
}

TEST_CASE("bool print uses PRINTB") {
  auto ir = irOf("fn main() { bool b = true; print(b); }");
  bool found = false;
  for (auto& i : ir.funcs[0].code) if (i.op == Op::PRINTB) found = true;
  REQUIRE(found);
}

TEST_CASE("void function ends with RETV even without return") {
  auto ir = irOf("fn main() { print(1); }");
  REQUIRE(ir.funcs[0].code.back().op == Op::RETV);
}

// --- conventions the register allocator and Task 8's CALL depend on ---

TEST_CASE("function indices are positions in Program::funcs; entry is main") {
  auto ir = irOf(
    "fn add(int a, int b) -> int { return a + b; }\n"
    "fn main() { print(add(2, 3)); }");
  REQUIRE(ir.funcs.size() == 2);
  REQUIRE(ir.funcs[0].name == "add");
  REQUIRE(ir.funcs[1].name == "main");
  REQUIRE(ir.entry == 1);
  int calls = 0;
  for (auto& i : ir.funcs[1].code) if (i.op == Op::CALL) { calls++; REQUIRE(i.imm == 0); }
  REQUIRE(calls == 1);
}

// The MOV-at-declaration convention exists so that `int y = x;` copies rather
// than aliases: without it y would share x's vreg and a later `x = ...` would
// silently clobber y.
TEST_CASE("a declaration initialized from a variable does not alias it") {
  auto ir = irOf("fn main() { int x = 1; int y = x; x = 5; print(x); print(y); }");
  checkGolden(printIR(ir), "ir/no_alias.txt");
  std::vector<int> printed;
  for (auto& i : ir.funcs[0].code) if (i.op == Op::PRINTI) printed.push_back(i.a);
  REQUIRE(printed.size() == 2);
  REQUIRE(printed[0] != printed[1]);   // x and y live in distinct vregs
}

TEST_CASE("literal boundary: INT32_MAX uses LOADI, INT32_MAX+1 uses LOADK") {
  auto fits = irOf("fn main() { int x = 2147483647; print(x); }");
  REQUIRE(fits.funcs[0].code[0].op == Op::LOADI);
  REQUIRE(fits.funcs[0].code[0].imm == 2147483647);
  REQUIRE(fits.consts.empty());
  auto spills = irOf("fn main() { int x = 2147483648; print(x); }");
  REQUIRE(spills.funcs[0].code[0].op == Op::LOADK);
  REQUIRE(spills.funcs[0].code[0].imm == 0);   // pool index
  REQUIRE(spills.consts.size() == 1);
  REQUIRE(spills.consts[0] == 2147483648LL);
}

TEST_CASE("const pool deduplicates identical big literals") {
  auto ir = irOf("fn main() { int x = 5000000000; int y = 5000000000; print(x + y); }");
  REQUIRE(ir.consts.size() == 1);
  REQUIRE(ir.consts[0] == 5000000000LL);
}

TEST_CASE("arrays occupy contiguous slots after the params") {
  auto ir = irOf(
    "fn f(int n) -> int { int a[3]; int b[2]; a[0] = n; b[1] = 4; return a[0] + b[1]; }\n"
    "fn main() { print(f(7)); }");
  REQUIRE(ir.funcs[0].numSlots == 6);   // 1 param + 3 + 2
  REQUIRE(ir.funcs[1].numSlots == 0);
  checkGolden(printIR(ir), "ir/arrays.txt");
}

// The VM stages args on one shared stack, so the pushes belonging to a CALL must
// be contiguous and immediately precede it: an inner call has to fully resolve
// (push + consume its own args) before the outer call stages anything.
TEST_CASE("nested calls: inner call resolves before the outer stages its args") {
  auto ir = irOf(
    "fn inc(int n) -> int { return n + 1; }\n"
    "fn add(int a, int b) -> int { return a + b; }\n"
    "fn main() { print(add(inc(1), 2)); }");
  checkGolden(printIR(ir), "ir/nested_call.txt");
}

TEST_CASE("void call as a statement gets a dead destination vreg") {
  auto ir = irOf("fn greet() { print(1); }\nfn main() { greet(); }");
  checkGolden(printIR(ir), "ir/void_call.txt");
}

TEST_CASE("comparisons and array reads") {
  checkGolden(printIR(irOf(
    "fn main() { int a[2]; a[0] = 3; bool b = a[0] < 5; print(b); print(a[0] == 3); }")),
    "ir/cmp_index.txt");
}

TEST_CASE("a frame too large for the LOADIDX/STOREIDX imm packing is rejected") {
  REQUIRE_THROWS_AS(irOf("fn main() { int a[70000]; a[0] = 1; }"), CompileError);
  // Guard must trigger before the running slot total overflows: 1 param plus a
  // near-INT32_MAX array is a clean CompileError, not UB or a logic_error.
  REQUIRE_THROWS_AS(irOf("fn f(int n) -> int { int a[2147483647]; a[0] = n; return a[0]; }\n"
                         "fn main() { print(f(1)); }"), CompileError);
  REQUIRE_THROWS_AS(irOf("fn f(int n) -> int { int a[2147483646]; int b[2147483646];"
                         " a[0] = n; return a[0]; }\n"
                         "fn main() { print(f(1)); }"), CompileError);
}

TEST_CASE("task-10 constructs report an internal error for now") {
  REQUIRE_THROWS_AS(irOf("fn main() { if (true) { print(1); } }"), std::logic_error);
  REQUIRE_THROWS_AS(irOf("fn main() { while (false) { print(1); } }"), std::logic_error);
  REQUIRE_THROWS_AS(irOf("fn main() { for (int i = 0; i < 2; i = i + 1) { print(i); } }"),
                    std::logic_error);
  REQUIRE_THROWS_AS(irOf("fn main() { print(-1); }"), std::logic_error);
  REQUIRE_THROWS_AS(irOf("fn main() { print(!true); }"), std::logic_error);
  REQUIRE_THROWS_AS(irOf("fn main() { print(true && false); }"), std::logic_error);
}
