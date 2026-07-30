#include "parser/Parser.h"
#include "common/CompileError.h"
#include <cstdint>
#include <utility>

namespace groot {

namespace {

class ParserImpl {
public:
  explicit ParserImpl(std::vector<Token> toks) : toks_(std::move(toks)) {}

  Program parseProgram() {
    Program prog;
    while (peek().type != Tok::Eof) {
      if (peek().type != Tok::Fn) {
        throw CompileError(peek().line, peek().col, "expected 'fn'");
      }
      prog.funcs.push_back(parseFn());
    }
    return prog;
  }

private:
  std::vector<Token> toks_;
  size_t i_ = 0;

  // --- token stream helpers ---
  const Token& peek(int k = 0) const {
    size_t idx = i_ + static_cast<size_t>(k);
    if (idx >= toks_.size()) return toks_.back();
    return toks_[idx];
  }

  const Token& advance() {
    const Token& t = toks_[i_];
    if (i_ + 1 < toks_.size()) ++i_;
    return t;
  }

  const Token& expect(Tok t, const char* what) {
    if (peek().type == t) return advance();
    throw CompileError(peek().line, peek().col, std::string("expected ") + what);
  }

  bool match(Tok t) {
    if (peek().type == t) { advance(); return true; }
    return false;
  }

  static int64_t parseIntLiteral(const Token& t) {
    try {
      return std::stoll(t.text);
    } catch (...) {
      throw CompileError(t.line, t.col, "integer literal out of range");
    }
  }

  // --- types / functions ---
  Type parseType() {
    if (peek().type == Tok::Int) { advance(); return Type::Int; }
    if (peek().type == Tok::Bool) { advance(); return Type::Bool; }
    throw CompileError(peek().line, peek().col, "expected type");
  }

  Param parseParam() {
    Type ty = parseType();
    Token nameTok = expect(Tok::Identifier, "identifier");
    return Param{ty, nameTok.text};
  }

  Func parseFn() {
    Token startTok = expect(Tok::Fn, "'fn'");
    Token nameTok = expect(Tok::Identifier, "identifier");
    expect(Tok::LParen, "'('");
    Func f;
    f.name = nameTok.text;
    f.line = startTok.line;
    f.col = startTok.col;
    if (peek().type != Tok::RParen) {
      f.params.push_back(parseParam());
      while (match(Tok::Comma)) {
        f.params.push_back(parseParam());
      }
    }
    if (f.params.size() > 255) {
      throw CompileError(startTok.line, startTok.col,
          "function '" + f.name + "' has too many parameters (max 255)");
    }
    expect(Tok::RParen, "')'");
    if (match(Tok::Arrow)) {
      f.retType = parseType();
    }
    f.body = parseBlockBody();
    return f;
  }

  // --- blocks / statements ---
  std::vector<StmtPtr> parseBlockBody() {
    expect(Tok::LBrace, "'{'");
    std::vector<StmtPtr> body;
    while (peek().type != Tok::RBrace && peek().type != Tok::Eof) {
      body.push_back(parseStmt());
    }
    expect(Tok::RBrace, "'}'");
    return body;
  }

  StmtPtr parseBlockStmt() {
    Token startTok = peek();
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::Block;
    node->line = startTok.line;
    node->col = startTok.col;
    node->body = parseBlockBody();
    return node;
  }

  StmtPtr parseStmt() {
    switch (peek().type) {
      case Tok::Int:
      case Tok::Bool:
        return parseVarDecl();
      case Tok::If:
        return parseIf();
      case Tok::While:
        return parseWhile();
      case Tok::For:
        return parseFor();
      case Tok::Return:
        return parseReturn();
      case Tok::Print:
        return parsePrint();
      case Tok::LBrace:
        return parseBlockStmt();
      default: {
        StmtPtr s = parseExprOrAssignStmt();
        expect(Tok::Semicolon, "';'");
        return s;
      }
    }
  }

  StmtPtr parseVarDecl() {
    Token startTok = peek();
    Type ty = parseType();
    Token nameTok = expect(Tok::Identifier, "identifier");
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::VarDecl;
    node->declType = ty;
    node->name = nameTok.text;
    node->line = startTok.line;
    node->col = startTok.col;
    if (match(Tok::LBracket)) {
      Token numTok = expect(Tok::Number, "number");
      int64_t size = parseIntLiteral(numTok);
      if (size <= 0 || size > INT32_MAX) {
        throw CompileError(numTok.line, numTok.col, "array size out of range");
      }
      node->arraySize = static_cast<int>(size);
      expect(Tok::RBracket, "']'");
    } else if (match(Tok::Eq)) {
      node->expr = parseExpr();
    } else {
      throw CompileError(peek().line, peek().col, "expected '[' or '='");
    }
    expect(Tok::Semicolon, "';'");
    return node;
  }

