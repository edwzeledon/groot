#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>
#include <string>
#include "driver/Driver.h"
using namespace groot;

namespace {
std::string readFile(const std::string& rel) {
  std::string path = std::string(GROOT_TEST_DIR) + "/../examples/" + rel;
  std::ifstream in(path);
  INFO("example file: " << path);
  REQUIRE(in.good());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}
}  // namespace

TEST_CASE("fib.groot end to end") {
  auto r = compileAndRun(readFile("fib.groot"));
  REQUIRE(r.exitCode == 0);
  REQUIRE(r.output == "49\n55\n");
}
TEST_CASE("factorial end to end") {
  REQUIRE(compileAndRun(readFile("factorial.groot")).output == "3628800\n");
}
TEST_CASE("short-circuit never evaluates the faulting side") {
  auto r = compileAndRun(readFile("shortcircuit.groot"));
  REQUIRE(r.exitCode == 0);
  REQUIRE(r.output == "false\ntrue\n");
}
TEST_CASE("spill stress at --max-regs 3 matches default output") {
  auto src = readFile("spill_stress.groot");
  auto a = compileAndRun(src);
  auto b = compileAndRun(src, {.maxRegs = 3});
  REQUIRE(a.exitCode == 0);
  REQUIRE(a.output == b.output);
}
TEST_CASE("array out of bounds is a fatal fault end to end") {
  auto r = compileAndRun("fn main() { int a[3]; a[3] = 1; }");
  REQUIRE(r.exitCode == 1);
  REQUIRE(r.errText.find("OutOfBounds") != std::string::npos);
  REQUIRE(r.errText.find("main") != std::string::npos);
}
TEST_CASE("overflow is non-fatal end to end") {
  auto r = compileAndRun(
    "fn main() { int x = 9223372036854775807; print(x + 1); print(2); }");
  REQUIRE(r.exitCode == 0);
  REQUIRE(r.output == "-9223372036854775808\n2\n");   // wrapped, then continued
}
TEST_CASE("deep recursion hits depth cap as fatal fault") {
  auto r = compileAndRun(
    "fn f(int n) -> int { return f(n + 1); } fn main() { print(f(0)); }");
  REQUIRE(r.exitCode == 1);
  REQUIRE(r.errText.find("CallDepth") != std::string::npos);
}
