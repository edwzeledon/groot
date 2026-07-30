#pragma once
#include "codegen/Ir.h"
namespace groot {
struct Interval { int vreg; int start; int end; };
std::vector<Interval> computeLiveness(const IRFunc& f);
struct AllocResult {
  std::vector<Instr> code;      // physical registers, spill code inserted
  uint16_t frameSize;           // f.numSlots + spill slots used
  // "%3: [2,9] -> r1" lines + "%7: [4,12] -> spill s2", where sN is the
  // ABSOLUTE frame slot (numSlots + spill ordinal), not the spill ordinal, so
  // it matches the LOADSLOT/STORESLOT immediates in `code`.
  std::string dump;
};
AllocResult allocate(const IRFunc& f, int maxRegs = 6);  // maxRegs = allocatable (r0..r{maxRegs-1})
Module lower(const IRProgram& p, int maxRegs = 6);       // allocate every func, fix code offsets
}
