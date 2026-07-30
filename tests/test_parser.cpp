#include "GoldenHelper.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "common/CompileError.h"
using namespace groot;
static Program parse(const std::string& s){ return parseProgram(Lexer(s).tokenize()); }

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
