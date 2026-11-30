#include "basicc/Lexer.hpp"

#include <cstdlib>
#include <string>
#include <vector>

using basicc::TokenKind;

static void require(bool condition) {
    if (!condition) std::abort();
}

static std::vector<TokenKind> kinds(const basicc::LexResult& result) {
    std::vector<TokenKind> output;
    for (const auto& token : result.tokens) output.push_back(token.kind);
    return output;
}

static void testBasicCExampleAndIndentation() {
    const std::string source =
        "let: age = 13\n"
        "if: age < 13\n"
        "    log: You are not allowed in this app!\n"
        "else:\n"
        "    log: Welcome!\n";
    basicc::Lexer lexer(source, "indentation.bac");
    const auto result = lexer.tokenize();
    require(result.ok());
    const auto tokens = kinds(result);
    require(tokens.front() == TokenKind::KwLet);
    require(tokens.back() == TokenKind::EndOfFile);
    require(tokens[0] == TokenKind::KwLet);
    require(tokens[1] == TokenKind::Colon);
    require(tokens[3] == TokenKind::Equal);
    require(tokens[4] == TokenKind::Integer);

    bool sawIndent = false;
    bool sawDedent = false;
    for (const auto kind : tokens) {
        sawIndent |= kind == TokenKind::Indent;
        sawDedent |= kind == TokenKind::Dedent;
    }
    require(sawIndent && sawDedent);
}

static void testEveryReservedKeyword() {
    const std::string source =
        "fn fn-thread import struct enum type export let var const extern "
        "if else while for in loop block guard match return break continue "
        "null self true false from upto";
    basicc::Lexer lexer(source);
    const auto result = lexer.tokenize();
    require(result.ok());

    const std::vector<TokenKind> expected = {
        TokenKind::KwFn, TokenKind::KwFnThread, TokenKind::KwImport,
        TokenKind::KwStruct, TokenKind::KwEnum, TokenKind::KwType,
        TokenKind::KwExport, TokenKind::KwLet, TokenKind::KwVar,
        TokenKind::KwConst, TokenKind::KwExtern, TokenKind::KwIf,
        TokenKind::KwElse, TokenKind::KwWhile, TokenKind::KwFor,
        TokenKind::KwIn, TokenKind::KwLoop, TokenKind::KwBlock,
        TokenKind::KwGuard, TokenKind::KwMatch, TokenKind::KwReturn,
        TokenKind::KwBreak, TokenKind::KwContinue, TokenKind::KwNull,
        TokenKind::KwSelf, TokenKind::KwTrue, TokenKind::KwFalse,
        TokenKind::KwFrom, TokenKind::KwUpto, TokenKind::Newline,
        TokenKind::EndOfFile
    };
    require(kinds(result) == expected);
}

static void testOperatorsAndPunctuation() {
    basicc::Lexer lexer(": , . ( ) [ ] { } + - * / % = == ! != < <= > >= && || ->");
    const auto result = lexer.tokenize();
    require(result.ok());

    const std::vector<TokenKind> expected = {
        TokenKind::Colon, TokenKind::Comma, TokenKind::Dot,
        TokenKind::LeftParen, TokenKind::RightParen,
        TokenKind::LeftBracket, TokenKind::RightBracket,
        TokenKind::LeftBrace, TokenKind::RightBrace,
        TokenKind::Plus, TokenKind::Minus, TokenKind::Star,
        TokenKind::Slash, TokenKind::Percent, TokenKind::Equal,
        TokenKind::EqualEqual, TokenKind::Bang, TokenKind::BangEqual,
        TokenKind::Less, TokenKind::LessEqual, TokenKind::Greater,
        TokenKind::GreaterEqual, TokenKind::AndAnd, TokenKind::OrOr,
        TokenKind::Arrow, TokenKind::Newline, TokenKind::EndOfFile
    };
    require(kinds(result) == expected);
}

