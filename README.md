# Groot — Hand-Written Compiler + VM Toolchain

**Groot** is a complete, from-scratch compiler and virtual machine for a small systems language. The language is named after the Marvel character because the AST is literally a tree, and every program is Groot saying *"I am Groot"* and meaning something different. The VM is named **Rocket** because Rocket is the only one who understands Groot's meaning.

The pipeline takes `.groot` source code, compiles it to real binary bytecode (`.twig` — the smallest piece of the tree), and runs it on a virtual machine with a call stack, proper recursion support, and a sophisticated fault model.

## Pipeline

```
fib.groot ──▶ grootc ──▶ fib.twig ──▶ rocket ──▶ output
  source     compiler    bytecode      VM      results
```

## Quick Start

### Build
```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build
```

All tests should pass (unit test suite: lexer, parser, sema, codegen, register allocation, bytecode, VM, end-to-end).

### Compile and Run an Example
```bash
./build/grootc examples/fib.groot -o /tmp/fib.twig
./build/rocket /tmp/fib.twig
```

Output:
```
49
55
```

## Binary Format (`.twig`)

The compiled bytecode is genuine binary, not re-parsed text. The xxd dump below shows the `GRUT` magic header:

```
00000000: 4752 5554 0100 0100 0000 0000 0200 0366  GRUT...........f
00000010: 6962 0101 0000 0000 000f 0000 0004 6d61  ib............ma
00000020: 696e 000a 000f 0000 0013 0000 0022 0000  in..........."..
00000030: 0013 0000 0000 0000 0000 0100 0002 0000  ................
```

### Format Specification

The `.twig` file format (little-endian):

