#pragma once
#include "ast/Ast.h"
namespace groot {
void analyze(Program& p);  // throws CompileError; annotates Expr::type, Expr/Stmt::varId, Func::vars
}
