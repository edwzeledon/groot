#include "sema/Sema.h"
#include "common/CompileError.h"
#include <unordered_map>
#include <string>

namespace groot {

namespace {

const char* opText(Tok op) {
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

struct Scope { std::unordered_map<std::string, int> names; };

class SemaImpl {
public:
  explicit SemaImpl(Program& p) : prog_(p) {}

  void run() {
    // Pass 1: collect function table, reject duplicate names, validate main.
    Func* mainFunc = nullptr;
    for (Func& f : prog_.funcs) {
      if (funcs_.count(f.name)) {
        throw CompileError(f.line, f.col, "duplicate function '" + f.name + "'");
      }
      funcs_[f.name] = &f;
      if (f.name == "main") mainFunc = &f;
    }
    if (!mainFunc) {
      throw CompileError(1, 1, "missing 'fn main()'");
    }
    if (!mainFunc->params.empty()) {
      throw CompileError(mainFunc->line, mainFunc->col, "'main' must take no parameters");
    }
    if (mainFunc->retType != Type::Void) {
      throw CompileError(mainFunc->line, mainFunc->col, "'main' must return void");
    }

    // Pass 2: check each function body.
    for (Func& f : prog_.funcs) {
      checkFunc(f);
    }
  }

private:
  Program& prog_;
  std::unordered_map<std::string, Func*> funcs_;
  std::vector<Scope> scopes_;

  // --- scope helpers ---
  void pushScope() { scopes_.emplace_back(); }
  void popScope() { scopes_.pop_back(); }

  int declare(Func& f, const std::string& name, Type t, int arraySize, int line, int col) {
    Scope& cur = scopes_.back();
    if (cur.names.count(name)) {
      throw CompileError(line, col, "duplicate variable '" + name + "'");
    }
    int varId = static_cast<int>(f.vars.size());
    f.vars.push_back(VarMeta{t, arraySize});
    cur.names[name] = varId;
    return varId;
  }

  int lookup(const std::string& name, int line, int col) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
      auto found = it->names.find(name);
      if (found != it->names.end()) return found->second;
    }
    throw CompileError(line, col, "unknown variable '" + name + "'");
  }

  // --- function-level ---
  void checkFunc(Func& f) {
    scopes_.clear();
    curFunc_ = &f;
    pushScope();
    for (Param& param : f.params) {
      declare(f, param.name, param.type, -1, f.line, f.col);
    }
    checkStmts(f, f.body);
    if (f.retType != Type::Void) {
      bool endsWithReturn = !f.body.empty() && f.body.back()->kind == Stmt::Kind::Return;
      if (!endsWithReturn) {
        throw CompileError(f.line, f.col,
            "function '" + f.name + "' must end with a return statement");
      }
    }
    popScope();
  }

  void checkStmts(Func& f, std::vector<StmtPtr>& stmts) {
    for (StmtPtr& s : stmts) {
      checkStmt(f, *s);
    }
  }

