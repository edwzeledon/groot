#include "lexer/Lexer.h"
#include "common/CompileError.h"
#include <cctype>
#include <unordered_map>
namespace groot {
static const std::unordered_map<std::string, Tok> kKeywords = {
  {"fn",Tok::Fn},{"int",Tok::Int},{"bool",Tok::Bool},{"true",Tok::True},
  {"false",Tok::False},{"if",Tok::If},{"else",Tok::Else},{"while",Tok::While},
  {"for",Tok::For},{"return",Tok::Return},{"print",Tok::Print}};

Lexer::Lexer(std::string src) : src_(std::move(src)) {}

std::vector<Token> Lexer::tokenize() {
  std::vector<Token> out;
  auto peek = [&](int k = 0) -> char { return pos_ + k < src_.size() ? src_[pos_ + k] : '\0'; };
  auto advance = [&]() { char c = src_[pos_++]; if (c=='\n'){line_++;col_=1;} else col_++; return c; };
  auto push = [&](Tok t, std::string text, int l, int c) { out.push_back({t, std::move(text), l, c}); };
  while (pos_ < src_.size()) {
    int l = line_, c = col_; char ch = peek();
    if (isspace((unsigned char)ch)) { advance(); continue; }
    if (ch=='/' && peek(1)=='/') { while (pos_<src_.size() && peek()!='\n') advance(); continue; }
    if (isdigit((unsigned char)ch)) {
      std::string n; while (isdigit((unsigned char)peek())) n += advance();
      push(Tok::Number, n, l, c); continue;
    }
    if (isalpha((unsigned char)ch) || ch=='_') {
      std::string id; while (isalnum((unsigned char)peek()) || peek()=='_') id += advance();
      auto it = kKeywords.find(id);
      push(it != kKeywords.end() ? it->second : Tok::Identifier, id, l, c); continue;
    }
    advance();
    auto two = [&](char next, Tok yes, Tok no) {
      if (peek()==next) { advance(); push(yes, "", l, c); } else push(no, "", l, c); };
    switch (ch) {
      case '(': push(Tok::LParen,"",l,c); break;   case ')': push(Tok::RParen,"",l,c); break;
      case '{': push(Tok::LBrace,"",l,c); break;   case '}': push(Tok::RBrace,"",l,c); break;
      case '[': push(Tok::LBracket,"",l,c); break; case ']': push(Tok::RBracket,"",l,c); break;
      case ',': push(Tok::Comma,"",l,c); break;    case ';': push(Tok::Semicolon,"",l,c); break;
      case '+': push(Tok::Plus,"",l,c); break;     case '*': push(Tok::Star,"",l,c); break;
      case '/': push(Tok::Slash,"",l,c); break;    case '%': push(Tok::Percent,"",l,c); break;
      case '-': two('>', Tok::Arrow, Tok::Minus); break;
      case '=': two('=', Tok::EqEq, Tok::Eq); break;
      case '<': two('=', Tok::Le, Tok::Lt); break;
      case '>': two('=', Tok::Ge, Tok::Gt); break;
      case '!': two('=', Tok::BangEq, Tok::Bang); break;
      case '&': if (peek()=='&'){advance(); push(Tok::AmpAmp,"",l,c);}
                else throw CompileError(l,c,"unexpected character '&'"); break;
      case '|': if (peek()=='|'){advance(); push(Tok::PipePipe,"",l,c);}
                else throw CompileError(l,c,"unexpected character '|'"); break;
      default: throw CompileError(l,c, std::string("unexpected character '") + ch + "'");
    }
  }
  out.push_back({Tok::Eof, "", line_, col_});
  return out;
}

const char* tokName(Tok t) {
  switch (t) {
    case Tok::Fn: return "Fn";
    case Tok::Int: return "Int";
    case Tok::Bool: return "Bool";
    case Tok::True: return "True";
    case Tok::False: return "False";
    case Tok::If: return "If";
    case Tok::Else: return "Else";
    case Tok::While: return "While";
    case Tok::For: return "For";
    case Tok::Return: return "Return";
    case Tok::Print: return "Print";
    case Tok::Identifier: return "Identifier";
    case Tok::Number: return "Number";
    case Tok::Arrow: return "Arrow";
    case Tok::Plus: return "Plus";
    case Tok::Minus: return "Minus";
    case Tok::Star: return "Star";
    case Tok::Slash: return "Slash";
    case Tok::Percent: return "Percent";
    case Tok::EqEq: return "EqEq";
    case Tok::BangEq: return "BangEq";
    case Tok::Lt: return "Lt";
    case Tok::Gt: return "Gt";
    case Tok::Le: return "Le";
    case Tok::Ge: return "Ge";
    case Tok::AmpAmp: return "AmpAmp";
    case Tok::PipePipe: return "PipePipe";
    case Tok::Bang: return "Bang";
    case Tok::Eq: return "Eq";
    case Tok::LParen: return "LParen";
    case Tok::RParen: return "RParen";
    case Tok::LBrace: return "LBrace";
    case Tok::RBrace: return "RBrace";
    case Tok::LBracket: return "LBracket";
    case Tok::RBracket: return "RBracket";
    case Tok::Comma: return "Comma";
    case Tok::Semicolon: return "Semicolon";
    case Tok::Eof: return "Eof";
  }
  return "Unknown";
}

}
