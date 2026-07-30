#include "GoldenHelper.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "sema/Sema.h"
#include "codegen/CodeGen.h"
#include <string>
#include <vector>
using namespace groot;

static IRProgram irOf(const std::string& src) {
  auto p = parseProgram(Lexer(src).tokenize()); analyze(p); return genIR(p);
}

TEST_CASE("while loop IR: condition at top, back-jump at bottom") {
  auto ir = irOf("fn main() { int i = 0; while (i < 3) { i = i + 1; } print(i); }");
  checkGolden(printIR(ir), "ir/while.txt");
  auto& code = ir.funcs[0].code;
  REQUIRE(code.back().op != Op::JMP);            // RETV last
  bool hasBackJump = false;
  for (size_t i = 0; i < code.size(); i++)
    if (code[i].op == Op::JMP && code[i].imm <= (int32_t)i) hasBackJump = true;
  REQUIRE(hasBackJump);
}

TEST_CASE("if/else, for, and short-circuit IR goldens") {
  checkGolden(printIR(irOf(
    "fn main() { int x = 1; if (x < 2) { print(1); } else { print(2); } }")), "ir/if.txt");
  checkGolden(printIR(irOf(
    "fn main() { for (int i = 0; i < 3; i = i + 1) { print(i); } }")), "ir/for.txt");
  checkGolden(printIR(irOf(
    "fn main() { int x = 0; bool b = x != 0 && 10 / x > 1; print(b); }")),
    "ir/shortcircuit.txt");
}

TEST_CASE("no AND/OR opcodes exist in short-circuit output") {
  auto ir = irOf("fn main() { bool b = true && false || true; print(b); }");
  for (auto& i : ir.funcs[0].code) {
    REQUIRE(i.op != Op::MUL);  // sanity
    // JT/JF/JMP/LOADI/MOV/PRINTB/RETV only:
    bool ok = i.op==Op::JT||i.op==Op::JF||i.op==Op::JMP||i.op==Op::LOADI
            ||i.op==Op::MOV||i.op==Op::PRINTB||i.op==Op::RETV;
    REQUIRE(ok);
  }
}

// --- jump-target invariants: every backpatched imm must land inside the function ---

TEST_CASE("every jump target is a valid function-local instruction index") {
  auto ir = irOf(
    "fn main() {\n"
    "  int i = 0;\n"
    "  while (i < 10) {\n"
    "    if (i % 2 == 0 && i > 2) { print(i); } else { print(-i); }\n"
    "    for (int j = 0; j < i; j = j + 1) { if (!(j < 1)) { print(j); } }\n"
    "    i = i + 1;\n"
    "  }\n"
    "}");
  auto& code = ir.funcs[0].code;
  for (auto& in : code) {
    if (in.op != Op::JMP && in.op != Op::JT && in.op != Op::JF) continue;
    REQUIRE(in.imm >= 0);                                // no unpatched -1 placeholders
    REQUIRE(in.imm < (int32_t)code.size());              // must be a real instruction: the VM
                                                         // assigns pc = imm without bounds
                                                         // checking, so == size runs off the end
  }
}

// `if (c) { return; }` at the tail of a void function ends the body in RETV *and*
// leaves the JF pointing one past it. Suppressing the epilogue RETV because the code
// "already ends with RETV" would leave that jump targeting a nonexistent instruction.
TEST_CASE("a jump patched to the end of a void function still lands on a RETV") {
  auto ir = irOf("fn main() { int x = 1; if (x < 2) { return; } }");
  auto& code = ir.funcs[0].code;
  int jfs = 0;
  for (auto& in : code) {
    if (in.op != Op::JF) continue;
    jfs++;
    REQUIRE(in.imm < (int32_t)code.size());          // a real instruction, not one past
    REQUIRE(code[(size_t)in.imm].op == Op::RETV);
  }
  REQUIRE(jfs == 1);
  // Same for both arms returning: the JMP over the else lands past the second RETV.
  auto both = irOf("fn main() { int x = 1; if (x < 2) { return; } else { return; } }");
  auto& bc = both.funcs[0].code;
  for (auto& in : bc) {
    if (in.op != Op::JMP && in.op != Op::JF) continue;
    REQUIRE(in.imm < (int32_t)bc.size());
    REQUIRE(bc[(size_t)in.imm].op == Op::RETV);
  }
}

TEST_CASE("if without else emits one forward jump and no JMP") {
  auto ir = irOf("fn main() { int x = 1; if (x < 2) { print(1); } print(2); }");
  checkGolden(printIR(ir), "ir/if_no_else.txt");
  auto& code = ir.funcs[0].code;
  int jfs = 0, jmps = 0;
  for (auto& in : code) { if (in.op == Op::JF) jfs++; if (in.op == Op::JMP) jmps++; }
  REQUIRE(jfs == 1);
  REQUIRE(jmps == 0);   // nothing to skip over when there is no else branch
}

TEST_CASE("unary operators map to NOT and NEG") {
  auto ir = irOf("fn main() { print(-1); print(!true); }");
  checkGolden(printIR(ir), "ir/unary.txt");
  bool neg = false, no = false;
  for (auto& in : ir.funcs[0].code) {
    if (in.op == Op::NEG) neg = true;
    if (in.op == Op::NOT) no = true;
  }
  REQUIRE(neg);
  REQUIRE(no);
}

// The && result must be a *fresh* vreg, not the left operand's: reusing the left
// vreg would clobber the variable it belongs to.
TEST_CASE("short-circuit result lands in a vreg distinct from its operands") {
  auto ir = irOf("fn main() { bool a = true; bool c = a && a; print(a); print(c); }");
  auto& code = ir.funcs[0].code;
  std::vector<int> printed;
  for (auto& in : code) if (in.op == Op::PRINTB) printed.push_back(in.a);
  REQUIRE(printed.size() == 2);
  REQUIRE(printed[0] != printed[1]);
}
