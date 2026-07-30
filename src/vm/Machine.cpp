#include "vm/Machine.h"
#include <climits>
#include <cstdint>

namespace groot {

const char* faultName(Fault f) {
  switch (f) {
    case Fault::None: return "None";
    case Fault::DivByZero: return "DivByZero";
    case Fault::ModByZero: return "ModByZero";
    case Fault::OutOfBounds: return "OutOfBounds";
    case Fault::CallDepth: return "CallDepth";
    case Fault::BadOpcode: return "BadOpcode";
    case Fault::MissingReturn: return "MissingReturn";
  }
  return "Unknown";
}

Machine::Machine(const Module& m, std::ostream& out, int maxDepth)
    : mod_(m), out_(out), maxDepth_(maxDepth) {}

RunResult Machine::run() {
  RunResult result;
  stack_.clear();
  overflow_ = false;

  Frame initial;
  initial.funcIdx = mod_.entry;
  initial.slots.assign(mod_.funcs[initial.funcIdx].frameSize, 0);
  stack_.push_back(std::move(initial));

  while (!stack_.empty()) {
    Frame& top = stack_.back();
    const FuncInfo& fi = mod_.funcs[top.funcIdx];

    if (top.pc >= fi.codeLen) {
      // Falls off the end of the function body. Codegen always appends an
      // explicit RETV/RET, so this is a safety net rather than the normal
      // path: treat it exactly like an implicit RETV. If this was the entry
      // frame, that ends the run cleanly; otherwise pop back to the caller
      // without writing a return value.
      stack_.pop_back();
      if (stack_.empty()) break;
      continue;
    }

    const Instr& instr = mod_.code[fi.codeOffset + top.pc];
    ++top.pc;  // pre-increment: pc now points past the instruction just fetched
    const Op op = instr.op;

    auto fault = [&](Fault flt) {
      result.fault = flt;
      result.faultFunc = fi.name;
      result.faultPc = top.pc - 1;
      result.overflow = overflow_;
    };

    if (op >= Op::COUNT) {
      fault(Fault::BadOpcode);
      return result;
    }

    const OpInfo& info = opInfo(op);
    if ((info.a != Role::N && instr.a >= 8) ||
        (info.b != Role::N && instr.b >= 8) ||
        (info.c != Role::N && instr.c >= 8)) {
      fault(Fault::BadOpcode);
      return result;
    }

    switch (op) {
      case Op::LOADI:
        top.regs[instr.a] = instr.imm;
        break;
      case Op::LOADK: {
        if (instr.imm < 0 || (size_t)instr.imm >= mod_.consts.size()) {
          fault(Fault::BadOpcode);
          return result;
        }
        top.regs[instr.a] = mod_.consts[instr.imm];
        break;
      }
      case Op::MOV:
        top.regs[instr.a] = top.regs[instr.b];
        break;
      case Op::ADD: {
        int64_t res;
        bool ov = __builtin_add_overflow(top.regs[instr.b], top.regs[instr.c], &res);
        top.regs[instr.a] = res;
        if (ov) overflow_ = true;
        break;
      }
      case Op::SUB: {
        int64_t res;
        bool ov = __builtin_sub_overflow(top.regs[instr.b], top.regs[instr.c], &res);
        top.regs[instr.a] = res;
        if (ov) overflow_ = true;
        break;
      }
      case Op::MUL: {
        int64_t res;
        bool ov = __builtin_mul_overflow(top.regs[instr.b], top.regs[instr.c], &res);
        top.regs[instr.a] = res;
        if (ov) overflow_ = true;
        break;
      }
      case Op::DIV: {
        int64_t lhs = top.regs[instr.b], rhs = top.regs[instr.c];
        if (rhs == 0) {
          fault(Fault::DivByZero);
          return result;
        }
        if (lhs == INT64_MIN && rhs == -1) {
          top.regs[instr.a] = INT64_MIN;  // avoid UB from INT64_MIN / -1
          overflow_ = true;
        } else {
          top.regs[instr.a] = lhs / rhs;
        }
        break;
      }
      case Op::MOD: {
        int64_t lhs = top.regs[instr.b], rhs = top.regs[instr.c];
        if (rhs == 0) {
          fault(Fault::ModByZero);
          return result;
        }
        if (lhs == INT64_MIN && rhs == -1) {
          top.regs[instr.a] = 0;  // avoid UB from INT64_MIN % -1
          overflow_ = true;
        } else {
          top.regs[instr.a] = lhs % rhs;
        }
        break;
      }
      case Op::NEG: {
        int64_t res;
        bool ov = __builtin_sub_overflow((int64_t)0, top.regs[instr.b], &res);
        top.regs[instr.a] = res;
        if (ov) overflow_ = true;
        break;
      }
      case Op::CMPEQ:
        top.regs[instr.a] = (top.regs[instr.b] == top.regs[instr.c]) ? 1 : 0;
        break;
      case Op::CMPNE:
        top.regs[instr.a] = (top.regs[instr.b] != top.regs[instr.c]) ? 1 : 0;
        break;
      case Op::CMPLT:
        top.regs[instr.a] = (top.regs[instr.b] < top.regs[instr.c]) ? 1 : 0;
        break;
      case Op::CMPLE:
        top.regs[instr.a] = (top.regs[instr.b] <= top.regs[instr.c]) ? 1 : 0;
        break;
      case Op::CMPGT:
        top.regs[instr.a] = (top.regs[instr.b] > top.regs[instr.c]) ? 1 : 0;
        break;
      case Op::CMPGE:
        top.regs[instr.a] = (top.regs[instr.b] >= top.regs[instr.c]) ? 1 : 0;
        break;
      case Op::NOT:
        top.regs[instr.a] = (top.regs[instr.b] == 0) ? 1 : 0;
        break;
      case Op::JMP:
        top.pc = instr.imm;
        break;
      case Op::JT:
        if (top.regs[instr.a] != 0) top.pc = instr.imm;
        break;
      case Op::JF:
        if (top.regs[instr.a] == 0) top.pc = instr.imm;
        break;
      case Op::LOADSLOT: {
        if (instr.imm < 0 || (size_t)instr.imm >= top.slots.size()) {
          fault(Fault::OutOfBounds);
          return result;
        }
        top.regs[instr.a] = top.slots[instr.imm];
        break;
      }
      case Op::STORESLOT: {
        if (instr.imm < 0 || (size_t)instr.imm >= top.slots.size()) {
          fault(Fault::OutOfBounds);
          return result;
        }
        top.slots[instr.imm] = top.regs[instr.a];
        break;
      }
      case Op::LOADIDX: {
        uint32_t packed = (uint32_t)instr.imm;
        uint16_t base = (uint16_t)(packed & 0xFFFFu);
        uint16_t length = (uint16_t)((packed >> 16) & 0xFFFFu);
        int64_t index = top.regs[instr.b];
        if (index < 0 || index >= (int64_t)length) {
          fault(Fault::OutOfBounds);
          return result;
        }
        size_t slotIdx = (size_t)base + (size_t)index;
        if (slotIdx >= top.slots.size()) {
          fault(Fault::OutOfBounds);
          return result;
        }
        top.regs[instr.a] = top.slots[slotIdx];
        break;
      }
      case Op::STOREIDX: {
        uint32_t packed = (uint32_t)instr.imm;
        uint16_t base = (uint16_t)(packed & 0xFFFFu);
        uint16_t length = (uint16_t)((packed >> 16) & 0xFFFFu);
        int64_t index = top.regs[instr.b];
        if (index < 0 || index >= (int64_t)length) {
          fault(Fault::OutOfBounds);
          return result;
        }
        size_t slotIdx = (size_t)base + (size_t)index;
        if (slotIdx >= top.slots.size()) {
          fault(Fault::OutOfBounds);
          return result;
        }
        top.slots[slotIdx] = top.regs[instr.a];
        break;
      }
      case Op::PUSHARG:
        argStage_.push_back(top.regs[instr.a]);
        break;
      case Op::CALL: {
        if (instr.imm < 0 || (size_t)instr.imm >= mod_.funcs.size()) {
          fault(Fault::BadOpcode);
          return result;
        }
        const FuncInfo& callee = mod_.funcs[instr.imm];
        if (stack_.size() >= (size_t)maxDepth_) {
          result.fault = Fault::CallDepth;
          result.faultFunc = callee.name;
          result.faultPc = top.pc - 1;
          result.overflow = overflow_;
          return result;
        }
        if (argStage_.size() < callee.arity) {
          fault(Fault::BadOpcode);
          return result;
        }
        Frame callFrame;
        callFrame.slots.assign(callee.frameSize, 0);
        // Last `arity` staged values belong to this call, in declaration order.
        size_t base = argStage_.size() - callee.arity;
        for (uint8_t i = 0; i < callee.arity; ++i) {
          callFrame.slots[i] = argStage_[base + i];
        }
        argStage_.resize(base);
        callFrame.dstReg = instr.a;
        callFrame.funcIdx = (uint16_t)instr.imm;
        callFrame.pc = 0;
        stack_.push_back(std::move(callFrame));
        break;
      }
      case Op::RET: {
        int64_t value = top.regs[instr.a];
        uint8_t dst = top.dstReg;
        stack_.pop_back();
        if (stack_.empty()) {
          result.overflow = overflow_;
          return result;
        }
        stack_.back().regs[dst] = value;
        break;
      }
      case Op::RETV: {
        stack_.pop_back();
        if (stack_.empty()) {
          result.overflow = overflow_;
          return result;
        }
        break;
      }
      case Op::PRINTI:
        out_ << top.regs[instr.a] << '\n';
        break;
      case Op::PRINTB:
        out_ << (top.regs[instr.a] != 0 ? "true" : "false") << '\n';
        break;
      case Op::HALT:
        result.overflow = overflow_;
        return result;
      case Op::COUNT:
        fault(Fault::BadOpcode);
        return result;
    }
  }

  result.overflow = overflow_;
  return result;
}

}  // namespace groot
