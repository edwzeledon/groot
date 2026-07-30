#include "ast/Ast.h"
#include <sstream>
#include <string>

namespace groot {

const char* typeName(Type t) {
  switch (t) {
    case Type::Int: return "int";
    case Type::Bool: return "bool";
    case Type::Void: return "void";
  }
  return "";
}

static const char* opText(Tok op) {
  switch (op) {
    case Tok::Plus: return "+";
    case Tok::Minus: return "-";
    case Tok::Star: return "*";
    case Tok::Slash: return "/";
    case Tok::Percent: return "%";
    case Tok::EqEq: return "==";
    case Tok::BangEq: return "!=";
    case Tok::Lt: return "<";
    case Tok::Gt: return ">";
    case Tok::Le: return "<=";
    case Tok::Ge: return ">=";
    case Tok::AmpAmp: return "&&";
    case Tok::PipePipe: return "||";
    case Tok::Bang: return "!";
    default: return "?";
  }
}

static void printExpr(const Expr* e, int depth, std::string& out);
static void printStmt(const Stmt* s, int depth, std::string& out);

static void indent(int depth, std::string& out) {
  for (int i = 0; i < depth * 2; i++) {
    out += ' ';
  }
}

static void printExpr(const Expr* e, int depth, std::string& out) {
  if (!e) return;
  indent(depth, out);
  switch (e->kind) {
    case Expr::Kind::IntLit:
      out += "IntLit " + std::to_string(e->intValue) + "\n";
      break;
    case Expr::Kind::BoolLit:
      out += "BoolLit " + (e->boolValue ? std::string("true") : std::string("false")) + "\n";
      break;
    case Expr::Kind::Var:
      out += "Var " + e->name + "\n";
      break;
    case Expr::Kind::Index:
      out += "Index " + e->name + "\n";
      printExpr(e->lhs.get(), depth + 1, out);
      break;
    case Expr::Kind::Unary:
      out += "Unary " + std::string(opText(e->op)) + "\n";
      printExpr(e->lhs.get(), depth + 1, out);
      break;
    case Expr::Kind::Binary:
      out += "Binary " + std::string(opText(e->op)) + "\n";
      printExpr(e->lhs.get(), depth + 1, out);
      printExpr(e->rhs.get(), depth + 1, out);
      break;
    case Expr::Kind::Call:
      out += "Call " + e->name + "\n";
      for (const auto& arg : e->args) {
        printExpr(arg.get(), depth + 1, out);
      }
      break;
  }
}

static void printStmt(const Stmt* s, int depth, std::string& out) {
  if (!s) return;
  indent(depth, out);
  switch (s->kind) {
    case Stmt::Kind::VarDecl: {
      out += "VarDecl " + std::string(typeName(s->declType));
      if (s->arraySize != -1) {
        out += " " + s->name + "[" + std::to_string(s->arraySize) + "]\n";
      } else {
        out += " " + s->name + "\n";
      }
      if (s->expr) printExpr(s->expr.get(), depth + 1, out);
      break;
    }
    case Stmt::Kind::Assign:
      out += "Assign " + s->name + "\n";
      printExpr(s->expr.get(), depth + 1, out);
      break;
    case Stmt::Kind::IndexAssign:
      out += "IndexAssign " + s->name + "\n";
      printExpr(s->index.get(), depth + 1, out);
      printExpr(s->expr.get(), depth + 1, out);
      break;
    case Stmt::Kind::If:
      out += "If\n";
      printExpr(s->expr.get(), depth + 1, out);
      for (const auto& stmt : s->body) {
        printStmt(stmt.get(), depth + 1, out);
      }
      if (!s->elseBody.empty()) {
        // Marked with its own "Else" line at depth+1 (siblings with the
        // then-body statements) so the dump makes if{A}else{B} visibly
        // distinct from if{A;B} — both would otherwise print identically
        // as a flat run of statements under the If node.
        indent(depth + 1, out);
        out += "Else\n";
        for (const auto& stmt : s->elseBody) {
          printStmt(stmt.get(), depth + 2, out);
        }
      }
      break;
    case Stmt::Kind::While:
      out += "While\n";
      printExpr(s->expr.get(), depth + 1, out);
      for (const auto& stmt : s->body) {
        printStmt(stmt.get(), depth + 1, out);
      }
      break;
    case Stmt::Kind::For:
      out += "For\n";
      if (s->init) printStmt(s->init.get(), depth + 1, out);
      if (s->expr) printExpr(s->expr.get(), depth + 1, out);
      if (s->step) printStmt(s->step.get(), depth + 1, out);
      for (const auto& stmt : s->body) {
        printStmt(stmt.get(), depth + 1, out);
      }
      break;
    case Stmt::Kind::Return:
      out += "Return\n";
      if (s->expr) printExpr(s->expr.get(), depth + 1, out);
      break;
    case Stmt::Kind::Print:
      out += "Print\n";
      printExpr(s->expr.get(), depth + 1, out);
      break;
    case Stmt::Kind::Block:
      out += "Block\n";
      for (const auto& stmt : s->body) {
        printStmt(stmt.get(), depth + 1, out);
      }
      break;
    case Stmt::Kind::ExprStmt:
      out += "ExprStmt\n";
      printExpr(s->expr.get(), depth + 1, out);
      break;
  }
}

std::string printAst(const Program& p) {
  std::string out;
  for (const auto& func : p.funcs) {
    out += "Func " + func.name;
    // Print parameters if any
    if (!func.params.empty()) {
      out += "(";
      for (size_t i = 0; i < func.params.size(); i++) {
        if (i > 0) out += ", ";
        out += typeName(func.params[i].type);
        out += " " + func.params[i].name;
      }
      out += ")";
    }
    // Print return type if non-void
    if (func.retType != Type::Void) {
      out += " -> " + std::string(typeName(func.retType));
    }
    out += "\n";
    for (const auto& stmt : func.body) {
      printStmt(stmt.get(), 1, out);
    }
  }
  return out;
}

}
