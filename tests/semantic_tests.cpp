#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"

#include <cassert>
#include <string>

static basicc::semantic::AnalysisResult analyze(const std::string& source) {
    basicc::Lexer lexer(source, "semantic-test.bac");
    auto lexed = lexer.tokenize();
    assert(lexed.ok());
    basicc::parser::Parser parser(std::move(lexed.tokens));
    auto parsed = parser.parse();
    assert(parsed.ok());
    basicc::semantic::SemanticAnalyzer analyzer;
    return analyzer.analyze(parsed.program);
}

int main() {
    auto valid = analyze(
        "fn: greet(name: String) -> String\n"
        "    return name\n"
        "let: answer = 42\n"
        "greet(answer)\n"
        "log: ready\n");
    assert(valid.ok());

    auto unknown = analyze("let: value = missing\n");
    assert(!unknown.ok());
    assert(unknown.diagnostics.front().message.find("undeclared identifier") != std::string::npos);

    auto duplicate = analyze("let: item = 1\nlet: item = 2\n");
    assert(!duplicate.ok());

    auto arity = analyze(
        "fn: add(a: Int, b: Int)\n"
        "    return a\n"
        "add(1)\n");
    assert(!arity.ok());
    assert(arity.diagnostics.back().message.find("expects 2") != std::string::npos);

    auto control = analyze("break\nreturn 1\n");
    assert(!control.ok());
    assert(control.diagnostics.size() == 2);

    auto scoped = analyze(
        "if: true\n"
        "    let: hidden = 1\n"
        "log(hidden)\n");
    assert(!scoped.ok());
    return 0;
}
