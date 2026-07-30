#pragma once
#include "codegen/Ir.h"
namespace groot {
IRProgram genIR(const Program& p);   // p must have been through analyze()
}
