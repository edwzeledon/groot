#include "regalloc/RegAlloc.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace groot {

namespace {

constexpr int kNoRange = -1;

// The VM gives every frame 8 registers. r6/r7 are reserved as scratch for the
// spill code Task 12 will insert, so the allocator may never hand them out no
// matter what the caller passes for maxRegs.
constexpr int kPhysRegs = 8;
constexpr int kMaxAllocatable = 6;

int clampRegs(int maxRegs) {
  if (maxRegs > kMaxAllocatable) return kMaxAllocatable;
  if (maxRegs < 1) return 1;
  return maxRegs;
}

}  // namespace

AllocResult allocate(const IRFunc& f, int maxRegs) {
  const int regs = clampRegs(maxRegs);
  static_assert(kMaxAllocatable < kPhysRegs, "spill scratch registers must exist");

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

  std::vector<int> assign(intervals.size(), -1);
  std::vector<int> active;  // vregs, kept sorted by increasing interval end
  std::vector<bool> inUse((size_t)regs, false);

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
      // Task 12 replaces this with spill-at-furthest-use.
      throw std::logic_error("spill required");
    }

    int chosen = -1;
    for (int r = 0; r < regs; ++r) {
      if (!inUse[(size_t)r]) { chosen = r; break; }
    }
    if (chosen < 0 || chosen >= kMaxAllocatable) throw std::logic_error("spill required");
    inUse[(size_t)chosen] = true;
    assign[(size_t)v] = chosen;

    // Insert into `active` keeping it ordered by end.
    auto pos = std::lower_bound(active.begin(), active.end(), v, [&](int a, int b) {
      return intervals[(size_t)a].end < intervals[(size_t)b].end;
    });
    active.insert(pos, v);
  }

  AllocResult out;
  out.frameSize = (uint16_t)f.numSlots;  // no spill slots yet

  // Rewrite: every operand whose role is not N is a vreg and gets replaced by
  // its physical register. Immediates are copied through untouched — jump
  // targets are function-local instruction indices and stay valid.
  out.code.reserve(f.code.size());
  for (const VInstr& in : f.code) {
    const OpInfo& info = opInfo(in.op);
    auto phys = [&](Role role, int vreg) -> uint8_t {
      if (role == Role::N) return 0;  // unused field; the VM never reads it
      int p = assign[(size_t)vreg];
      if (p < 0) throw std::logic_error("unallocated vreg");
      return (uint8_t)p;
    };
    Instr o;
    o.op = in.op;
    o.a = phys(info.a, in.a);
    o.b = phys(info.b, in.b);
    o.c = phys(info.c, in.c);
    o.imm = in.imm;
    out.code.push_back(o);
  }

  std::string dump;
  for (size_t v = 0; v < intervals.size(); ++v) {
    const Interval& r = intervals[v];
    if (r.start == kNoRange) continue;
    dump += "%" + std::to_string(r.vreg) + ": [" + std::to_string(r.start) + "," +
            std::to_string(r.end) + "] -> r" + std::to_string(assign[v]) + "\n";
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
    // break every branch in every function but the first. Copy verbatim.
    m.code.insert(m.code.end(), r.code.begin(), r.code.end());
    m.funcs.push_back(std::move(fi));
  }
  return m;
}

}  // namespace groot
