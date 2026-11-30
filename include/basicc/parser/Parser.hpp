#pragma once
#include "basicc/lexer/Token.hpp"
#include "basicc/parser/AST.hpp"
#include <string>
#include <vector>
namespace basicc::parser {
struct Diagnostic { std::string message; lexer::SourceLocation location{}; };
struct ParseResult { ast::Program program; std::vector<Diagnostic> diagnostics; bool ok() const noexcept { return diagnostics.empty(); } };
class Parser {
public:
 explicit Parser(std::vector<lexer::Token> tokens);
 ParseResult parse();
private:
 std::vector<lexer::Token> tokens_; std::size_t current_{0}; std::vector<Diagnostic> diagnostics_;
 const lexer::Token& peek(std::size_t n=0) const; const lexer::Token& previous() const;
 bool atEnd() const; bool check(lexer::TokenKind) const; bool match(lexer::TokenKind);
 const lexer::Token& advance(); const lexer::Token& consume(lexer::TokenKind,const std::string&);
 void report(const std::string&); void synchronize(); void skipSeparators();
 std::unique_ptr<ast::Stmt> declaration(); std::unique_ptr<ast::Stmt> statement();
 std::unique_ptr<ast::Stmt> variableDeclaration(); std::unique_ptr<ast::Stmt> ifStatement();
 std::unique_ptr<ast::Stmt> whileStatement(); std::unique_ptr<ast::Stmt> forStatement();
 std::unique_ptr<ast::Stmt> functionDeclaration(); std::unique_ptr<ast::Stmt> returnStatement();
 std::unique_ptr<ast::Stmt> simpleDeclaration(ast::Stmt::Kind);
 std::vector<std::unique_ptr<ast::Stmt>> block();
 std::unique_ptr<ast::Expr> expression(); std::unique_ptr<ast::Expr> logicalOr();
 std::unique_ptr<ast::Expr> logicalAnd(); std::unique_ptr<ast::Expr> equality();
 std::unique_ptr<ast::Expr> comparison(); std::unique_ptr<ast::Expr> term();
 std::unique_ptr<ast::Expr> factor(); std::unique_ptr<ast::Expr> unary();
 std::unique_ptr<ast::Expr> postfix(); std::unique_ptr<ast::Expr> primary();
 std::unique_ptr<ast::Expr> binary(std::unique_ptr<ast::Expr>,const lexer::Token&,std::unique_ptr<ast::Expr>);
};
}
