#include "GoldenHelper.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "sema/Sema.h"
#include "common/CompileError.h"
using namespace groot;
static Program parse(const std::string& s){ return parseProgram(Lexer(s).tokenize()); }

// Builds "fn f(int p0, int p1, ..., int p<count-1>) {}\nfn main() {}\n".
static std::string funcWithNParams(int count) {
  std::string src = "fn f(";
  for (int i = 0; i < count; i++) {
    if (i > 0) src += ", ";
    src += "int p" + std::to_string(i);
  }
  src += ") {}\nfn main() {}\n";
  return src;
}

TEST_CASE("full fib program parses to golden AST") {
  std::string src =
    "fn fib(int n) -> int {\n"
    "    if (n < 2) { return n; }\n"
    "    return fib(n - 1) + fib(n - 2);\n"
    "}\n"
    "fn main() {\n"
    "    int squares[10];\n"
    "    for (int i = 0; i < 10; i = i + 1) { squares[i] = i * i; }\n"
    "    print(squares[7]);\n"
    "    print(fib(10));\n"
    "}\n";
  checkGolden(printAst(parse(src)), "parser/fib_ast.txt");
}
TEST_CASE("precedence: 1 + 2 * 3 < 7 && !false") {
  checkGolden(printAst(parse("fn main() { bool b = 1 + 2 * 3 < 7 && !false; }")),
              "parser/precedence_ast.txt");
}
TEST_CASE("missing semicolon reports position") {
  try { parse("fn main() { int x = 1 }"); FAIL(); }
  catch (const CompileError& e) {
    REQUIRE(std::string(e.what()).find("expected ';'") != std::string::npos);
    REQUIRE(e.line == 1);
  }
}
TEST_CASE("error cases throw CompileError") {
  REQUIRE_THROWS_AS(parse("fn main() { if n < 2 {} }"), CompileError);   // missing (
  REQUIRE_THROWS_AS(parse("fn main() { 1 + ; }"), CompileError);          // bad expr
  REQUIRE_THROWS_AS(parse("fn main() {"), CompileError);                  // unterminated block
  REQUIRE_THROWS_AS(parse("int x = 1;"), CompileError);                   // decl at top level
  REQUIRE_THROWS_AS(parse("fn main() { int a[3000000000]; }"), CompileError); // array size out of range
}
TEST_CASE("more than 255 parameters is a parse error") {
  try { parse(funcWithNParams(300)); FAIL("expected CompileError"); }
  catch (const CompileError& e) {
    REQUIRE(std::string(e.what()).find("too many parameters") != std::string::npos);
  }
}
TEST_CASE("exactly 255 parameters is accepted by parse and sema") {
  Program p = parse(funcWithNParams(255));
  REQUIRE(p.funcs[0].params.size() == 255);
  analyze(p);  // must not throw
}
TEST_CASE("--ast dump distinguishes if{A}else{B} from if{A;B}") {
  std::string withElse =
    printAst(parse("fn main() { if (true) { print(1); } else { print(2); } }"));
  std::string twoStmts =
    printAst(parse("fn main() { if (true) { print(1); print(2); } }"));
  REQUIRE(withElse != twoStmts);
}
TEST_CASE("if/else-if/else golden AST") {
  std::string src =
    "fn main() {\n"
    "    int x = 1;\n"
    "    if (x == 1) {\n"
    "        print(1);\n"
    "    } else if (x == 2) {\n"
    "        print(2);\n"
    "    } else {\n"
    "        print(3);\n"
    "    }\n"
    "}\n";
  checkGolden(printAst(parse(src)), "parser/else_if_ast.txt");
}
