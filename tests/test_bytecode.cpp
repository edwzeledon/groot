#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstdint>
#include "bytecode/Bytecode.h"
using namespace groot;

TEST_CASE("serialize → load round-trips exactly") {
  Module m; m.entry = 1;
  m.consts = {INT64_MAX, -42};
  m.funcs = {{"fib", 1, 3, 0, 2}, {"main", 0, 0, 2, 1}};
  m.code = {{Op::LOADI, 0, 0, 0, 7}, {Op::RET, 0}, {Op::HALT}};
  auto bytes = serialize(m);
  REQUIRE(bytes[0] == 'G'); REQUIRE(bytes[3] == 'T');
  Module m2 = loadModule(bytes);
  REQUIRE(serialize(m2) == bytes);            // byte-identical re-serialize
  REQUIRE(m2.funcs[0].name == "fib");
  REQUIRE(m2.consts[0] == INT64_MAX);
}
TEST_CASE("loader rejects corruption") {
  Module m; m.funcs = {{"main", 0, 0, 0, 1}}; m.code = {{Op::HALT}};
  auto good = serialize(m);
  auto bad = good; bad[0] = 'X';
  REQUIRE_THROWS_WITH(loadModule(bad), Catch::Matchers::ContainsSubstring("magic"));
  bad = good; bad[4] = 99;                     // version
  REQUIRE_THROWS_AS(loadModule(bad), LoadError);
  bad = good; bad.pop_back();                  // truncated
  REQUIRE_THROWS_AS(loadModule(bad), LoadError);
  bad = good; bad[bad.size() - 8] = 255;       // bad opcode byte
  REQUIRE_THROWS_AS(loadModule(bad), LoadError);
}
TEST_CASE("opInfo table matches enum") {
  REQUIRE(std::string(opInfo(Op::ADD).name) == "ADD");
  REQUIRE(opInfo(Op::ADD).a == Role::D);
  REQUIRE(opInfo(Op::JT).a == Role::U);
}

// Additional edge-case coverage beyond the brief's verbatim tests: the task's
// validation list requires distinct LoadError messages for trailing bytes,
// out-of-bounds function code ranges, and an out-of-range entry index — none
// of which the corruption test above happens to exercise.
TEST_CASE("loader rejects trailing bytes") {
  Module m; m.funcs = {{"main", 0, 0, 0, 1}}; m.code = {{Op::HALT}};
  auto bytes = serialize(m);
  bytes.push_back(0);
  REQUIRE_THROWS_WITH(loadModule(bytes), Catch::Matchers::ContainsSubstring("trailing"));
}

TEST_CASE("loader rejects out-of-bounds function code range") {
  Module m; m.funcs = {{"main", 0, 0, 0, 5}}; m.code = {{Op::HALT}};  // codeLen 5 > 1 instr
  auto bytes = serialize(m);
  REQUIRE_THROWS_AS(loadModule(bytes), LoadError);
}

TEST_CASE("loader rejects entry index out of range") {
  Module m; m.entry = 3; m.funcs = {{"main", 0, 0, 0, 1}}; m.code = {{Op::HALT}};
  auto bytes = serialize(m);
  REQUIRE_THROWS_AS(loadModule(bytes), LoadError);
}

TEST_CASE("loader rejects a file exactly one byte short") {
  Module m; m.funcs = {{"main", 0, 0, 0, 1}}; m.code = {{Op::HALT}};
  auto bytes = serialize(m);
  bytes.resize(bytes.size() - 1);
  REQUIRE_THROWS_WITH(loadModule(bytes), Catch::Matchers::ContainsSubstring("truncated"));
}
