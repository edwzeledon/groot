#include "driver/Driver.h"

#include <sstream>

#include "ast/Ast.h"
#include "codegen/CodeGen.h"
#include "codegen/Ir.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "regalloc/RegAlloc.h"
#include "sema/Sema.h"
#include "vm/Machine.h"

namespace groot {

namespace {

// Shared front half of the pipeline: source -> tokens -> AST -> sema. Every
// entry point below (compile, and the three dump* diagnostics) needs exactly
// this, so it is hoisted out rather than repeated four times.
Program parseAndAnalyze(const std::string& source) {
  auto tokens = Lexer(source).tokenize();
  auto program = parseProgram(std::move(tokens));
  analyze(program);
  return program;
}

}  // namespace

Module compile(const std::string& source, const CompileOptions& opts) {
  Program program = parseAndAnalyze(source);
  IRProgram ir = genIR(program);
  return lower(ir, opts.maxRegs);
}

std::string dumpAst(const std::string& source) {
  Program program = parseAndAnalyze(source);
  return printAst(program);
}

std::string dumpIr(const std::string& source) {
  Program program = parseAndAnalyze(source);
  return printIR(genIR(program));
}

std::string dumpRegs(const std::string& source, int maxRegs) {
  Program program = parseAndAnalyze(source);
  IRProgram ir = genIR(program);
  std::string out;
  for (const IRFunc& f : ir.funcs) {
    out += "fn " + f.name + ":\n";
    out += allocate(f, maxRegs).dump;
  }
  return out;
}

ExecResult compileAndRun(const std::string& source, const CompileOptions& opts) {
  // The round-trip through serialize()/loadModule() is mandatory, not an
  // optimization to skip in tests: proving the binary bytecode format works
  // end to end is the entire point of this project.
  Module compiled = compile(source, opts);
  std::vector<uint8_t> bytes = serialize(compiled);
  Module loaded = loadModule(bytes);

  std::ostringstream out;
  Machine vm(loaded, out);
  RunResult run = vm.run();

  ExecResult result;
  result.output = out.str();
  if (run.fault != Fault::None) {
    result.exitCode = 1;
    result.errText = "rocket: fatal fault " + std::string(faultName(run.fault)) +
                      " in " + run.faultFunc + " at instruction " +
                      std::to_string(run.faultPc);
  } else {
    result.exitCode = 0;
  }
  return result;
}

}  // namespace groot
