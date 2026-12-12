#include "argonc/semantic/MacroExpansion.hpp"
#include "argonc/Lexer.hpp"
#include "argonc/parser/Parser.hpp"

#include <cassert>
#include <string>

int main() {
    using namespace argonc;
    const auto lex = [](const std::string& source) {
        Lexer lexer(source);
        auto result = lexer.tokenize();
        assert(result.ok());
        return result.tokens;
    };

    macro::Expander expander;
    auto expanded = expander.expand(lex(
        "macro twice($x)\n"
        "    $x + $x\n"
        "let value = twice!(21)\n"));
    assert(expanded.ok());
    assert(expanded.tokens.size() == 8);
    assert(expanded.tokens[0].kind == TokenKind::KwLet);
    assert(expanded.tokens[3].kind == TokenKind::Integer);
    assert(expanded.tokens[3].lexeme == "21");
    assert(expanded.tokens[4].kind == TokenKind::Plus);
    assert(expanded.tokens[5].lexeme == "21");
    assert(expanded.tokens.back().kind == TokenKind::EndOfFile);
    parser::Parser expandedParser(expanded.tokens);
    const auto parsedExpansion = expandedParser.parse();
    assert(parsedExpansion.ok());
    assert(parsedExpansion.program.statements.size() == 1);

    auto nested = expander.expand(lex(
        "macro add($a, $b)\n"
        "    $a + $b\n"
        "macro inc($x)\n"
        "    add!($x, 1)\n"
        "let value = inc!(4)\n"));
    assert(nested.ok());
    assert(nested.tokens.size() == 8);
    assert(nested.tokens[3].lexeme == "4");
    assert(nested.tokens[5].lexeme == "1");

    auto nestedSameMacro = expander.expand(lex(
        "macro identity($x)\n"
        "    $x\n"
        "let value = identity!(identity!(7))\n"));
    assert(nestedSameMacro.ok());
    assert(nestedSameMacro.tokens[3].lexeme == "7");

    auto trailingComma = expander.expand(lex(
        "macro pair($a, $b)\n"
        "    ($a, $b)\n"
        "let value = pair!(1, 2,)\n"));
    assert(trailingComma.ok());

    auto wrongArity = expander.expand(lex(
        "macro one($x)\n"
        "    $x\n"
        "one!(1, 2)\n"));
    assert(!wrongArity.ok());

    auto recursive = expander.expand(lex(
        "macro recur($x)\n"
        "    recur!($x)\n"
        "recur!(1)\n"));
    assert(!recursive.ok());

    auto duplicate = expander.expand(lex(
        "macro m($x)\n"
        "    $x\n"
        "macro m($y)\n"
        "    $y\n"));
    assert(!duplicate.ok());

    auto unknownPlaceholder = expander.expand(lex(
        "macro bad($x)\n"
        "    $missing\n"));
    assert(!unknownPlaceholder.ok());

    macro::ExpansionLimits tinyOutput;
    tinyOutput.maxExpandedTokens = 1;
    auto oversized = macro::Expander(tinyOutput).expand(lex(
        "macro duplicate($x)\n"
        "    $x $x\n"
        "duplicate!(1)\n"));
    assert(!oversized.ok());

    macro::ExpansionLimits shallow;
    shallow.maxDepth = 1;
    auto tooDeep = macro::Expander(shallow).expand(lex(
        "macro first($x)\n"
        "    second!($x)\n"
        "macro second($x)\n"
        "    third!($x)\n"
        "macro third($x)\n"
        "    $x\n"
        "first!(1)\n"));
    assert(!tooDeep.ok());

    auto ordinaryIdentifier = expander.expand(lex(
        "fn macro()\n"
        "    return 1\n"));
    assert(ordinaryIdentifier.ok());
    assert(ordinaryIdentifier.tokens.front().kind == TokenKind::KwFn);

    return 0;
}
