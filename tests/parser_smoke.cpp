#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

#include <cassert>
#include <string>
#include <utility>

static basicc::parser::ParseResult parse(const std::string& source) {
    basicc::Lexer lexer(source, "parser-test.bac");
    auto lexed = lexer.tokenize();
    assert(lexed.ok());
    basicc::parser::Parser parser(std::move(lexed.tokens));
    return parser.parse();
}

int main() {
    {
        const auto parsed = parse(
            "let: age = 13\n"
            "if: age < 13\n"
            "    log: You are not allowed in this app!\n"
            "else:\n"
            "    log: Welcome!\n");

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
    }

    {
        const auto parsed = parse(
            "let: total = 1\n"
            "total = total + 2 * 3\n"
            "fn: add(a: int, b: int) -> int\n"
            "    return a + b\n"
            "loop:\n"
            "    break\n"
            "block:\n"
            "    total = add(total, 1)\n");

        assert(parsed.ok());
        assert(parsed.program.statements.size() == 5);
        assert(parsed.program.statements[1]->kind == basicc::ast::Stmt::Kind::Expression);
        assert(parsed.program.statements[1]->expression->kind == basicc::ast::Expr::Kind::Assignment);
        assert(parsed.program.statements[2]->kind == basicc::ast::Stmt::Kind::Function);
        assert(parsed.program.statements[2]->parameters.size() == 2);
        assert(parsed.program.statements[2]->annotation == "int");
        assert(parsed.program.statements[3]->kind == basicc::ast::Stmt::Kind::Loop);
        assert(parsed.program.statements[4]->kind == basicc::ast::Stmt::Kind::Block);
    }

    {
        const auto parsed = parse(
            "extern fn: puts(value: string) -> int\n"
            "if: true\n"
            "    log: yes\n"
            "else if: false\n"
            "    log: no\n"
            "else:\n"
            "    log: fallback\n");

        assert(parsed.ok());
        assert(parsed.program.statements.size() == 2);
        assert(parsed.program.statements[0]->isExtern);
        assert(parsed.program.statements[0]->body.empty());
        assert(parsed.program.statements[1]->alternative.size() == 1);
        assert(parsed.program.statements[1]->alternative[0]->kind == basicc::ast::Stmt::Kind::If);
    }

    {
        const auto parsed = parse(
            "guard: ready\n"
            "    log: ready\n"
            "else:\n"
            "    log: wait\n"
            "match: status\n"
            "    true:\n"
            "        log: enabled\n"
            "    false:\n"
            "        log: disabled\n"
            "for: index from 0 upto 10\n"
            "    log: item\n"
            "if: true\n"
            "    log: first\n"
            "else if: false\n"
            "    log: second\n"
            "else:\n"
            "    log: third\n");

        assert(parsed.ok());
        assert(parsed.program.statements.size() == 4);
        const auto& guard = parsed.program.statements[0];
        assert(guard->kind == basicc::ast::Stmt::Kind::Guard);
        assert(guard->body.size() == 1 && guard->alternative.size() == 1);
        const auto& match = parsed.program.statements[1];
        assert(match->kind == basicc::ast::Stmt::Kind::Match);
        assert(match->body.size() == 2);
        assert(match->body[0]->kind == basicc::ast::Stmt::Kind::MatchArm);
        const auto& range = parsed.program.statements[2];
        assert(range->kind == basicc::ast::Stmt::Kind::For);
        assert(range->annotation == "range");
        assert(range->expression && range->condition);
        const auto& conditional = parsed.program.statements[3];
        assert(conditional->alternative.size() == 1);
        assert(conditional->alternative[0]->alternative.size() == 1);
    }

    {
        const auto parsed = parse(
            "type: UserId = int\n"
            "import: write from io\n"
            "struct: User\n"
            "    name: string\n"
            "enum: State\n"
            "    Ready\n"
            "    Busy\n");

        assert(parsed.ok());
        assert(parsed.program.statements.size() == 4);
        assert(parsed.program.statements[0]->kind == basicc::ast::Stmt::Kind::Type);
        assert(parsed.program.statements[0]->expression);
        assert(parsed.program.statements[1]->annotation == "io");
        assert(parsed.program.statements[2]->kind == basicc::ast::Stmt::Kind::Struct);
        assert(parsed.program.statements[2]->body.size() == 1);
        assert(parsed.program.statements[2]->body[0]->kind == basicc::ast::Stmt::Kind::Field);
        assert(parsed.program.statements[2]->body[0]->annotation == "string");
        assert(parsed.program.statements[3]->kind == basicc::ast::Stmt::Kind::Enum);
        assert(parsed.program.statements[3]->body.size() == 2);
        assert(parsed.program.statements[3]->body[0]->kind == basicc::ast::Stmt::Kind::Variant);
    }

    {
        const auto parsed = parse("let: broken =\n");
        assert(!parsed.ok());
        assert(!parsed.diagnostics.empty());
    }
    return 0;
}
