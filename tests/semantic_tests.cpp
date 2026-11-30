#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"

#include <cassert>
#include <string>
#include <utility>

static basicc::semantic::AnalysisResult analyze(const std::string& source) {
    basicc::Lexer lexer(source, "semantic-test.bac");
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
        "fn: greet(name: String) -> String\n"
        "    return name\n"
        "let: answer = 42\n"
        "greet(answer)\n"
        "log: ready\n");
    assert(valid.ok());
    assert(valid.model.symbols.size() >= 4);
    assert(!valid.model.functionParameters.empty());

    // The semantic model exposes stable declaration IDs and resolved
    // identifier bindings for the Basic IR builder.
    basicc::Lexer modelLexer(
        "fn: greet(name: String) -> String\n"
        "    return name\n"
        "let: item = 1\n"
        "print(item)\n"
        "struct: User\n"
        "    id: Int\n"
        "enum: State\n"
        "    Ready\n", "model.bac");
    auto modelTokens = modelLexer.tokenize();
    assert(modelTokens.ok());
    basicc::parser::Parser modelParser(std::move(modelTokens.tokens));
    auto modelParsed = modelParser.parse();
    assert(modelParsed.ok());
    basicc::semantic::SemanticAnalyzer modelAnalyzer;
    auto modelResult = modelAnalyzer.analyze(modelParsed);
    assert(modelResult.ok());
    assert(!modelResult.model.declarations.empty());
    assert(!modelResult.model.resolvedReferences.empty());
    const auto resolvedId = modelResult.model.resolvedReferences.begin()->second;
    assert(modelResult.model.find(resolvedId) != nullptr);
    assert(modelResult.model.resolve(*modelResult.model.resolvedReferences.begin()->first) != nullptr);
    assert(modelResult.model.declaredBy(*modelParsed.program.statements.front()) != nullptr);
    assert(modelResult.model.parametersOf(*modelParsed.program.statements.front()) != nullptr);
    assert(modelResult.model.aggregateMembers.size() == 2);
    for (const auto& aggregate : modelResult.model.aggregateMembers)
        assert(modelResult.model.membersOf(*aggregate.first) != nullptr);

    auto forwardLocalFunction = analyze(
        "fn: main()\n"
        "    later()\n"
        "    fn: later()\n"
        "        log: ready\n");
    assert(forwardLocalFunction.ok());

    auto typedDeclarations = analyze(
        "type: UserId = int\n"
        "struct: User\n"
        "    id: UserId\n"
        "enum: State\n"
        "    Ready\n");
    assert(typedDeclarations.ok());
    bool foundField = false;
    bool foundVariant = false;
    for (const auto& symbol : typedDeclarations.model.symbols) {
        foundField = foundField || symbol.kind == basicc::semantic::SymbolKind::Field;
        foundVariant = foundVariant || symbol.kind == basicc::semantic::SymbolKind::Variant;
    }
    assert(foundField && foundVariant);
    assert(typedDeclarations.model.aggregateMembers.size() == 2);
    for (const auto& aggregate : typedDeclarations.model.aggregateMembers)
        assert(!aggregate.second.empty());

    auto nestedFunctionControl = analyze(
        "loop:\n"
        "    fn: helper()\n"
        "        break\n");
    assert(!nestedFunctionControl.ok());
    assert(nestedFunctionControl.diagnostics.front().message.find("only valid inside a loop") != std::string::npos);

    auto unknownType = analyze("let: value: MissingType = 1\n");
    assert(!unknownType.ok());
    assert(unknownType.diagnostics.front().message.find("Unknown type") != std::string::npos);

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

    // The parser-to-sema entry point preserves parser diagnostics and refuses
    // to analyze a malformed AST.
    basicc::Lexer malformedLexer("let: = 2\n", "malformed.bac");
    auto malformedTokens = malformedLexer.tokenize();
    assert(malformedTokens.ok());
    basicc::parser::Parser malformedParser(std::move(malformedTokens.tokens));
    auto malformedParse = malformedParser.parse();
    assert(!malformedParse.ok());
    basicc::semantic::SemanticAnalyzer malformedAnalyzer;
    auto rejected = malformedAnalyzer.analyze(malformedParse);
    assert(!rejected.ok());
    assert(rejected.diagnostics.size() == malformedParse.diagnostics.size());

    auto scoped = analyze(
        "if: true\n"
        "    let: hidden = 1\n"
        "log(hidden)\n");
    assert(!scoped.ok());
    return 0;
}
