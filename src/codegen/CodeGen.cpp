#include "codegen/CodeGen.h"
#include "common/CompileError.h"
#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace groot {

namespace {

// Binary operator → opcode. Task 9 covers arithmetic and comparisons only;
// && and || are short-circuiting control flow and belong to Task 10.
Op binaryOpcode(Tok op) {
  switch (op) {
    case Tok::Plus: return Op::ADD;
    case Tok::Minus: return Op::SUB;
    case Tok::Star: return Op::MUL;
    case Tok::Slash: return Op::DIV;
    case Tok::Percent: return Op::MOD;
    case Tok::EqEq: return Op::CMPEQ;
    case Tok::BangEq: return Op::CMPNE;
    case Tok::Lt: return Op::CMPLT;
    case Tok::Le: return Op::CMPLE;
    case Tok::Gt: return Op::CMPGT;
    case Tok::Ge: return Op::CMPGE;
    case Tok::AmpAmp:
    case Tok::PipePipe:
      throw std::logic_error("not yet implemented: short-circuit '&&'/'||' (Task 10)");
    default:
      throw std::logic_error("internal error: unknown binary operator in codegen");
  }
}

// Emits the IR for one function. Slot layout (locked): slots 0..arity-1 are the
// parameters, followed by one contiguous run of arraySize slots per array
// declaration in varId order. Regalloc appends spill slots after numSlots.
class FuncGen {
public:
  FuncGen(const Func& f, const std::unordered_map<std::string, int>& funcIndex,
          std::vector<int64_t>& consts)
      : func_(f), funcIndex_(funcIndex), consts_(consts) {}

  IRFunc run() {
    layoutSlots();
    loadParams();
    for (const StmtPtr& s : func_.body) genStmt(*s);
    if (func_.retType == Type::Void && (code_.empty() || code_.back().op != Op::RETV)) {
      emit(Op::RETV);
    }
    IRFunc out;
    out.name = func_.name;
    out.arity = static_cast<uint8_t>(func_.params.size());
    out.retType = func_.retType;
    out.numSlots = numSlots_;
    out.numVRegs = nextVReg_;
    out.code = std::move(code_);
    return out;
  }

private:
  const Func& func_;
  const std::unordered_map<std::string, int>& funcIndex_;
  std::vector<int64_t>& consts_;
  std::vector<VInstr> code_;
  int nextVReg_ = 0;
  int numSlots_ = 0;
  std::unordered_map<int, int> varToVReg_;   // varId → vreg (scalars)
  std::unordered_map<int, int> arrayBase_;   // varId → first frame slot (arrays)

  int freshVReg() { return nextVReg_++; }

  void emit(Op op, int a = 0, int b = 0, int c = 0, int32_t imm = 0) {
    code_.push_back(VInstr{op, a, b, c, imm});
  }

  void layoutSlots() {
    int slot = static_cast<int>(func_.params.size());
    for (size_t varId = 0; varId < func_.vars.size(); varId++) {
      const VarMeta& meta = func_.vars[varId];
      if (meta.arraySize == -1) continue;   // scalars live in vregs, not slots
      // LOADIDX/STOREIDX pack base and length into the two u16 halves of imm, so
      // a frame that does not fit would silently generate wrong code. Checked
      // *before* the addition: arraySize can be up to INT32_MAX, so adding first
      // would overflow (UB) and could slip past the guard.
      if (meta.arraySize > 0xFFFF - slot) {
        throw CompileError(func_.line, func_.col,
            "function '" + func_.name + "' needs too many frame slots (max 65535)");
      }
      arrayBase_[static_cast<int>(varId)] = slot;
      slot += meta.arraySize;
    }
    numSlots_ = slot;
  }

  void loadParams() {
    for (int i = 0; i < static_cast<int>(func_.params.size()); i++) {
      int v = freshVReg();
      emit(Op::LOADSLOT, v, 0, 0, i);   // param varIds are 0..arity-1
      varToVReg_[i] = v;
    }
  }

  int varVReg(int varId) const {
    auto it = varToVReg_.find(varId);
    if (it == varToVReg_.end()) {
      throw std::logic_error("internal error: use of variable before its declaration in codegen");
    }
    return it->second;
  }

  // imm = base slot (low u16) | array length (high u16)
  int32_t packArray(int varId) const {
    auto it = arrayBase_.find(varId);
    if (it == arrayBase_.end()) {
      throw std::logic_error("internal error: array without a frame slot in codegen");
    }
    uint32_t base = static_cast<uint32_t>(it->second);
    uint32_t length = static_cast<uint32_t>(func_.vars[static_cast<size_t>(varId)].arraySize);
    return static_cast<int32_t>(base | (length << 16));
  }

