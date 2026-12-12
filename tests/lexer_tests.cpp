#include "argonc/Lexer.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using argonc::TokenKind;

static void require(bool condition, int line) {
    if (!condition) {
        std::cerr << "lexer test failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) require((condition), __LINE__)

static std::vector<TokenKind> kinds(const argonc::LexResult& result) {
    std::vector<TokenKind> resultKinds;
    for (const auto& token : result.tokens) resultKinds.push_back(token.kind);
    return resultKinds;
}

static void testArgonKeywords() {
    argonc::Lexer lexer(
        "fn return async await let var const struct enum root class if else "
        "match case guard for while in break continue as is upto true false "
        "none pass try init deinit null throw rethrow catch then alloc public "
        "private internal protected bool int float union switch operator extern static inline "
        "thread_fn new cast type namespace export import not final pre post");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    std::vector<std::string> words;
    for (const auto& token : result.tokens) {
        if (token.kind != TokenKind::Newline && token.kind != TokenKind::EndOfFile)
            words.push_back(token.lexeme);
    }
    if (words.size() != 61) std::cerr << "keyword token count: " << words.size() << "\\n";
    CHECK(words.size() == 61);
    CHECK(words.front() == "fn");
    CHECK(words[words.size() - 1] == "post");
    for (const auto& token : result.tokens) {
        if (token.lexeme == "alloc" || token.lexeme == "new" || token.lexeme == "deinit")
            CHECK(token.kind == TokenKind::Identifier);
        if (token.lexeme == "public" || token.lexeme == "private" ||
            token.lexeme == "internal" || token.lexeme == "protected")
            CHECK(token.kind == TokenKind::KwReserved);
    }
}

static void testThreadFunctionKeywordBoundaries() {
    argonc::Lexer lexer("fn-thread thread_fn fn-threaded\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());

    std::vector<const argonc::Token*> tokens;
    for (const auto& token : result.tokens) {
        if (token.kind != TokenKind::Newline && token.kind != TokenKind::EndOfFile)
            tokens.push_back(&token);
    }
    CHECK(tokens.size() == 5);
    CHECK(tokens[0]->kind == TokenKind::KwFnThread);
    CHECK(tokens[1]->kind == TokenKind::KwFnThread);
    CHECK(tokens[2]->kind == TokenKind::KwFn);
    CHECK(tokens[3]->kind == TokenKind::Minus);
    CHECK(tokens[4]->kind == TokenKind::Identifier);
    CHECK(tokens[4]->lexeme == "threaded");
}

static void testIndentationAndNewlines() {
    argonc::Lexer lexer(
        "fn main()\n"
        "    let count int = 1\n"
        "    if count > 0\n"
        "        print(count)\n"
        "    else\n"
        "        pass\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    std::size_t indents = 0;
    std::size_t dedents = 0;
    for (const auto& token : result.tokens) {
        indents += token.kind == TokenKind::Indent;
        dedents += token.kind == TokenKind::Dedent;
    }
    CHECK(indents == 3);
    CHECK(dedents == 3);
}

static void testWhitespaceTypeAnnotationsAndOperators() {
    argonc::Lexer lexer(
        "let age int = 13\n"
        "fn add(a int, b int) -> int\n"
        "    return a + b * 2\n"
        "for index in 0 upto 10\n"
        "    age += index\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    const auto tokens = kinds(result);
    CHECK(tokens.front() == TokenKind::KwLet);
    bool sawArrow = false;
    bool sawUpto = false;
    bool sawIndent = false;
    for (const auto kind : tokens) {
        sawArrow |= kind == TokenKind::Arrow;
        sawUpto |= kind == TokenKind::KwUpto;
        sawIndent |= kind == TokenKind::Indent;
    }
    CHECK(sawArrow && sawUpto && sawIndent);
}

static void testFalseAliasesAndNull() {
    argonc::Lexer lexer("true false none ? null\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    const auto tokens = kinds(result);
    CHECK(tokens[0] == TokenKind::KwTrue);
    CHECK(tokens[1] == TokenKind::KwFalse);
    CHECK(tokens[2] == TokenKind::KwFalse);
    CHECK(tokens[3] == TokenKind::Question);
    CHECK(tokens[4] == TokenKind::KwNull);
}

static void testColonAndBracesAreRejected() {
    argonc::Lexer colon("fn: main()");
    const auto colonResult = colon.tokenize();
    CHECK(!colonResult.ok());
    CHECK(!colonResult.errors.empty());

    argonc::Lexer braces("fn main() { }");
    const auto braceResult = braces.tokenize();
    CHECK(!braceResult.ok());
    CHECK(braceResult.errors.size() == 2);
}

static void testArraysAndNestedCalls() {
    argonc::Lexer lexer("let values = [1, [2, 3], item[0]]\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    std::size_t leftBrackets = 0;
    std::size_t rightBrackets = 0;
    for (const auto& token : result.tokens) {
        leftBrackets += token.kind == TokenKind::LeftBracket;
        rightBrackets += token.kind == TokenKind::RightBracket;
    }
    CHECK(leftBrackets == 3 && rightBrackets == 3);
}

static void testMalformedInputAndUtf8() {
    argonc::Lexer number("let value = 1__2\n");
    CHECK(!number.tokenize().ok());

    std::string invalid = "let value = ";
    invalid.push_back(static_cast<char>(0xC3));
    argonc::Lexer utf8(invalid);
    CHECK(!utf8.tokenize().ok());
}

static void testEmptyAndFinalDedent() {
    argonc::Lexer empty("");
    const auto emptyResult = empty.tokenize();
    CHECK(emptyResult.ok());
    CHECK(emptyResult.tokens.size() == 1);
    CHECK(emptyResult.tokens.front().kind == TokenKind::EndOfFile);

    argonc::Lexer nested("if true\n    if true\n        pass");
    const auto nestedResult = nested.tokenize();
    CHECK(nestedResult.ok());
    CHECK(nestedResult.tokens.back().kind == TokenKind::EndOfFile);
    CHECK(nestedResult.tokens[nestedResult.tokens.size() - 2].kind == TokenKind::Dedent);
}

static void testUnterminatedMultilineBlockCommentTokenOrder() {
    argonc::Lexer lexer("|/*\n");
    const auto result = lexer.tokenize();
    CHECK(!result.ok());
    CHECK(!result.errors.empty());
    CHECK(result.errors.front().message == "unterminated block comment");
    CHECK(result.errors.front().location.offset == 1);

    std::size_t previousOffset = 0;
    for (const auto& token : result.tokens) {
        CHECK(token.location.offset >= previousOffset);
        CHECK(token.endLocation.offset >= token.location.offset);
        previousOffset = token.location.offset;
    }
    CHECK(result.tokens.back().kind == TokenKind::EndOfFile);
}

int main() {
    testArgonKeywords();
    testThreadFunctionKeywordBoundaries();
    testIndentationAndNewlines();
    testWhitespaceTypeAnnotationsAndOperators();
    testFalseAliasesAndNull();
    testColonAndBracesAreRejected();
    testArraysAndNestedCalls();
    testMalformedInputAndUtf8();
    testEmptyAndFinalDedent();
    testUnterminatedMultilineBlockCommentTokenOrder();
    return 0;
}