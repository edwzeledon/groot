#include "regalloc/RegAlloc.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace groot {

namespace {

constexpr int kNoRange = -1;

// The VM gives every frame 8 registers. r6/r7 are reserved as scratch for the
// spill code inserted below, so the allocator may never hand them out no
// matter what the caller passes for maxRegs.
constexpr int kPhysRegs = 8;
constexpr int kMaxAllocatable = 6;
constexpr int kScratch0 = 6;   // first spilled use, and every spilled def
constexpr int kScratch1 = 7;   // second *distinct* spilled use

// No opcode in Opcodes.def reads more than two registers, so two scratch
// registers are always enough for one instruction's worth of reloads.
constexpr int kMaxScratch = kPhysRegs - kMaxAllocatable;
static_assert(kScratch1 == kScratch0 + kMaxScratch - 1,
              "kScratch1 must be the last physical register in the scratch pair");

int clampRegs(int maxRegs) {
  if (maxRegs > kMaxAllocatable) return kMaxAllocatable;
  if (maxRegs < 1) return 1;
  return maxRegs;
}

bool isJump(Op op) { return op == Op::JMP || op == Op::JT || op == Op::JF; }

// What one original instruction needs from the spill rewriter: the distinct
// spilled vregs it reads (in operand order, at most kMaxScratch of them) and
// the spilled vreg it writes, if any.
struct SpillPlan {
  int useVreg[kMaxScratch] = {-1, -1};
  int numUses = 0;
  int defVreg = -1;

  int inserted() const { return numUses + (defVreg >= 0 ? 1 : 0); }

  // Scratch register holding the reloaded value of `v`, or -1 if `v` is not a
  // spilled use of this instruction.
  int scratchFor(int v) const {
    for (int i = 0; i < numUses; ++i)
      if (useVreg[i] == v) return kScratch0 + i;
    return -1;
  }
};

SpillPlan planFor(const VInstr& in, const std::vector<int>& slotOf) {
  const OpInfo& info = opInfo(in.op);
  const Role roles[3] = {info.a, info.b, info.c};
  const int ops[3] = {in.a, in.b, in.c};

  SpillPlan p;
  for (int k = 0; k < 3; ++k) {
    if (roles[k] != Role::U) continue;
    int v = ops[k];
    if (v < 0 || (size_t)v >= slotOf.size() || slotOf[(size_t)v] < 0) continue;
    // The same spilled vreg read twice by one instruction is reloaded once.
    if (p.scratchFor(v) >= 0) continue;
    if (p.numUses >= kMaxScratch) throw std::logic_error("too many spilled uses");
    p.useVreg[p.numUses++] = v;
  }
  for (int k = 0; k < 3; ++k) {
    if (roles[k] != Role::D) continue;
    int v = ops[k];
    if (v < 0 || (size_t)v >= slotOf.size() || slotOf[(size_t)v] < 0) continue;
    // Every opcode in Opcodes.def has at most one D role, so this cannot fire
    // today. Refuse rather than last-write-wins: a future two-destination
    // opcode would otherwise silently drop one store and miscompile, and both
    // destinations cannot share r6 anyway.
    if (p.defVreg >= 0) throw std::logic_error("multiple spilled defs");
    p.defVreg = v;
  }
  return p;
}

}  // namespace

