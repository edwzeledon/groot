#pragma once
#include <stdexcept>
#include <string>
namespace groot {
struct CompileError : std::runtime_error {
  int line, col;
  CompileError(int line, int col, const std::string& msg)
    : std::runtime_error(std::to_string(line) + ":" + std::to_string(col) + ": " + msg),
      line(line), col(col) {}
};
}