static void testStringsCommentsAndNewlines() {
    basicc::Lexer lexer(
        "fn: main()\r\n"
        "    log: \"Hello\\nworld\" // line comment\r\n"
        "    # full-line comment\r\n"
        "    return true\r\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool sawFunction = false;
    bool sawString = false;
    bool sawReturn = false;
    for (const auto& token : result.tokens) {
        sawFunction |= token.kind == TokenKind::KwFn;
        sawReturn |= token.kind == TokenKind::KwReturn;
        if (token.kind == TokenKind::String) {
            sawString = true;
            require(token.lexeme == "Hello\nworld");
        }
    }
    require(sawFunction && sawString && sawReturn);
}

static void testNumericTokens() {
    basicc::Lexer lexer("let: whole = 42\nlet: decimal = 12.5\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool sawInteger = false;
    bool sawFloat = false;
    for (const auto& token : result.tokens) {
        sawInteger |= token.kind == TokenKind::Integer && token.lexeme == "42";
        sawFloat |= token.kind == TokenKind::Float && token.lexeme == "12.5";
    }
    require(sawInteger && sawFloat);
}

static void testLocations() {
    basicc::Lexer lexer("let: value = 1\n    log: done\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool foundLog = false;
    for (const auto& token : result.tokens) {
        if (token.lexeme == "log") {
            foundLog = true;
            require(token.location.line == 2);
            require(token.location.column == 5);
            require(token.location.offset == 19);
        }
    }
    require(foundLog);
}

static void testBlankAndCommentIndentationIsIgnored() {
    basicc::Lexer lexer(
        "if: true\n"
        " \t# mixed whitespace on a comment-only line\n"
        "    let: value = 1\n");
    const auto result = lexer.tokenize();
    require(result.ok());
}

static void testInvalidIndentation() {
    basicc::Lexer lexer("if: true\n    let: x = 1\n  let: y = 2\n");
    const auto result = lexer.tokenize();
    require(!result.ok());
    require(!result.errors.empty());
}

static void testUnterminatedString() {
    basicc::Lexer lexer("let: text = \"not closed\n", "broken.bac");
    const auto result = lexer.tokenize();
    require(!result.ok());
    require(result.errors.size() == 1);
    require(result.errors.front().filename == "broken.bac");
    bool preservedInvalidText = false;
    for (const auto& token : result.tokens) {
        if (token.kind == TokenKind::Error) {
            preservedInvalidText = token.lexeme == "\\"not closed";
        }
    }
    require(preservedInvalidText);

    bool sawErrorToken = false;
    for (const auto& token : result.tokens)
        sawErrorToken |= token.kind == TokenKind::Error;
    require(sawErrorToken);
}

static void testInvalidOperator() {
    basicc::Lexer lexer("let: x = 1 & 2");
    const auto result = lexer.tokenize();
    require(!result.ok());

    bool sawErrorToken = false;
    for (const auto& token : result.tokens)
        sawErrorToken |= token.kind == TokenKind::Error;
    require(sawErrorToken);
}

static void testEmptyAndNoFinalNewline() {
    basicc::Lexer emptyLexer("");
    const auto empty = emptyLexer.tokenize();
    require(empty.ok());
    require(empty.tokens.size() == 1);
    require(empty.tokens.front().kind == TokenKind::EndOfFile);

    basicc::Lexer noNewlineLexer("let: x = 1");
    const auto noNewline = noNewlineLexer.tokenize();
    require(noNewline.ok());
    require(noNewline.tokens.back().kind == TokenKind::EndOfFile);
    require(noNewline.tokens[noNewline.tokens.size() - 2].kind ==
           TokenKind::Newline);
}

int main() {
    testBasicCExampleAndIndentation();
    testEveryReservedKeyword();
    testOperatorsAndPunctuation();
    testStringsCommentsAndNewlines();
    testNumericTokens();
    testLocations();
    testBlankAndCommentIndentationIsIgnored();
    testInvalidIndentation();
    testUnterminatedString();
    testInvalidOperator();
    testEmptyAndNoFinalNewline();
    return 0;
}