  // --- statement-level ---
  void checkStmt(Func& f, Stmt& s) {
    switch (s.kind) {
      case Stmt::Kind::VarDecl: {
        if (s.arraySize != -1) {
          if (s.arraySize < 1) {
            throw CompileError(s.line, s.col, "array size out of range");
          }
          s.varId = declare(f, s.name, s.declType, s.arraySize, s.line, s.col);
        } else {
          Type initType = checkExpr(*s.expr);
          if (initType != s.declType) {
            throw CompileError(s.expr->line, s.expr->col,
                "type mismatch in initializer for '" + s.name + "': expected '" +
                typeName(s.declType) + "', got '" + typeName(initType) + "'");
          }
          s.varId = declare(f, s.name, s.declType, -1, s.line, s.col);
        }
        break;
      }
      case Stmt::Kind::Assign: {
        int varId = lookup(s.name, s.line, s.col);
        VarMeta& meta = f.vars[varId];
        if (meta.arraySize != -1) {
          throw CompileError(s.line, s.col, "cannot assign to array '" + s.name + "'");
        }
        Type rhsType = checkExpr(*s.expr);
        if (rhsType != meta.type) {
          throw CompileError(s.expr->line, s.expr->col,
              "type mismatch in assignment to '" + s.name + "': expected '" +
              typeName(meta.type) + "', got '" + typeName(rhsType) + "'");
        }
        s.varId = varId;
        break;
      }
      case Stmt::Kind::IndexAssign: {
        int varId = lookup(s.name, s.line, s.col);
        VarMeta& meta = f.vars[varId];
        if (meta.arraySize == -1) {
          throw CompileError(s.line, s.col, "'" + s.name + "' is not an array");
        }
        Type idxType = checkExpr(*s.index);
        if (idxType != Type::Int) {
          throw CompileError(s.index->line, s.index->col, "array index must be int");
        }
        Type rhsType = checkExpr(*s.expr);
        if (rhsType != meta.type) {
          throw CompileError(s.expr->line, s.expr->col,
              "type mismatch in assignment to '" + s.name + "': expected '" +
              typeName(meta.type) + "', got '" + typeName(rhsType) + "'");
        }
        s.varId = varId;
        break;
      }
      case Stmt::Kind::If: {
        Type condType = checkExpr(*s.expr);
        if (condType != Type::Bool) {
          throw CompileError(s.expr->line, s.expr->col, "if condition must be bool");
        }
        pushScope();
        checkStmts(f, s.body);
        popScope();
        pushScope();
        checkStmts(f, s.elseBody);
        popScope();
        break;
      }
      case Stmt::Kind::While: {
        Type condType = checkExpr(*s.expr);
        if (condType != Type::Bool) {
          throw CompileError(s.expr->line, s.expr->col, "while condition must be bool");
        }
        pushScope();
        checkStmts(f, s.body);
        popScope();
        break;
      }
      case Stmt::Kind::For: {
        pushScope();
        if (s.init) checkStmt(f, *s.init);
        Type condType = checkExpr(*s.expr);
        if (condType != Type::Bool) {
          throw CompileError(s.expr->line, s.expr->col, "for condition must be bool");
        }
        if (s.step) checkStmt(f, *s.step);
        checkStmts(f, s.body);
        popScope();
        break;
      }
      case Stmt::Kind::Return: {
        if (!s.expr) {
          if (f.retType != Type::Void) {
            throw CompileError(s.line, s.col,
                "bare 'return' is only allowed in void functions");
          }
        } else {
          Type retExprType = checkExpr(*s.expr);
          if (f.retType == Type::Void) {
            throw CompileError(s.expr->line, s.expr->col,
                "cannot return a value from a void function");
          }
          if (retExprType != f.retType) {
            throw CompileError(s.expr->line, s.expr->col,
                "return value type must match function return type (expected '" +
                std::string(typeName(f.retType)) + "', got '" + typeName(retExprType) + "')");
          }
        }
        break;
      }
      case Stmt::Kind::Print: {
        // voidAllowed=true: let a void call through checkExpr so the
        // print-specific rejection below (rather than the generic
        // "has no value" call-expression check) is what fires and is
        // actually exercised — a bare/array-typed argument is still
        // caught earlier by the Var/Index checks regardless.
        Type argType = checkExpr(*s.expr, /*voidAllowed=*/true);
        if (argType != Type::Int && argType != Type::Bool) {
          throw CompileError(s.expr->line, s.expr->col,
              "print argument must be int or bool");
        }
        break;
      }
      case Stmt::Kind::Block: {
        pushScope();
        checkStmts(f, s.body);
        popScope();
        break;
      }
      case Stmt::Kind::ExprStmt: {
        checkExpr(*s.expr, /*voidAllowed=*/true);
        break;
      }
    }
  }

