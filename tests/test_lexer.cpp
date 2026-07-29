#include <catch2/catch_test_macros.hpp>
#include "lexer/Lexer.h"
#include "common/CompileError.h"
using namespace groot;

static std::vector<Token> lex(const std::string& s) { return Lexer(s).tokenize(); }

TEST_CASE("keywords and identifiers") {
  auto t = lex("fn foo int bool true false if else while for return print");
  REQUIRE(t[0].type == Tok::Fn);
  REQUIRE(t[1].type == Tok::Identifier);
  REQUIRE(t[1].text == "foo");
  REQUIRE(t[11].type == Tok::Print);
  REQUIRE(t.back().type == Tok::Eof);
}
TEST_CASE("all operators including two-char") {
  auto t = lex("-> == != <= >= && || ! < > = + - * / %");
  REQUIRE(t[0].type == Tok::Arrow);
  REQUIRE(t[1].type == Tok::EqEq);
  REQUIRE(t[2].type == Tok::BangEq);
  REQUIRE(t[6].type == Tok::PipePipe);
  REQUIRE(t[10].type == Tok::Eq);
}
TEST_CASE("line and column tracking") {
  auto t = lex("fn\n  foo");
  REQUIRE(t[0].line == 1); REQUIRE(t[0].col == 1);
  REQUIRE(t[1].line == 2); REQUIRE(t[1].col == 3);
}
TEST_CASE("comments are skipped") {
  auto t = lex("1 // whole rest of line 2 3\n4");
  REQUIRE(t.size() == 3);  // 1, 4, Eof
  REQUIRE(t[1].text == "4");
}
TEST_CASE("numbers keep full text") {
  auto t = lex("12345678901234");
  REQUIRE(t[0].type == Tok::Number);
  REQUIRE(t[0].text == "12345678901234");
}
TEST_CASE("unknown character is a CompileError with position") {
  REQUIRE_THROWS_AS(lex("a @ b"), CompileError);
  try { lex("a\n @"); } catch (const CompileError& e) {
    REQUIRE(e.line == 2); REQUIRE(e.col == 2);
  }
}
TEST_CASE("lone ampersand is an error") {
  REQUIRE_THROWS_AS(lex("a & b"), CompileError);
}