  StmtPtr parseIf() {
    Token startTok = expect(Tok::If, "'if'");
    expect(Tok::LParen, "'('");
    ExprPtr cond = parseExpr();
    expect(Tok::RParen, "')'");
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::If;
    node->line = startTok.line;
    node->col = startTok.col;
    node->expr = std::move(cond);
    node->body = parseBlockBody();
    if (match(Tok::Else)) {
      if (peek().type == Tok::If) {
        node->elseBody.push_back(parseIf());
      } else {
        node->elseBody = parseBlockBody();
      }
    }
    return node;
  }

  StmtPtr parseWhile() {
    Token startTok = expect(Tok::While, "'while'");
    expect(Tok::LParen, "'('");
    ExprPtr cond = parseExpr();
    expect(Tok::RParen, "')'");
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::While;
    node->line = startTok.line;
    node->col = startTok.col;
    node->expr = std::move(cond);
    node->body = parseBlockBody();
    return node;
  }

  StmtPtr parseAssign() {
    Token nameTok = expect(Tok::Identifier, "identifier");
    expect(Tok::Eq, "'='");
    ExprPtr rhs = parseExpr();
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::Assign;
    node->name = nameTok.text;
    node->line = nameTok.line;
    node->col = nameTok.col;
    node->expr = std::move(rhs);
    return node;
  }

  StmtPtr parseForInit() {
    if (peek().type == Tok::Int || peek().type == Tok::Bool) {
      return parseVarDecl();
    }
    StmtPtr s = parseAssign();
    expect(Tok::Semicolon, "';'");
    return s;
  }

  StmtPtr parseFor() {
    Token startTok = expect(Tok::For, "'for'");
    expect(Tok::LParen, "'('");
    StmtPtr init = parseForInit();
    ExprPtr cond = parseExpr();
    expect(Tok::Semicolon, "';'");
    StmtPtr step = parseAssign();
    expect(Tok::RParen, "')'");
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::For;
    node->line = startTok.line;
    node->col = startTok.col;
    node->init = std::move(init);
    node->expr = std::move(cond);
    node->step = std::move(step);
    node->body = parseBlockBody();
    return node;
  }

  StmtPtr parseReturn() {
    Token startTok = expect(Tok::Return, "'return'");
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::Return;
    node->line = startTok.line;
    node->col = startTok.col;
    if (peek().type != Tok::Semicolon) {
      node->expr = parseExpr();
    }
    expect(Tok::Semicolon, "';'");
    return node;
  }

  StmtPtr parsePrint() {
    Token startTok = expect(Tok::Print, "'print'");
    expect(Tok::LParen, "'('");
    ExprPtr arg = parseExpr();
    expect(Tok::RParen, "')'");
    expect(Tok::Semicolon, "';'");
    auto node = std::make_unique<Stmt>();
    node->kind = Stmt::Kind::Print;
    node->line = startTok.line;
    node->col = startTok.col;
    node->expr = std::move(arg);
    return node;
  }

  StmtPtr parseExprOrAssignStmt() {
    if (peek().type != Tok::Identifier) {
      throw CompileError(peek().line, peek().col, "expected statement");
    }
    Token identTok = advance();
    if (match(Tok::LBracket)) {
      ExprPtr idx = parseExpr();
      expect(Tok::RBracket, "']'");
      expect(Tok::Eq, "'='");
      ExprPtr rhs = parseExpr();
      auto node = std::make_unique<Stmt>();
      node->kind = Stmt::Kind::IndexAssign;
      node->name = identTok.text;
      node->line = identTok.line;
      node->col = identTok.col;
      node->index = std::move(idx);
      node->expr = std::move(rhs);
      return node;
    }
    if (match(Tok::Eq)) {
      ExprPtr rhs = parseExpr();
      auto node = std::make_unique<Stmt>();
      node->kind = Stmt::Kind::Assign;
      node->name = identTok.text;
      node->line = identTok.line;
      node->col = identTok.col;
      node->expr = std::move(rhs);
      return node;
    }
    if (peek().type == Tok::LParen) {
      ExprPtr call = parseCall(identTok);
      auto node = std::make_unique<Stmt>();
      node->kind = Stmt::Kind::ExprStmt;
      node->line = identTok.line;
      node->col = identTok.col;
      node->expr = std::move(call);
      return node;
    }
    throw CompileError(peek().line, peek().col, "expected '=' or '('");
  }

