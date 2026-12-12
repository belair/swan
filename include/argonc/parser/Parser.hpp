#pragma once

#include "argonc/Token.hpp"
#include "argonc/parser/AST.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace argonc::parser {

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct ParseResult {
    ast::Program program;
    std::vector<Diagnostic> diagnostics;

    bool ok() const noexcept {
        return diagnostics.empty();
    }
};

class Parser {
public:
    explicit Parser(std::vector<Token> tokens);

    ParseResult parse();

private:
    std::vector<Token> tokens_;
    std::size_t current_{0};
    int aggregateMode_{0};
    std::vector<Diagnostic> diagnostics_;

    const Token& peek(std::size_t lookahead = 0) const;
    const Token& previous() const;

    bool atEnd() const;
    bool check(TokenKind kind) const;
    bool match(TokenKind kind);

    const Token& advance();
    const Token& consume(TokenKind kind, const std::string& message);

    void report(const std::string& message);
    void skipSeparators();
    void synchronize();

    std::unique_ptr<ast::Stmt> declaration();
    std::unique_ptr<ast::Stmt> statement();
    std::unique_ptr<ast::Stmt> variableDeclaration(ast::Stmt::BindingKind kind);

    std::string typeAnnotation();
    bool consumeTypeGreater();
    bool looksLikeGenericCall() const;
    void genericParameters(ast::Stmt& declaration);

    std::unique_ptr<ast::Stmt> ifStatement();
    std::unique_ptr<ast::Stmt> guardStatement();
    std::unique_ptr<ast::Stmt> matchStatement();
    std::unique_ptr<ast::Stmt> tryStatement();
    std::unique_ptr<ast::Stmt> operatorDeclaration();
    std::unique_ptr<ast::Stmt> whileStatement();
    std::unique_ptr<ast::Stmt> loopStatement();
    std::unique_ptr<ast::Stmt> blockStatement();
    std::unique_ptr<ast::Stmt> forStatement();
    std::unique_ptr<ast::Stmt> functionDeclaration(bool isExtern = false, bool isOperator = false);
    std::unique_ptr<ast::Stmt> returnStatement();
    std::unique_ptr<ast::Stmt> simpleDeclaration(ast::Stmt::Kind kind);

    std::vector<std::unique_ptr<ast::Stmt>> block();

    std::unique_ptr<ast::Expr> expression();
    std::unique_ptr<ast::Expr> assignment();
    std::unique_ptr<ast::Expr> logicalCoalesce();
    std::unique_ptr<ast::Expr> logicalOr();
    std::unique_ptr<ast::Expr> logicalXor();
    std::unique_ptr<ast::Expr> logicalAnd();
    std::unique_ptr<ast::Expr> bitwiseOr();
    std::unique_ptr<ast::Expr> bitwiseXor();
    std::unique_ptr<ast::Expr> bitwiseAnd();
    std::unique_ptr<ast::Expr> equality();
    std::unique_ptr<ast::Expr> comparison();
    std::unique_ptr<ast::Expr> shift();
    std::unique_ptr<ast::Expr> term();
    std::unique_ptr<ast::Expr> factor();
    std::unique_ptr<ast::Expr> unary();
    std::unique_ptr<ast::Expr> power();
    std::unique_ptr<ast::Expr> postfix();
    std::unique_ptr<ast::Expr> primary();
    std::unique_ptr<ast::Expr> lambdaExpression();
    std::unique_ptr<ast::Expr> pattern();

    std::unique_ptr<ast::Expr> binary(
        std::unique_ptr<ast::Expr> left,
        const Token& operation,
        std::unique_ptr<ast::Expr> right
    );
};

} // namespace argonc::parser
