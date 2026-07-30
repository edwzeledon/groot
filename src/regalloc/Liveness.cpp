#include "regalloc/RegAlloc.h"

#include <algorithm>

namespace groot {

namespace {

// A vreg with no def and no use anywhere in the body has no live range at all;
// we mark it with this sentinel so the allocator can skip it entirely.
constexpr int kNoRange = -1;

bool isJump(Op op) { return op == Op::JMP || op == Op::JT || op == Op::JF; }

}  // namespace

// Live intervals as plain [firstDef, lastUse] index ranges over the linear
// instruction list, then widened so that anything live across a back edge stays
// live for the whole loop body.
//
// This is deliberately the cheap approximation: no CFG, no dataflow. It is
// sound for the shapes our codegen emits because (a) every vreg is defined
// before it is used on every path, and (b) the back-edge fix below conservatively
// stretches any interval that straddles a loop header down to the back branch.
std::vector<Interval> computeLiveness(const IRFunc& f) {
  // Size from numVRegs but never trust it blindly: a malformed IRFunc that
  // mentions a higher vreg would otherwise index out of bounds.
  int n = f.numVRegs;
  for (const VInstr& in : f.code) {
    const OpInfo& info = opInfo(in.op);
    if (info.a != Role::N) n = std::max(n, in.a + 1);
    if (info.b != Role::N) n = std::max(n, in.b + 1);
    if (info.c != Role::N) n = std::max(n, in.c + 1);
  }

  std::vector<Interval> iv((size_t)std::max(n, 0));
  for (int v = 0; v < n; ++v) iv[(size_t)v] = Interval{v, kNoRange, kNoRange};

  // --- Pass 1: one forward sweep, def opens the range, use extends it. ---
  auto def = [&](int v, int i) {
    Interval& r = iv[(size_t)v];
    if (r.start == kNoRange) {
      r.start = i;
      r.end = i;
    } else {
      // Redefinition of a still-live vreg (loop counters, accumulators): the
      // range is not split, it just keeps growing.
      r.end = std::max(r.end, i);
    }
  };
  auto use = [&](int v, int i) {
    Interval& r = iv[(size_t)v];
    // A use with no preceding def should not happen, but if it does we open the
    // range here rather than leaving a half-initialised interval behind.
    if (r.start == kNoRange) r.start = i;
    r.end = std::max(r.end, i);
  };

  for (size_t i = 0; i < f.code.size(); ++i) {
    const VInstr& in = f.code[i];
    const OpInfo& info = opInfo(in.op);
    int idx = (int)i;
    // Uses first, so that an in-place update like `%0 = %0 + %1` is treated as
    // reading the old value before writing the new one.
    if (info.a == Role::U) use(in.a, idx);
    if (info.b == Role::U) use(in.b, idx);
    if (info.c == Role::U) use(in.c, idx);
    if (info.a == Role::D) def(in.a, idx);
    if (info.b == Role::D) def(in.b, idx);
    if (info.c == Role::D) def(in.c, idx);
  }

  // --- Pass 2: back-edge fix, iterated to fixpoint. ---
  // A backward branch at j targeting imm means everything live at the loop
  // header is live again after one trip, so its range must cover the branch.
  // Iterate because widening an interval can make it straddle an *outer* loop's
  // header, which then has to widen it again (nested loops).
  bool changed = true;
  while (changed) {
    changed = false;
    for (size_t j = 0; j < f.code.size(); ++j) {
      const VInstr& in = f.code[j];
      if (!isJump(in.op)) continue;
      int target = in.imm;
      int branch = (int)j;
      if (target > branch) continue;  // forward branch: no loop-carried liveness
      for (Interval& r : iv) {
        if (r.start == kNoRange) continue;
        if (r.start <= target && r.end >= target && r.end < branch) {
          r.end = branch;
          changed = true;
        }
      }
    }
  }

  return iv;
}

}  // namespace groot
