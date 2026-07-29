#include <catch2/catch_test_macros.hpp>
#include "version.h"
TEST_CASE("library links") { REQUIRE(groot::version() != nullptr); }