  // --- expressions ---
  static int prec(Tok t) {
    switch (t) {
      case Tok::PipePipe: return 1; case Tok::AmpAmp: return 2;
      case Tok::EqEq: case Tok::BangEq: return 3;
      case Tok::Lt: case Tok::Gt: case Tok::Le: case Tok::Ge: return 4;
      case Tok::Plus: case Tok::Minus: return 5;
      case Tok::Star: case Tok::Slash: case Tok::Percent: return 6;
      default: return 0;
    }
  }

  ExprPtr parseExpr(int minPrec = 1) {
    ExprPtr lhs = parseUnary();
    while (true) {
      int p = prec(peek().type);
      if (p < minPrec) break;
      Tok op = peek().type; auto [l, c] = std::pair{peek().line, peek().col}; i_++;
      ExprPtr rhs = parseExpr(p + 1);              // +1 → left associative
      auto e = std::make_unique<Expr>();
      e->kind = Expr::Kind::Binary; e->op = op; e->line = l; e->col = c;
      e->lhs = std::move(lhs); e->rhs = std::move(rhs);
      lhs = std::move(e);
    }
    return lhs;
  }

  ExprPtr parseUnary() {
    if (peek().type == Tok::Bang || peek().type == Tok::Minus) {
      Token opTok = advance();
      ExprPtr operand = parseUnary();
      auto node = std::make_unique<Expr>();
      node->kind = Expr::Kind::Unary;
      node->op = opTok.type;
      node->line = opTok.line;
      node->col = opTok.col;
      node->lhs = std::move(operand);
      return node;
    }
    return parsePostfix();
  }

  ExprPtr parseCall(const Token& identTok) {
    expect(Tok::LParen, "'('");
    auto node = std::make_unique<Expr>();
    node->kind = Expr::Kind::Call;
    node->name = identTok.text;
    node->line = identTok.line;
    node->col = identTok.col;
    if (peek().type != Tok::RParen) {
      node->args.push_back(parseExpr());
      while (match(Tok::Comma)) {
        node->args.push_back(parseExpr());
      }
    }
    expect(Tok::RParen, "')'");
    return node;
  }

  ExprPtr parsePostfix() {
    if (peek().type == Tok::Identifier) {
      Token identTok = advance();
      if (peek().type == Tok::LParen) {
        return parseCall(identTok);
      }
      if (match(Tok::LBracket)) {
        ExprPtr idx = parseExpr();
        expect(Tok::RBracket, "']'");
        auto node = std::make_unique<Expr>();
        node->kind = Expr::Kind::Index;
        node->name = identTok.text;
        node->line = identTok.line;
        node->col = identTok.col;
        node->lhs = std::move(idx);
        return node;
      }
      auto node = std::make_unique<Expr>();
      node->kind = Expr::Kind::Var;
      node->name = identTok.text;
      node->line = identTok.line;
      node->col = identTok.col;
      return node;
    }
    return parsePrimary();
  }

  ExprPtr parsePrimary() {
    Token t = peek();
    switch (t.type) {
      case Tok::Number: {
        advance();
        auto node = std::make_unique<Expr>();
        node->kind = Expr::Kind::IntLit;
        node->intValue = parseIntLiteral(t);
        node->line = t.line;
        node->col = t.col;
        return node;
      }
      case Tok::True: {
        advance();
        auto node = std::make_unique<Expr>();
        node->kind = Expr::Kind::BoolLit;
        node->boolValue = true;
        node->line = t.line;
        node->col = t.col;
        return node;
      }
      case Tok::False: {
        advance();
        auto node = std::make_unique<Expr>();
        node->kind = Expr::Kind::BoolLit;
        node->boolValue = false;
        node->line = t.line;
        node->col = t.col;
        return node;
      }
      case Tok::LParen: {
        advance();
        ExprPtr e = parseExpr();
        expect(Tok::RParen, "')'");
        return e;
      }
      default:
        throw CompileError(t.line, t.col, "expected expression");
    }
  }
};

}  // namespace

Program parseProgram(std::vector<Token> tokens) {
  ParserImpl p(std::move(tokens));
  return p.parseProgram();
}

}  // namespace groot
