#pragma once
#include <string>
#include "bytecode/Bytecode.h"
namespace groot {
struct CompileOptions { int maxRegs = 6; };
Module compile(const std::string& source, const CompileOptions& opts = {});  // throws CompileError
std::string dumpAst(const std::string& source);
std::string dumpIr(const std::string& source);
std::string dumpRegs(const std::string& source, int maxRegs = 6);
// convenience for tests: compile + serialize + load + run, capture stdout
struct ExecResult { int exitCode; std::string output; std::string errText; };
ExecResult compileAndRun(const std::string& source, const CompileOptions& opts = {});
}
