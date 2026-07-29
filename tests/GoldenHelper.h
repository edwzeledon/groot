#pragma once
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>
#include <cstdlib>
inline void checkGolden(const std::string& actual, const std::string& relPath) {
  std::string path = std::string(GROOT_TEST_DIR) + "/golden/" + relPath;
  if (std::getenv("UPDATE_GOLDEN")) { std::ofstream(path) << actual; SUCCEED(); return; }
  std::ifstream in(path);
  INFO("golden file: " << path);
  REQUIRE(in.good());
  std::stringstream ss; ss << in.rdbuf();
  REQUIRE(actual == ss.str());
}
