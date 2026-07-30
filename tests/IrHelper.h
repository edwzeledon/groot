#pragma once
// Shared front-end driver for tests that need IR from a source string.
// Hoisted out of test_codegen.cpp so downstream passes (regalloc, ...) can
// reuse the exact same source -> tokens -> AST -> sema -> IR path.
#include <string>
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "sema/Sema.h"
#include "codegen/CodeGen.h"
#include "codegen/Ir.h"

inline groot::IRProgram irOf(const std::string& src) {
  auto p = groot::parseProgram(groot::Lexer(src).tokenize());
  groot::analyze(p);
  return groot::genIR(p);
}