  // --- expression-level ---
  Type checkExpr(Expr& e, bool voidAllowed = false) {
    switch (e.kind) {
      case Expr::Kind::IntLit:
        e.type = Type::Int;
        return e.type;
      case Expr::Kind::BoolLit:
        e.type = Type::Bool;
        return e.type;
      case Expr::Kind::Var: {
        int varId = lookup(e.name, e.line, e.col);
        VarMeta& meta = curVars(varId);
        if (meta.arraySize != -1) {
          throw CompileError(e.line, e.col, "array '" + e.name + "' must be indexed");
        }
        e.varId = varId;
        e.type = meta.type;
        return e.type;
      }
      case Expr::Kind::Index: {
        int varId = lookup(e.name, e.line, e.col);
        VarMeta& meta = curVars(varId);
        if (meta.arraySize == -1) {
          throw CompileError(e.line, e.col, "'" + e.name + "' is not an array");
        }
        Type idxType = checkExpr(*e.lhs);
        if (idxType != Type::Int) {
          throw CompileError(e.lhs->line, e.lhs->col, "array index must be int");
        }
        e.varId = varId;
        e.type = meta.type;
        return e.type;
      }
      case Expr::Kind::Unary: {
        Type operandType = checkExpr(*e.lhs);
        if (e.op == Tok::Bang) {
          if (operandType != Type::Bool) {
            throw CompileError(e.line, e.col, "operand of '!' must be bool");
          }
          e.type = Type::Bool;
        } else {  // Minus
          if (operandType != Type::Int) {
            throw CompileError(e.line, e.col, "operand of unary '-' must be int");
          }
          e.type = Type::Int;
        }
        return e.type;
      }
      case Expr::Kind::Binary: {
        Type lt = checkExpr(*e.lhs);
        Type rt = checkExpr(*e.rhs);
        switch (e.op) {
          case Tok::Plus: case Tok::Minus: case Tok::Star: case Tok::Slash: case Tok::Percent:
            if (lt != Type::Int || rt != Type::Int) {
              throw CompileError(e.line, e.col,
                  std::string("operands of '") + opText(e.op) + "' must be int");
            }
            e.type = Type::Int;
            break;
          case Tok::Lt: case Tok::Gt: case Tok::Le: case Tok::Ge:
            if (lt != Type::Int || rt != Type::Int) {
              throw CompileError(e.line, e.col,
                  std::string("operands of '") + opText(e.op) + "' must be int");
            }
            e.type = Type::Bool;
            break;
          case Tok::EqEq: case Tok::BangEq:
            if (lt != rt) {
              throw CompileError(e.line, e.col,
                  std::string("operands of '") + opText(e.op) + "' must have the same type");
            }
            e.type = Type::Bool;
            break;
          case Tok::AmpAmp: case Tok::PipePipe:
            if (lt != Type::Bool || rt != Type::Bool) {
              throw CompileError(e.line, e.col,
                  std::string("operands of '") + opText(e.op) + "' must be bool");
            }
            e.type = Type::Bool;
            break;
          default:
            throw CompileError(e.line, e.col, "internal error: unknown binary operator");
        }
        return e.type;
      }
      case Expr::Kind::Call: {
        auto found = funcs_.find(e.name);
        if (found == funcs_.end()) {
          throw CompileError(e.line, e.col, "unknown function '" + e.name + "'");
        }
        Func* callee = found->second;
        if (e.args.size() != callee->params.size()) {
          throw CompileError(e.line, e.col,
              "wrong number of arguments to '" + e.name + "'");
        }
        for (size_t i = 0; i < e.args.size(); i++) {
          Type argType = checkExpr(*e.args[i]);
          Type paramType = callee->params[i].type;
          if (argType != paramType) {
            throw CompileError(e.args[i]->line, e.args[i]->col,
                "argument " + std::to_string(i + 1) + " of '" + e.name + "' must be " +
                typeName(paramType) + ", got " + typeName(argType));
          }
        }
        if (callee->retType == Type::Void) {
          if (!voidAllowed) {
            throw CompileError(e.line, e.col,
                "call to void function '" + e.name + "' has no value");
          }
          e.type = Type::Void;
        } else {
          e.type = callee->retType;
        }
        return e.type;
      }
    }
    throw CompileError(e.line, e.col, "internal error: unknown expression kind");
  }

  VarMeta& curVars(int varId) {
    // varId refers into the currently-analyzed function's vars vector.
    return curFunc_->vars[varId];
  }

  Func* curFunc_ = nullptr;
};

}  // namespace

void analyze(Program& p) {
  SemaImpl sema(p);
  sema.run();
}

}  // namespace groot
