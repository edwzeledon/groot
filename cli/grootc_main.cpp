#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "bytecode/Bytecode.h"
#include "common/CompileError.h"
#include "driver/Driver.h"
#include "version.h"

namespace {

// Reads the whole file into a string. Returns false (leaving `out` empty) if
// the file could not be opened.
bool readFile(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
}

// Default output path: input path with its extension replaced by ".twig".
// Only an extension after the *last* path separator counts, so
// "a.b/file" (no extension) becomes "a.b/file.twig", not "a.twig/file".
std::string defaultOutputPath(const std::string& input) {
  size_t dot = input.find_last_of('.');
  size_t slash = input.find_last_of("/\\");
  if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
    return input.substr(0, dot) + ".twig";
  }
  return input + ".twig";
}

void printUsage() {
  std::fprintf(stderr,
               "usage: grootc [--ast|--ir|--regs] [--max-regs N] [-o out.twig] file.groot\n");
}

}  // namespace

int main(int argc, char** argv) {
  bool showAst = false, showIr = false, showRegs = false;
  int maxRegs = 6;
  std::string outPath;
  std::string inputPath;
  bool sawPositional = false;

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--version") {
      std::printf("grootc %s\n", groot::version());
      return 0;
    } else if (arg == "--ast") {
      showAst = true;
    } else if (arg == "--ir") {
      showIr = true;
    } else if (arg == "--regs") {
      showRegs = true;
    } else if (arg == "--max-regs") {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "grootc: --max-regs requires an argument\n");
        return 1;
      }
      maxRegs = std::atoi(argv[++i]);
    } else if (arg == "-o") {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "grootc: -o requires an argument\n");
        return 1;
      }
      outPath = argv[++i];
    } else if (!arg.empty() && arg[0] == '-') {
      std::fprintf(stderr, "grootc: unknown option '%s'\n", arg.c_str());
      printUsage();
      return 1;
    } else if (sawPositional) {
      std::fprintf(stderr, "grootc: unexpected argument '%s'\n", arg.c_str());
      printUsage();
      return 1;
    } else {
      inputPath = arg;
      sawPositional = true;
    }
  }

  if (inputPath.empty()) {
    printUsage();
    return 1;
  }

  std::string source;
  if (!readFile(inputPath, source)) {
    std::fprintf(stderr, "%s: cannot open file\n", inputPath.c_str());
    return 1;
  }

  try {
    if (showAst) {
      std::cout << groot::dumpAst(source);
      return 0;
    }
    if (showIr) {
      std::cout << groot::dumpIr(source);
      return 0;
    }
    if (showRegs) {
      std::cout << groot::dumpRegs(source, maxRegs);
      return 0;
    }

    groot::CompileOptions opts;
    opts.maxRegs = maxRegs;
    groot::Module module = groot::compile(source, opts);
    std::vector<uint8_t> bytes = groot::serialize(module);

    if (outPath.empty()) outPath = defaultOutputPath(inputPath);
    std::ofstream out(outPath, std::ios::binary);
    if (!out) {
      std::fprintf(stderr, "grootc: cannot write '%s'\n", outPath.c_str());
      return 1;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out) {
      std::fprintf(stderr, "grootc: cannot write '%s'\n", outPath.c_str());
      return 1;
    }
  } catch (const groot::CompileError& e) {
    // CompileError::what() is "<line>:<col>: <message>"; strip that prefix
    // back off so we can rebuild it with the file name in front, per the
    // required "<file>:<line>:<col>: <message>" format.
    std::string prefix =
        std::to_string(e.line) + ":" + std::to_string(e.col) + ": ";
    std::string what = e.what();
    std::string message =
        what.size() >= prefix.size() ? what.substr(prefix.size()) : what;
    std::fprintf(stderr, "%s:%d:%d: %s\n", inputPath.c_str(), e.line, e.col,
                 message.c_str());
    return 1;
  }

  return 0;
}