| Section | Layout |
|---------|--------|
| **Header** | Magic `GRUT` (4B) · format version u16 · entry function index u16 |
| **Const pool** | count u32 · i64 values (literals that don't fit an i32 immediate) |
| **Function table** | count u16; per function: name (u8 len + bytes) · arity u8 · frame_size u16 (params + arrays + spill slots) · code_offset u32 · code_len u32 |
| **Code** | Flat array of fixed 8-byte instructions |

**Instruction encoding:** `[opcode u8][a u8][b u8][c u8][imm i32]` — fixed width; jump targets are instruction indices. Function names are retained for disassembly and fault messages.

**Opcode set (30 total):**

- **Constants/moves:** `LOADI` `LOADK` `MOV`
- **Arithmetic:** `ADD` `SUB` `MUL` `DIV` `MOD` `NEG`
- **Comparisons:** `CMPEQ` `CMPNE` `CMPLT` `CMPLE` `CMPGT` `CMPGE` `NOT`
- **Control flow:** `JMP` `JT` `JF`
- **Frame memory:** `LOADSLOT` `STORESLOT` (spills, parameter loads) · `LOADIDX` `STOREIDX` (array access with runtime bounds checks)
- **Calls:** `PUSHARG` `CALL` `RET` `RETV`
- **I/O + halt:** `PRINTI` `PRINTB` `HALT`

## What This Demonstrates

A complete, from-scratch toolchain — every stage is real:

- **Hand-written lexer and parser:** line:column tracking on every token; recursive-descent + Pratt precedence parser; real error messages with source locations.
- **Semantic analysis:** block-scoped symbol table with shadowing; static int/bool type checking; function signatures.
- **Two-phase code generation:** first pass generates virtual-register IR with unlimited vregs; second pass performs liveness analysis and register allocation over the IR.
- **Linear-scan register allocation with spilling:** 6 allocatable registers + 2 reserved scratch. When a value doesn't fit, the interval ending furthest in the future is spilled to a frame slot; each use is reloaded into scratch before the instruction.
- **Real binary bytecode format:** not text assembly. Serializer writes fixed 8-byte instructions; the loader validates the magic header, format version, section bounds, opcodes, each function's code range, and the entry function index, rejecting corrupt files. It does **not** validate jump targets: a `JMP`/`JT`/`JF` whose immediate lands outside the function's code range is not caught at load time — the VM's fetch loop treats an out-of-range `pc` as falling off the end of the function, which is the same path as an implicit return (see the VM bullet below).
- **VM with call stack and fault model:** per-frame registers (no save/restore needed); activation records with local frame slots; proper recursion. Fatal faults (div/mod by zero, array out-of-bounds, call-depth exceeded, corrupt bytecode) halt with function name + instruction index; non-fatal faults (integer overflow) set a flag and continue.

## Language Features

**Types:** `int` (signed 64-bit), `bool`, fixed-size arrays `int[N]` / `bool[N]` (allocated in the function frame, bounds-checked at runtime).

**Operators:** arithmetic (`+` `-` `*` `/` `%`), comparisons (`==` `!=` `<` `>` `<=` `>=`), logical with short-circuit (`&&` `||` `!`).

**Control flow:** `if`/`else`, `while`, C-style `for`, block scope with shadowing.

**Functions:** top-level only, typed parameters, single return value or void, recursion supported, entry point `fn main()`. A non-void function must **end** with a top-level `return` statement — an `if`/`else` where both branches return is not accepted as covering every path; the `return` has to be the last statement in the function body itself.

**Example program:**

```groot
fn fib(int n) -> int {
    if (n < 2) { return n; }
    return fib(n - 1) + fib(n - 2);
}

fn main() {
    int squares[10];
    for (int i = 0; i < 10; i = i + 1) {
        squares[i] = i * i;
    }
    print(squares[7]);
    print(fib(10));
}
```

Compile and run:
```bash
./build/grootc examples/fib.groot -o /tmp/fib.twig
./build/rocket /tmp/fib.twig
```

Output:
```
49
55
```

## Non-Goals

- No floats, strings, dynamic arrays, or heap.
- No closures or first-class functions in v1 (deferred to stretch; adding them touches AST, codegen, and VM).
- No turtle graphics; `print` is the output model.
- No performance benchmarking or speed claims.
- No language features beyond what the build checklist (complete compiler + VM) exercises.

## Stretch List (Future)

After the core is solid and tested, in this order:

1. **Constant folding + dead-code elimination** — optimization pass before register allocation.
2. **Tiny stdlib** — `assert()`, `min()`, `max()` as built-in functions.
3. **Disassembler** — `rocket --dis <file.twig>` to print human-readable bytecode.

## Architecture

```
vm-compiler/
├── CMakeLists.txt                  C++20, Catch2 via FetchContent
├── src/
│   ├── lexer/       Token.h, Lexer.{h,cpp}       — tokenization with line:col
│   ├── parser/      Parser.{h,cpp}               — recursive descent + Pratt
│   ├── ast/         Ast.h, AstPrinter.cpp        — AST types + --ast printer
│   ├── sema/        Sema.{h,cpp}, ...             — scopes + type checking
│   ├── codegen/     CodeGen.{h,cpp}, Ir.h, IrPrinter.cpp — AST → unlimited-vreg IR
│   ├── regalloc/    Liveness.cpp, LinearScan.cpp — intervals → physical regs + spills
│   ├── bytecode/    Opcodes.def, Bytecode.{h,cpp},
│   │                Serializer.cpp, Loader.cpp   — .twig binary format
│   ├── vm/          Machine.{h,cpp}              — fetch-decode-execute, faults
│   └── driver/      Driver.{h,cpp}               — shared CLI logic
├── cli/             grootc_main.cpp, rocket_main.cpp
├── tests/           per-stage suites + golden files
└── examples/        fib.groot, spill_stress.groot, ...
```

## Testing

Catch2 test suite covering:

| Stage | Coverage |
|-------|----------|
| Lexer | token streams; error handling (bad char) |
| Parser | --ast golden files; syntax errors with line:col |
| Sema | type/scope error messages |
| CodeGen | --ir golden files (virtual-register IR) |
| RegAlloc | liveness intervals + assignments; forced-spill via --max-regs |
| Bytecode | serialize → load → re-serialize (byte-identical); corrupt-file rejection |
| VM | hand-assembled test programs; every fault scenario |
| End-to-end | .groot → .twig → stdout diff against golden files |

Run all tests:
```bash
ctest --test-dir build --output-on-failure
```

## Acceptance Proof

The design spec requires:

1. `./build/grootc examples/fib.groot -o fib.twig && ./build/rocket fib.twig` prints `49` then `55` ✓
2. `xxd fib.twig | head` shows the `GRUT` magic (genuine binary bytecode, not text) ✓
3. Spill tests pass under `--max-regs 3` ✓
4. Full test suite green ✓
