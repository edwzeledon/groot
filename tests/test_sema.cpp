#include "GoldenHelper.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "sema/Sema.h"
#include "common/CompileError.h"
using namespace groot;

static void expectError(const std::string& src, const std::string& needle) {
  try { auto p = parseProgram(Lexer(src).tokenize()); analyze(p); FAIL("no error"); }
  catch (const CompileError& e) {
    INFO(e.what());
    REQUIRE(std::string(e.what()).find(needle) != std::string::npos);
  }
}

TEST_CASE("sema rejects bad programs") {
  expectError("fn f() {}", "missing 'fn main()'");
  expectError("fn main() { x = 1; }", "unknown variable 'x'");
  expectError("fn main() { int x = 1; int x = 2; }", "duplicate variable 'x'");
  expectError("fn main() { if (1) {} }", "condition must be bool");
  expectError("fn main() { bool b = 1 + true; }", "operands of '+' must be int");
  expectError("fn main() { int a[3]; a = 1; }", "cannot assign to array");
  expectError("fn f(int a) -> int { return a; } fn main() { int x = f(true); }",
              "argument 1 of 'f'");
  expectError("fn f() -> int { print(1); } fn main() { int x = f(); }",
              "must end with a return");
  expectError("fn main() { { int y = 1; } y = 2; }", "unknown variable 'y'");
}

TEST_CASE("sema accepts good program and annotates") {
  auto p = parseProgram(Lexer(
    "fn add(int a, int b) -> int { return a + b; }\n"
    "fn main() { int x = add(2, 3); bool b = x == 5 && true; print(b); }").tokenize());
  analyze(p);
  REQUIRE(p.funcs[0].vars.size() == 2);           // params a, b
  REQUIRE(p.funcs[1].vars.size() == 2);           // x, b
  REQUIRE(p.funcs[1].body[0]->expr->type == Type::Int);
}

TEST_CASE("shadowing is legal") {
  auto p = parseProgram(Lexer(
    "fn main() { int x = 1; { int x = 2; print(x); } print(x); }").tokenize());
  analyze(p);
  REQUIRE(p.funcs[0].vars.size() == 2);           // two distinct varIds
}

// --- Rule 1: fn main() must exist, take zero params, return void ---
TEST_CASE("main must take zero params") {
  expectError("fn main(int a) {}", "'main' must take no parameters");
}
TEST_CASE("main must be void") {
  expectError("fn main() -> int { return 1; }", "'main' must return void");
}

// --- Rule 2: unknown function / duplicate function / duplicate variable across scopes ---
TEST_CASE("unknown function call is an error") {
  expectError("fn main() { g(); }", "unknown function 'g'");
}
TEST_CASE("duplicate function name is an error") {
  expectError("fn f() {} fn f() {} fn main() {}", "duplicate function 'f'");
}
TEST_CASE("duplicate param name is an error") {
  expectError("fn f(int a, int a) {} fn main() {}", "duplicate variable 'a'");
}

// --- Rule 3: block scoping (declaration visible to end of block only) ---
TEST_CASE("variable declared later in block is not visible earlier") {
  expectError("fn main() { print(x); int x = 1; }", "unknown variable 'x'");
}

// --- Rule 4: operator typing ---
TEST_CASE("ordering operator requires int operands") {
  expectError("fn main() { bool b = true < 1; }", "operands of '<' must be int");
}
TEST_CASE("equality requires same-type operands") {
  expectError("fn main() { bool b = 1 == true; }", "must have the same type");
}
TEST_CASE("logical and requires bool operands") {
  expectError("fn main() { bool b = 1 && true; }", "operands of '&&' must be bool");
}
TEST_CASE("logical not requires bool operand") {
  expectError("fn main() { bool b = !1; }", "operand of '!' must be bool");
}
TEST_CASE("unary minus requires int operand") {
  expectError("fn main() { int x = -true; }", "operand of unary '-' must be int");
}

// --- Rule 5: condition of while/for must be bool ---
TEST_CASE("while condition must be bool") {
  expectError("fn main() { while (1) {} }", "condition must be bool");
}
TEST_CASE("for condition must be bool") {
  expectError("fn main() { for (int i = 0; 1; i = i + 1) {} }", "condition must be bool");
}

// --- Rule 6: assignment/array rules ---
TEST_CASE("assignment type mismatch is an error") {
  expectError("fn main() { int x = 1; x = true; }", "type mismatch in assignment");
}
TEST_CASE("initializer type mismatch is an error") {
  expectError("fn main() { int x = true; }", "type mismatch in initializer");
}
TEST_CASE("bare array read is an error") {
  expectError("fn main() { int a[3]; print(a); }", "must be indexed");
}
TEST_CASE("bare array as call argument is an error") {
  expectError("fn f(int a) {} fn main() { int a[3]; f(a); }", "must be indexed");
}
TEST_CASE("indexing a scalar is an error") {
  expectError("fn main() { int x = 1; print(x[0]); }", "is not an array");
}
TEST_CASE("array index must be int") {
  expectError("fn main() { int a[3]; print(a[true]); }", "index must be int");
}

// --- Rule 7: call arity / void call in expression ---
TEST_CASE("wrong arity is an error") {
  expectError("fn f(int a) {} fn main() { f(); }", "wrong number of arguments to 'f'");
}
TEST_CASE("void call used in an expression is an error") {
  expectError("fn f() {} fn main() { int x = f(); }", "has no value");
}
TEST_CASE("void call as a bare expression statement is legal") {
  auto p = parseProgram(Lexer("fn f() { print(1); } fn main() { f(); }").tokenize());
  analyze(p);
  REQUIRE(p.funcs[1].body[0]->kind == Stmt::Kind::ExprStmt);
}

// --- Rule 8: return rules ---
TEST_CASE("return value type must match function return type") {
  expectError("fn f() -> int { return true; } fn main() { print(f()); }",
              "return value type must match");
}
TEST_CASE("bare return only allowed in void function") {
  expectError("fn f() -> int { return; } fn main() { print(f()); }",
              "only allowed in void function");
}
TEST_CASE("non-void function must end with a return") {
  expectError("fn f() -> int { if (true) { return 1; } } fn main() { print(f()); }",
              "must end with a return");
}

// --- Rule 9: array size >= 1 ---
TEST_CASE("array size must be at least one") {
  expectError("fn main() { int a[0]; }", "array size out of range");
}

// --- Rule 10: print argument must be int or bool ---
TEST_CASE("print of array is an error") {
  expectError("fn main() { int a[3]; print(a); }", "must be indexed");
}
TEST_CASE("print requires int or bool argument") {
  expectError("fn f() {} fn main() { print(f()); }", "print argument must be int or bool");
}
