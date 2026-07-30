#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/wait.h>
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

// grootc must fail loudly (nonzero exit, message on stderr) rather than
// silently exit 0 having written nothing, when the requested output path
// can't be opened for writing. This can only be exercised by actually
// running the compiled grootc binary, since the unwritable-output-path
// handling lives in cli/grootc_main.cpp, not in Driver.
TEST_CASE("grootc fails loudly when it cannot write the output file") {
  std::string fibPath = std::string(GROOT_TEST_DIR) + "/../examples/fib.groot";
  std::string cmd = std::string(GROOT_GROOTC_PATH) + " " + fibPath +
                     " -o /nonexistent-dir-xyz/out.twig 2>&1";
  FILE* pipe = popen(cmd.c_str(), "r");
  REQUIRE(pipe != nullptr);
  std::string output;
  char buf[256];
  while (fgets(buf, sizeof(buf), pipe)) output += buf;
  int status = pclose(pipe);
  INFO("combined stdout+stderr: " << output);
  REQUIRE(WIFEXITED(status));
  REQUIRE(WEXITSTATUS(status) == 1);
  REQUIRE(output.find("cannot write") != std::string::npos);
}
