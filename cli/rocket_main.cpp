#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "bytecode/Bytecode.h"
#include "vm/Machine.h"
#include "version.h"

namespace {
void printUsage() { std::fprintf(stderr, "usage: rocket file.twig\n"); }
}  // namespace

int main(int argc, char** argv) {
  std::string path;
  bool sawPositional = false;

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--version") {
      std::printf("rocket %s\n", groot::version());
      return 0;
    } else if (!arg.empty() && arg[0] == '-') {
      std::fprintf(stderr, "rocket: unknown option '%s'\n", arg.c_str());
      printUsage();
      return 2;
    } else if (sawPositional) {
      std::fprintf(stderr, "rocket: unexpected argument '%s'\n", arg.c_str());
      printUsage();
      return 2;
    } else {
      path = arg;
      sawPositional = true;
    }
  }

  if (path.empty()) {
    printUsage();
    return 2;
  }

  std::ifstream in(path, std::ios::binary);
  if (!in) {
    std::fprintf(stderr, "rocket: cannot open file %s\n", path.c_str());
    return 2;
  }
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());

  try {
    groot::Module module = groot::loadModule(bytes);
    groot::Machine vm(module, std::cout);
    groot::RunResult result = vm.run();

    if (result.fault != groot::Fault::None) {
      std::fprintf(stderr, "rocket: fatal fault %s in %s at instruction %u\n",
                   groot::faultName(result.fault), result.faultFunc.c_str(),
                   static_cast<unsigned>(result.faultPc));
      return 1;
    }
    return 0;
  } catch (const groot::LoadError& e) {
    std::fprintf(stderr, "rocket: %s\n", e.what());
    return 2;
  }
}