  int internConst(int64_t value) {
    for (size_t i = 0; i < consts_.size(); i++) {
      if (consts_[i] == value) return static_cast<int>(i);
    }
    consts_.push_back(value);
    return static_cast<int>(consts_.size() - 1);
  }

  int genIntConstant(int64_t value) {
    int dst = freshVReg();
    if (value >= INT32_MIN && value <= INT32_MAX) {
      emit(Op::LOADI, dst, 0, 0, static_cast<int32_t>(value));
    } else {
      emit(Op::LOADK, dst, 0, 0, internConst(value));
    }
    return dst;
  }

  // --- expressions: returns the vreg holding the result ---
  int genExpr(const Expr& e) {
    switch (e.kind) {
      case Expr::Kind::IntLit:
        return genIntConstant(e.intValue);
      case Expr::Kind::BoolLit:
        return genIntConstant(e.boolValue ? 1 : 0);
      case Expr::Kind::Var:
        return varVReg(e.varId);
      case Expr::Kind::Index: {
        int idx = genExpr(*e.lhs);
        int dst = freshVReg();
        emit(Op::LOADIDX, dst, idx, 0, packArray(e.varId));
        return dst;
      }
      case Expr::Kind::Binary: {
        Op op = binaryOpcode(e.op);
        int lhs = genExpr(*e.lhs);
        int rhs = genExpr(*e.rhs);
        int dst = freshVReg();
        emit(op, dst, lhs, rhs);
        return dst;
      }
      case Expr::Kind::Call: {
        // Evaluate every argument first, then stage them in declaration order:
        // an argument expression may itself contain a call, which would clobber
        // a partially-built arg stage.
        std::vector<int> args;
        args.reserve(e.args.size());
        for (const ExprPtr& arg : e.args) args.push_back(genExpr(*arg));
        for (int v : args) emit(Op::PUSHARG, v);
        auto it = funcIndex_.find(e.name);
        if (it == funcIndex_.end()) {
          throw std::logic_error("internal error: call to unknown function '" + e.name + "'");
        }
        // A void call used as a statement still gets a (dead) destination vreg.
        int dst = freshVReg();
        emit(Op::CALL, dst, 0, 0, it->second);
        return dst;
      }
      case Expr::Kind::Unary:
        throw std::logic_error("not yet implemented: unary '!' / '-' (Task 10)");
    }
    throw std::logic_error("internal error: unknown expression kind in codegen");
  }

  // --- statements ---
  void genStmt(const Stmt& s) {
    switch (s.kind) {
      case Stmt::Kind::VarDecl: {
        if (s.arraySize != -1) break;   // storage assigned by layoutSlots()
        int init = genExpr(*s.expr);
        int dst = freshVReg();          // every scalar gets its own dedicated vreg
        emit(Op::MOV, dst, init);
        varToVReg_[s.varId] = dst;
        break;
      }
      case Stmt::Kind::Assign: {
        int src = genExpr(*s.expr);
        emit(Op::MOV, varVReg(s.varId), src);
        break;
      }
      case Stmt::Kind::IndexAssign: {
        int idx = genExpr(*s.index);
        int value = genExpr(*s.expr);
        emit(Op::STOREIDX, value, idx, 0, packArray(s.varId));
        break;
      }
      case Stmt::Kind::Print: {
        int v = genExpr(*s.expr);
        emit(s.expr->type == Type::Bool ? Op::PRINTB : Op::PRINTI, v);
        break;
      }
      case Stmt::Kind::Return: {
        if (s.expr) {
          int v = genExpr(*s.expr);
          emit(Op::RET, v);
        } else {
          emit(Op::RETV);
        }
        break;
      }
      case Stmt::Kind::ExprStmt:
        genExpr(*s.expr);   // result vreg is dead
        break;
      case Stmt::Kind::Block:
        for (const StmtPtr& inner : s.body) genStmt(*inner);
        break;
      case Stmt::Kind::If:
        throw std::logic_error("not yet implemented: if statement (Task 10)");
      case Stmt::Kind::While:
        throw std::logic_error("not yet implemented: while statement (Task 10)");
      case Stmt::Kind::For:
        throw std::logic_error("not yet implemented: for statement (Task 10)");
    }
  }
};

}  // namespace

IRProgram genIR(const Program& p) {
  IRProgram out;
  std::unordered_map<std::string, int> funcIndex;
  for (size_t i = 0; i < p.funcs.size(); i++) {
    funcIndex[p.funcs[i].name] = static_cast<int>(i);
    if (p.funcs[i].name == "main") out.entry = static_cast<uint16_t>(i);
  }
  out.funcs.reserve(p.funcs.size());
  for (const Func& f : p.funcs) {
    out.funcs.push_back(FuncGen(f, funcIndex, out.consts).run());
  }
  return out;
}

}  // namespace groot
