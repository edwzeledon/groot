#include <catch2/catch_test_macros.hpp>
#include "ast/Ast.h"
using namespace groot;
TEST_CASE("printer formats a minimal function") {
  Program p; Func f; f.name = "main"; f.retType = Type::Void;
  auto ret = std::make_unique<Stmt>(); ret->kind = Stmt::Kind::Return;
  auto lit = std::make_unique<Expr>(); lit->kind = Expr::Kind::IntLit; lit->intValue = 7;
  auto pr  = std::make_unique<Stmt>(); pr->kind = Stmt::Kind::Print; pr->expr = std::move(lit);
  f.body.push_back(std::move(pr)); f.body.push_back(std::move(ret));
  p.funcs.push_back(std::move(f));
  REQUIRE(printAst(p) ==
    "Func main\n"
    "  Print\n"
    "    IntLit 7\n"
    "  Return\n");
}
