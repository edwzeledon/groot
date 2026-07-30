cmake_minimum_required(VERSION 3.20)
project(groot CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(libgroot STATIC src/version.cpp src/lexer/Lexer.cpp src/ast/AstPrinter.cpp src/parser/Parser.cpp src/sema/Sema.cpp src/bytecode/Bytecode.cpp src/bytecode/Serializer.cpp src/bytecode/Loader.cpp src/vm/Machine.cpp src/codegen/CodeGen.cpp src/codegen/IrPrinter.cpp src/regalloc/Liveness.cpp src/regalloc/LinearScan.cpp src/driver/Driver.cpp)
target_include_directories(libgroot PUBLIC src)
target_compile_options(libgroot PRIVATE -Wall -Wextra)

add_executable(grootc cli/grootc_main.cpp)
target_link_libraries(grootc PRIVATE libgroot)
target_compile_options(grootc PRIVATE -Wall -Wextra)
add_executable(rocket cli/rocket_main.cpp)
target_link_libraries(rocket PRIVATE libgroot)
target_compile_options(rocket PRIVATE -Wall -Wextra)

include(FetchContent)
FetchContent_Declare(catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.5.2)
FetchContent_MakeAvailable(catch2)

add_executable(groot_tests tests/test_smoke.cpp tests/test_lexer.cpp tests/test_ast_printer.cpp tests/test_parser.cpp tests/test_sema.cpp tests/test_bytecode.cpp tests/test_vm_core.cpp tests/test_vm_calls.cpp tests/test_codegen.cpp tests/test_codegen_flow.cpp tests/test_regalloc.cpp tests/test_spill.cpp tests/test_e2e.cpp)
target_link_libraries(groot_tests PRIVATE libgroot Catch2::Catch2WithMain)
target_compile_options(groot_tests PRIVATE -Wall -Wextra)
target_compile_definitions(groot_tests PRIVATE
  GROOT_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests"
  GROOT_GROOTC_PATH="$<TARGET_FILE:grootc>"
  GROOT_ROCKET_PATH="$<TARGET_FILE:rocket>")
add_dependencies(groot_tests grootc rocket)

enable_testing()
add_test(NAME unit COMMAND groot_tests)
