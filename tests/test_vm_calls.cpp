#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <sstream>
#include "bytecode/Bytecode.h"
#include "vm/Machine.h"
using namespace groot;

TEST_CASE("call passes args into slots and returns value into dst reg") {
  // add(a,b): loads params from slots 0,1 → returns a+b. main: prints add(2,3).
  Module m;
  m.funcs = {{"add", 2, 2, 0, 4}, {"main", 0, 0, 4, 6}};
  m.entry = 1;
  m.code = {
    /*add*/  {Op::LOADSLOT,0,0,0,0},{Op::LOADSLOT,1,0,0,1},
             {Op::ADD,2,0,1,0},{Op::RET,2},
    /*main*/ {Op::LOADI,0,0,0,2},{Op::LOADI,1,0,0,3},
             {Op::PUSHARG,0},{Op::PUSHARG,1},
             {Op::CALL,3,0,0,0},{Op::PRINTI,3}};
  std::ostringstream out; Machine vm(m, out);
  auto r = vm.run();
  REQUIRE(r.fault == Fault::None);
  REQUIRE(out.str() == "5\n");
}
TEST_CASE("recursion: factorial(10) via hand-assembled bytecode") {
  // fact(n): n<=1 ? 1 : n*fact(n-1)
  Module m;
  m.funcs = {{"fact", 1, 1, 0, 10}, {"main", 0, 0, 10, 4}};
  m.entry = 1;
  m.code = {
    {Op::LOADSLOT,0,0,0,0},          // r0 = n
    {Op::LOADI,1,0,0,1},             // r1 = 1
    {Op::CMPLE,2,0,1,0},             // r2 = n <= 1
    {Op::JF,2,0,0,5},
    {Op::RET,1},                     // return 1
    {Op::SUB,3,0,1,0},               // r3 = n - 1
    {Op::PUSHARG,3},
    {Op::CALL,4,0,0,0},              // r4 = fact(n-1)
    {Op::MUL,5,0,4,0},               // r5 = n * r4
    {Op::RET,5},
    /*main*/
    {Op::LOADI,0,0,0,10},{Op::PUSHARG,0},{Op::CALL,1,0,0,0},{Op::PRINTI,1}};
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "3628800\n");
}
TEST_CASE("registers are per-frame: callee cannot clobber caller") {
  // main sets r0=77, calls a function that sets its own r0=1, then prints r0.
  Module m;
  m.funcs = {{"noise", 0, 0, 0, 2}, {"main", 0, 0, 2, 4}};
  m.entry = 1;
  m.code = {{Op::LOADI,0,0,0,1},{Op::RETV},
            {Op::LOADI,0,0,0,77},{Op::CALL,1,0,0,0},{Op::PRINTI,0},{Op::HALT}};
  std::ostringstream out; Machine vm(m, out);
  REQUIRE(vm.run().fault == Fault::None);
  REQUIRE(out.str() == "77\n");
}
TEST_CASE("call depth cap is a fatal fault") {
  Module m;                                     // loop(): loop()
  m.funcs = {{"loop", 0, 0, 0, 2}, {"main", 0, 0, 2, 2}};
  m.entry = 1;
  m.code = {{Op::CALL,0,0,0,0},{Op::RETV},{Op::CALL,0,0,0,0},{Op::RETV}};
  std::ostringstream out; Machine vm(m, out, /*maxDepth=*/50);
  auto r = vm.run();
  REQUIRE(r.fault == Fault::CallDepth);
  REQUIRE(r.faultFunc == "loop");
}
