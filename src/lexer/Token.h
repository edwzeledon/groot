#pragma once
#include <string>
#include <vector>
namespace groot {
enum class Tok {
  // keywords
  Fn, Int, Bool, True, False, If, Else, While, For, Return, Print,
  // literals / names
  Identifier, Number,
  // punctuation & operators
  Arrow, Plus, Minus, Star, Slash, Percent,
  EqEq, BangEq, Lt, Gt, Le, Ge, AmpAmp, PipePipe, Bang, Eq,
  LParen, RParen, LBrace, RBrace, LBracket, RBracket, Comma, Semicolon,
  Eof
};
struct Token { Tok type; std::string text; int line; int col; };
const char* tokName(Tok t);
}
