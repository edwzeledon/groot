#pragma once
#include "ast/Ast.h"
namespace groot {
Program parseProgram(std::vector<Token> tokens);  // throws CompileError
}
