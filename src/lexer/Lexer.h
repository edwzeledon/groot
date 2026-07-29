#pragma once
#include "lexer/Token.h"
namespace groot {
class Lexer {
public:
  explicit Lexer(std::string src);
  std::vector<Token> tokenize();  // throws CompileError; always ends with Eof token
private:
  std::string src_; size_t pos_ = 0; int line_ = 1, col_ = 1;
};
}
