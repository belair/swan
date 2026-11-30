#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"

#include <cassert>
#include <string>
#include <utility>

static basicc::semantic::AnalysisResult analyze(const std::string& source) {
    basicc::Lexer lexer(source, "semantic-test.swan");
    auto lexed = lexer.tokenize();
    assert(lexed.ok());
    basicc::parser::Parser parser(std::move(lexed.tokens));
    auto parsed = parser.parse();
    assert(parsed.ok());
    basicc::semantic::SemanticAnalyzer analyzer;
    return analyzer.analyze(parsed);
}

int main() {
    auto valid = analyze(
        "fn greet(name String) -> String\n"
        "    return name\n"
        "let answer int = 42\n"
        "greet(\"hello\")\n"
        "print(answer)\n");
    assert(valid.ok());
    assert(valid.model.symbols.size() >= 4);
    assert(!valid.model.functionParameters.empty());

    auto modelResult = analyze(
        "fn greet(name String) -> String\n"
        "    return name\n"
        "let item int = 1\n"
        "print(item)\n"
        "struct User\n"
        "    id int\n"
        "enum State\n"
        "    Ready\n");
    assert(modelResult.ok());
    assert(!modelResult.model.declarations.empty());
    assert(!modelResult.model.resolvedReferences.empty());
    assert(modelResult.model.aggregateMembers.size() == 2);
    for (const auto& aggregate : modelResult.model.aggregateMembers)
        assert(modelResult.model.membersOf(*aggregate.first) != nullptr);

    auto typedDeclarations = analyze(
        "type UserId = int\n"
        "struct User\n"
        "    id UserId\n"
        "enum State\n"
        "    Ready\n");
    assert(typedDeclarations.ok());

    auto aliasCompatible = analyze(
        "type UserId = int\n"
        "let id UserId = 42\n");
    assert(aliasCompatible.ok());
    auto aliasMismatch = analyze(
        "type UserId = int\n"
        "let id UserId = \"invalid\"\n");
    assert(!aliasMismatch.ok());

    auto unknownType = analyze("let value MissingType = 1\n");
    assert(!unknownType.ok());
    auto unknown = analyze("let value = missing\n");
    assert(!unknown.ok());
    auto duplicate = analyze("let item = 1\nlet item = 2\n");
    assert(!duplicate.ok());

    auto immutable = analyze("let item = 1\nitem = 2\n");
    assert(!immutable.ok());
    auto mutableBinding = analyze("var item int = 1\nitem = 2\n");
    assert(mutableBinding.ok());
    auto constant = analyze("const item int = 1\nitem = 2\n");
    assert(!constant.ok());

    auto arity = analyze(
        "fn add(a int, b int)\n"
        "    return a\n"
        "add(1)\n");
    assert(!arity.ok());
    assert(arity.diagnostics.back().message.find("expects 2") != std::string::npos);

    auto initializerMismatch = analyze("let count int = \"many\"\n");
    assert(!initializerMismatch.ok());
    auto argumentMismatch = analyze(
        "fn greet(name String) -> String\n"
        "    return name\n"
        "greet(42)\n");
    assert(!argumentMismatch.ok());
    auto returnMismatch = analyze(
        "fn count() -> int\n"
        "    return \"one\"\n");
    assert(!returnMismatch.ok());
    auto missingReturn = analyze(
        "fn count() -> int\n"
        "    let value int = 1\n");
    assert(!missingReturn.ok());
    auto completeReturn = analyze(
        "fn choose(flag bool) -> int\n"
        "    if flag\n"
        "        return 1\n"
        "    else\n"
        "        return 2\n");
    assert(completeReturn.ok());
    auto conditionMismatch = analyze("if 42\n    pass\n");
    assert(!conditionMismatch.ok());
    auto inferredBinding = analyze("let count = 1\ncount = 2\n");
    assert(!inferredBinding.ok());

    auto control = analyze("break\nreturn 1\n");
    assert(!control.ok());
    assert(control.diagnostics.size() == 2);
    auto scoped = analyze("if true\n    let hidden = 1\nprint(hidden)\n");
    assert(!scoped.ok());
    return 0;
}
