#pragma once
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
#include "lexer/Token.h"
namespace groot {
enum class Type { Int, Bool, Void };
const char* typeName(Type t);

struct Expr; using ExprPtr = std::unique_ptr<Expr>;
struct Stmt; using StmtPtr = std::unique_ptr<Stmt>;

struct Expr {
  enum class Kind { IntLit, BoolLit, Var, Index, Unary, Binary, Call };
  Kind kind; int line = 0, col = 0;
  Type type = Type::Void;          // filled by sema
  int64_t intValue = 0;            // IntLit
  bool boolValue = false;          // BoolLit
  std::string name;                // Var, Index (array name), Call (callee)
  int varId = -1;                  // Var, Index — filled by sema
  Tok op = Tok::Eof;               // Unary, Binary
  ExprPtr lhs, rhs;                // Binary; Unary operand in lhs; Index index-expr in lhs
  std::vector<ExprPtr> args;       // Call
};

struct Stmt {
  enum class Kind { VarDecl, Assign, IndexAssign, If, While, For, Return, Print, Block, ExprStmt };
  Kind kind; int line = 0, col = 0;
  Type declType = Type::Void;      // VarDecl
  int arraySize = -1;              // VarDecl: -1 = scalar, else fixed size
  std::string name;                // VarDecl, Assign, IndexAssign
  int varId = -1;                  // filled by sema
  ExprPtr index;                   // IndexAssign
  ExprPtr expr;                    // init value / RHS / condition / return value / print arg / call
  std::vector<StmtPtr> body;       // Block, If-then, While body, For body
  std::vector<StmtPtr> elseBody;   // If
  StmtPtr init, step;              // For
};

struct Param { Type type; std::string name; };
struct VarMeta { Type type; int arraySize; };   // filled by sema, indexed by varId
struct Func {
  std::string name; std::vector<Param> params; Type retType = Type::Void;
  std::vector<StmtPtr> body; int line = 0, col = 0;
  std::vector<VarMeta> vars;       // filled by sema
};
struct Program { std::vector<Func> funcs; };

std::string printAst(const Program& p);
}
