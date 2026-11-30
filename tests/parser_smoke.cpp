#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

#include <cassert>
#include <string>

int main() {
    const std::string source =
        "let: age = 13\n"
        "if: age < 13\n"
        "    log: You are not allowed in this app!\n"
        "else:\n"
        "    log: Welcome!\n";

    basicc::Lexer lexer(source, "parser-smoke.bac");
    auto lexed = lexer.tokenize();
    assert(lexed.ok());

    basicc::parser::Parser parser(std::move(lexed.tokens));
    auto parsed = parser.parse();
    assert(parsed.ok());
    assert(parsed.program.statements.size() == 2);

    const auto& variable = parsed.program.statements[0];
    assert(variable->kind == basicc::ast::Stmt::Kind::Variable);
    assert(variable->name == "age");
    assert(variable->expression);
    assert(variable->expression->kind == basicc::ast::Expr::Kind::Integer);

    const auto& conditional = parsed.program.statements[1];
    assert(conditional->kind == basicc::ast::Stmt::Kind::If);
    assert(conditional->condition);
    assert(conditional->body.size() == 1);
    assert(conditional->alternative.size() == 1);
    assert(conditional->body[0]->expression->kind == basicc::ast::Expr::Kind::Call);
    assert(conditional->alternative[0]->expression->kind == basicc::ast::Expr::Kind::Call);
    return 0;
}
