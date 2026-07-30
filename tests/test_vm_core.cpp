#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <sstream>
#include <utility>
#include "bytecode/Bytecode.h"
#include "vm/Machine.h"
using namespace groot;

static std::pair<RunResult, std::string> runCode(std::vector<Instr> code,
                                                 uint16_t frameSize = 0,
                                                 std::vector<int64_t> consts = {}) {
  Module m; m.consts = std::move(consts);
  m.funcs = {{"main", 0, frameSize, 0, (uint32_t)code.size()}};
  m.code = std::move(code);
  std::ostringstream out;
  Machine vm(m, out);
  return {vm.run(), out.str()};
}
TEST_CASE("arithmetic and print") {
  auto [r, out] = runCode({
    {Op::LOADI, 0, 0, 0, 6}, {Op::LOADI, 1, 0, 0, 7},
    {Op::MUL, 2, 0, 1, 0}, {Op::PRINTI, 2}, {Op::HALT}});
  REQUIRE(r.fault == Fault::None);
  REQUIRE(out == "42\n");
}
TEST_CASE("comparisons write bools; JF skips") {
  auto [r, out] = runCode({
    {Op::LOADI, 0, 0, 0, 3}, {Op::LOADI, 1, 0, 0, 5},
    {Op::CMPLT, 2, 0, 1, 0},                 // r2 = 1
    {Op::JF, 2, 0, 0, 6},                    // not taken
    {Op::PRINTB, 2}, {Op::JMP, 0, 0, 0, 7},
    {Op::PRINTI, 0},                          // skipped
    {Op::HALT}});
  REQUIRE(out == "true\n");
}
TEST_CASE("LOADK pulls 64-bit constant") {
  auto [r, out] = runCode({{Op::LOADK, 0, 0, 0, 0}, {Op::PRINTI, 0}, {Op::HALT}},
                          0, {INT64_MAX});
  REQUIRE(out == std::to_string(INT64_MAX) + "\n");
}
TEST_CASE("array store/load via LOADIDX/STOREIDX with bounds check") {
  // frame: slots[0..9] array at base 0, length 10 → imm = 0 | (10 << 16)
  int32_t packed = (int32_t)(0u | (10u << 16));
  auto [r, out] = runCode({
    {Op::LOADI, 0, 0, 0, 4},                  // index
    {Op::LOADI, 1, 0, 0, 99},                 // value
    {Op::STOREIDX, 1, 0, 0, packed},
    {Op::LOADIDX, 2, 0, 0, packed}, {Op::PRINTI, 2}, {Op::HALT}}, 10);
  REQUIRE(out == "99\n");
}
TEST_CASE("out-of-bounds index is a fatal fault with location") {
  int32_t packed = (int32_t)(0u | (10u << 16));
  auto [r, out] = runCode({{Op::LOADI, 0, 0, 0, 10},
                           {Op::STOREIDX, 0, 0, 0, packed}, {Op::HALT}}, 10);
  REQUIRE(r.fault == Fault::OutOfBounds);
  REQUIRE(r.faultFunc == "main");
  REQUIRE(r.faultPc == 1);
}
TEST_CASE("out-of-range jump target lands on the implicit-return path") {
  // Decision, pinned here: the loader does NOT validate jump targets (see
  // README). So an out-of-range JMP is only caught, if at all, at run time —
  // and the fetch loop's handling of `pc >= codeLen` (falling off the end of
  // the function) is exactly the implicit-return path used for functions
  // that run out of code without an explicit RET/RETV. A JMP to 9999 in a
  // 1-instruction function must land there too: the run ends cleanly with no
  // fault and no output, and — this is the part worth pinning — it must not
  // hang, since a naive implementation could loop forever refetching an
  // out-of-range pc.
  auto [r, out] = runCode({{Op::JMP, 0, 0, 0, 9999}});
  REQUIRE(r.fault == Fault::None);
  REQUIRE(out == "");
}
TEST_CASE("div by zero fatal; overflow non-fatal wraps and continues") {
  auto [r1, o1] = runCode({{Op::LOADI,0,0,0,1},{Op::LOADI,1,0,0,0},
                           {Op::DIV,2,0,1,0},{Op::HALT}});
  REQUIRE(r1.fault == Fault::DivByZero);
  auto [r2, o2] = runCode({{Op::LOADK,0,0,0,0},{Op::LOADI,1,0,0,1},
                           {Op::ADD,2,0,1,0},{Op::PRINTI,2},{Op::HALT}},
                          0, {INT64_MAX});
  REQUIRE(r2.fault == Fault::None);
  REQUIRE(r2.overflow == true);
  REQUIRE(o2 == std::to_string(INT64_MIN) + "\n");   // wrapped
}
