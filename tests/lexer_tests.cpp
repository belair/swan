#include "basicc/Lexer.hpp"

#include <cassert>
#include <string>
#include <vector>

using basicc::TokenKind;

static std::vector<TokenKind> kinds(const basicc::LexResult& result) {
    std::vector<TokenKind> output;
    for (const auto& token : result.tokens) output.push_back(token.kind);
    return output;
}

int main() {
    {
        const std::string source =
            "let: age = 13\n"
            "if: age < 13\n"
            "    log: You are not allowed in this app!\n"
            "else:\n"
            "    log: Welcome!\n";
        basicc::Lexer lexer(source, "indentation.bac");
        const auto result = lexer.tokenize();
        assert(result.ok());
        const auto tokens = kinds(result);
        assert(tokens.front() == TokenKind::KwLet);
        assert(tokens.back() == TokenKind::EndOfFile);
        assert(tokens[0] == TokenKind::KwLet);
        assert(tokens[1] == TokenKind::Colon);
        assert(tokens[3] == TokenKind::Equal);
        assert(tokens[4] == TokenKind::Integer);
        bool sawIndent = false, sawDedent = false;
        for (const auto kind : tokens) {
            sawIndent |= kind == TokenKind::Indent;
            sawDedent |= kind == TokenKind::Dedent;
        }
        assert(sawIndent && sawDedent);
    }

    {
        basicc::Lexer lexer(
            "fn: main()\r\n"
            "    log: \"Hello\\nworld\" // comment\r\n"
            "    return true\r\n");
        const auto result = lexer.tokenize();
        assert(result.ok());
        bool sawFunction = false, sawString = false, sawReturn = false;
        for (const auto& token : result.tokens) {
            sawFunction |= token.kind == TokenKind::KwFn;
            sawReturn |= token.kind == TokenKind::KwReturn;
            if (token.kind == TokenKind::String) {
                sawString = true;
                assert(token.lexeme == "Hello\nworld");
            }
        }
        assert(sawFunction && sawString && sawReturn);
    }

    {
        basicc::Lexer lexer(
            "fn-thread: worker()\n"
            "let: value = 12.5\n"
            "if: value >= 10 && value != 20 || false\n");
        const auto result = lexer.tokenize();
        assert(result.ok());
        const auto tokens = kinds(result);
        assert(tokens[0] == TokenKind::KwFnThread);
        bool sawFloat = false, sawAnd = false, sawOr = false;
        for (const auto kind : tokens) {
            sawFloat |= kind == TokenKind::Float;
            sawAnd |= kind == TokenKind::AndAnd;
            sawOr |= kind == TokenKind::OrOr;
        }
        assert(sawFloat && sawAnd && sawOr);
    }

    {
        basicc::Lexer lexer("if: true\n    let: x = 1\n  let: y = 2\n");
        const auto result = lexer.tokenize();
        assert(!result.ok());
        assert(!result.errors.empty());
    }

    {
        basicc::Lexer lexer("let: text = \"not closed\n");
        const auto result = lexer.tokenize();
        assert(!result.ok());
        assert(result.errors.size() == 1);
        bool sawErrorToken = false;
        for (const auto& token : result.tokens)
            sawErrorToken |= token.kind == TokenKind::Error;
        assert(sawErrorToken);
    }

    {
        basicc::Lexer lexer("let: x = 1 & 2");
        const auto result = lexer.tokenize();
        assert(!result.ok());
        bool sawErrorToken = false;
        for (const auto& token : result.tokens)
            sawErrorToken |= token.kind == TokenKind::Error;
        assert(sawErrorToken);
    }

    return 0;
}