AllocResult allocate(const IRFunc& f, int maxRegs) {
  const int regs = clampRegs(maxRegs);
  static_assert(kMaxAllocatable < kPhysRegs, "spill scratch registers must exist");
  static_assert(kMaxScratch >= 2, "two scratch registers are required");

  std::vector<Interval> intervals = computeLiveness(f);

  // Order of scan: increasing start, vreg as the tie-break so the result is
  // deterministic regardless of the sort implementation.
  std::vector<int> order;
  order.reserve(intervals.size());
  for (size_t v = 0; v < intervals.size(); ++v) {
    if (intervals[v].start != kNoRange) order.push_back((int)v);
  }
  std::sort(order.begin(), order.end(), [&](int x, int y) {
    if (intervals[(size_t)x].start != intervals[(size_t)y].start)
      return intervals[(size_t)x].start < intervals[(size_t)y].start;
    return x < y;
  });

  std::vector<int> assign(intervals.size(), -1);   // physical register, or -1
  std::vector<int> slotOf(intervals.size(), -1);   // frame slot if spilled
  std::vector<int> active;  // vregs, kept sorted by increasing interval end
  std::vector<bool> inUse((size_t)regs, false);
  int spillCount = 0;

  // Spill slots are strictly APPENDED to the frame. The VM copies call
  // arguments into slots 0..arity-1 and codegen pins arrays after them, so
  // renumbering any existing slot would silently corrupt parameters or arrays.
  auto nextSpillSlot = [&]() { return f.numSlots + spillCount++; };

  auto insertActive = [&](int v) {
    auto pos = std::lower_bound(active.begin(), active.end(), v, [&](int a, int b) {
      return intervals[(size_t)a].end < intervals[(size_t)b].end;
    });
    active.insert(pos, v);
  };

  for (int v : order) {
    const Interval& cur = intervals[(size_t)v];

    // Expire: anything whose last use is strictly before this def is dead and
    // its register goes back in the pool. `<` and not `<=` because an interval
    // ending exactly at cur.start is still being read by that instruction.
    size_t keep = 0;
    for (size_t k = 0; k < active.size(); ++k) {
      int a = active[k];
      if (intervals[(size_t)a].end < cur.start) {
        inUse[(size_t)assign[(size_t)a]] = false;
      } else {
        active[keep++] = a;
      }
    }
    active.resize(keep);

    if ((int)active.size() >= regs) {
      // Poletto's heuristic: the interval that ends FURTHEST away is the one
      // that would otherwise hold a register the longest while contributing
      // the least, so it is the one that goes to memory. `active` is sorted by
      // increasing end, so the candidate is its last element.
      int victim = active.back();
      if (intervals[(size_t)victim].end > cur.end) {
        // The incumbent outlives the newcomer: evict it and hand over its
        // register. The register is *transferred*, not released, so inUse
        // stays set.
        assign[(size_t)v] = assign[(size_t)victim];
        assign[(size_t)victim] = -1;
        slotOf[(size_t)victim] = nextSpillSlot();
        active.pop_back();
        insertActive(v);
      } else {
        // The newcomer dies first (or at the same point): spilling it costs
        // fewer reloads than evicting a longer-lived incumbent.
        slotOf[(size_t)v] = nextSpillSlot();
      }
      continue;
    }

    int chosen = -1;
    for (int r = 0; r < regs; ++r) {
      if (!inUse[(size_t)r]) { chosen = r; break; }
    }
    // Unreachable: active.size() < regs guarantees a free register, and regs is
    // clamped to kMaxAllocatable so the scratch pair is never handed out.
    if (chosen < 0 || chosen >= kMaxAllocatable) throw std::logic_error("no free register");
    inUse[(size_t)chosen] = true;
    assign[(size_t)v] = chosen;
    insertActive(v);
  }

  AllocResult out;
  // Codegen already caps numSlots at 65535; appending spill slots is the one
  // place that can push a frame past it, so refuse rather than let frameSize
  // wrap and turn every spill into a silent out-of-bounds slot access.
  const long long frame = (long long)f.numSlots + spillCount;
  if (frame > 0xFFFF) throw std::logic_error("frame overflow: too many spill slots");
  out.frameSize = (uint16_t)frame;

  // --- Rewrite ------------------------------------------------------------
  //
  // Pass 1: how many instructions does each original instruction expand into,
  // and therefore where does each original instruction land? newIndex[i] is the
  // first slot of instruction i's *block* — its reloads, then the instruction,
  // then its spill store. A jump to i must land on the reloads, not on the
  // instruction itself, otherwise the target would read stale scratch
  // registers; newIndex[i] gives exactly that. newIndex has one extra entry so
  // that a target of code.size() (one past the end) still maps.
  const size_t n = f.code.size();
  std::vector<SpillPlan> plans;
  plans.reserve(n);
  std::vector<uint32_t> newIndex(n + 1, 0);
  uint32_t pos = 0;
  for (size_t i = 0; i < n; ++i) {
    plans.push_back(planFor(f.code[i], slotOf));
    newIndex[i] = pos;
    pos += 1u + (uint32_t)plans[i].inserted();
  }
  newIndex[n] = pos;

  // Pass 2: emit. Every operand whose role is not N is a vreg; it becomes
  // either its allocated physical register or a scratch register.
  out.code.reserve(pos);
  for (size_t i = 0; i < n; ++i) {
    const VInstr& in = f.code[i];
    const OpInfo& info = opInfo(in.op);
    const SpillPlan& p = plans[i];

    for (int k = 0; k < p.numUses; ++k) {
      Instr ld;
      ld.op = Op::LOADSLOT;
      ld.a = (uint8_t)(kScratch0 + k);
      ld.imm = slotOf[(size_t)p.useVreg[k]];
      out.code.push_back(ld);
    }

    auto phys = [&](Role role, int vreg) -> uint8_t {
      if (role == Role::N) return 0;  // unused field; the VM never reads it
      if (vreg < 0 || (size_t)vreg >= assign.size()) throw std::logic_error("vreg out of range");
      if (role == Role::U) {
        int s = p.scratchFor(vreg);
        if (s >= 0) return (uint8_t)s;
      } else if (slotOf[(size_t)vreg] >= 0) {
        // A spilled destination is written into the first scratch register and
        // stored below. Reusing r6 even when it currently holds a reloaded
        // source is safe: the VM reads all source registers before assigning
        // the destination, so `ADD r6, r6, r7` computes the sum of the two
        // reloaded values and only then overwrites r6.
        return (uint8_t)kScratch0;
      }
      int r = assign[(size_t)vreg];
      if (r < 0) throw std::logic_error("unallocated vreg");
      return (uint8_t)r;
    };

    Instr o;
    o.op = in.op;
    o.a = phys(info.a, in.a);
    o.b = phys(info.b, in.b);
    o.c = phys(info.c, in.c);
    // Jump immediates are function-local ORIGINAL instruction indices; the
    // insertions above shifted every one of them, so remap through newIndex.
    // All other immediates (constants, slot indices, callee indices, packed
    // array bases) are index-independent and pass through untouched.
    if (isJump(in.op)) {
      int32_t target = in.imm;
      if (target < 0 || (size_t)target > n) throw std::logic_error("jump target out of range");
      o.imm = (int32_t)newIndex[(size_t)target];
    } else {
      o.imm = in.imm;
    }
    out.code.push_back(o);

    if (p.defVreg >= 0) {
      Instr st;
      st.op = Op::STORESLOT;
      st.a = (uint8_t)kScratch0;
      st.imm = slotOf[(size_t)p.defVreg];
      out.code.push_back(st);
    }
  }

  // Sanity: the emitted length must match what the jump table was built from,
  // or every remapped target is off.
  if (out.code.size() != pos) throw std::logic_error("rewrite length mismatch");

  std::string dump;
  for (size_t v = 0; v < intervals.size(); ++v) {
    const Interval& r = intervals[v];
    if (r.start == kNoRange) continue;
    dump += "%" + std::to_string(r.vreg) + ": [" + std::to_string(r.start) + "," +
            std::to_string(r.end) + "] -> ";
    // Spilled entries name the ABSOLUTE frame slot the spill code references,
    // not the 0-based spill ordinal, so the dump lines up with the LOADSLOT /
    // STORESLOT immediates in the emitted code.
    if (slotOf[v] >= 0) dump += "spill s" + std::to_string(slotOf[v]) + "\n";
    else dump += "r" + std::to_string(assign[v]) + "\n";
  }
  out.dump = std::move(dump);
  return out;
}

Module lower(const IRProgram& p, int maxRegs) {
  Module m;
  m.entry = p.entry;
  m.consts = p.consts;
  m.funcs.reserve(p.funcs.size());

  for (const IRFunc& f : p.funcs) {
    AllocResult r = allocate(f, maxRegs);
    FuncInfo fi;
    fi.name = f.name;
    fi.arity = f.arity;
    fi.frameSize = r.frameSize;
    fi.codeOffset = (uint32_t)m.code.size();
    fi.codeLen = (uint32_t)r.code.size();
    // NOTE: jump immediates are *function-local* absolute instruction indices.
    // The VM fetches mod.code[funcs[funcIdx].codeOffset + pc] and JMP/JT/JF set
    // pc = imm directly, so the flattening offset is applied exactly once, by
    // the fetch. Rebasing imm by codeOffset here would double-count it and
    // break every branch in every function but the first. allocate() has
    // already remapped them for the spill-code insertions; copy verbatim.
    m.code.insert(m.code.end(), r.code.begin(), r.code.end());
    m.funcs.push_back(std::move(fi));
  }
  return m;
}

}  // namespace groot
