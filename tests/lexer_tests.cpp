#include "basicc/Lexer.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using basicc::TokenKind;

static void require(bool condition, int line) {
    if (!condition) {
        std::cerr << "lexer test failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) require((condition), __LINE__)

static std::vector<TokenKind> kinds(const basicc::LexResult& result) {
    std::vector<TokenKind> resultKinds;
    for (const auto& token : result.tokens) resultKinds.push_back(token.kind);
    return resultKinds;
}

static void testSwanKeywords() {
    basicc::Lexer lexer(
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
    basicc::Lexer lexer("fn-thread thread_fn fn-threaded\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());

    std::vector<const basicc::Token*> tokens;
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
    basicc::Lexer lexer(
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
    basicc::Lexer lexer(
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
    basicc::Lexer lexer("true false none ? null\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    const auto tokens = kinds(result);
    CHECK(tokens[0] == TokenKind::KwTrue);
    CHECK(tokens[1] == TokenKind::KwFalse);
    CHECK(tokens[2] == TokenKind::KwFalse);
    CHECK(tokens[3] == TokenKind::Question);
    CHECK(tokens[4] == TokenKind::KwNull);
}

static void testSwanUiMarkers() {
    basicc::Lexer lexer(
        "#state(0) #binding(1) #query(\"users\") @tap @drag # ordinary comment\n");
    const auto result = lexer.tokenize();
    CHECK(result.ok());
    const auto tokens = kinds(result);
    CHECK(tokens[0] == TokenKind::Hash);
    CHECK(tokens[1] == TokenKind::Identifier);
    CHECK(tokens[2] == TokenKind::LeftParen);
    CHECK(tokens[5] == TokenKind::Hash);
    CHECK(tokens[6] == TokenKind::Identifier);
    CHECK(tokens[10] == TokenKind::Hash);
    CHECK(tokens[11] == TokenKind::Identifier);
    CHECK(tokens[15] == TokenKind::At);
    CHECK(tokens[16] == TokenKind::Identifier);
    CHECK(tokens[17] == TokenKind::At);
    CHECK(tokens[18] == TokenKind::Identifier);
}
static void testColonAndBracesAreRejected() {
    basicc::Lexer colon("fn: main()");
    const auto colonResult = colon.tokenize();
    CHECK(!colonResult.ok());
    CHECK(!colonResult.errors.empty());

    basicc::Lexer braces("fn main() { }");
    const auto braceResult = braces.tokenize();
    CHECK(!braceResult.ok());
    CHECK(braceResult.errors.size() == 2);
}

static void testArraysAndNestedCalls() {
    basicc::Lexer lexer("let values = [1, [2, 3], item[0]]\n");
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
    basicc::Lexer number("let value = 1__2\n");
    CHECK(!number.tokenize().ok());

    std::string invalid = "let value = ";
    invalid.push_back(static_cast<char>(0xC3));
    basicc::Lexer utf8(invalid);
    CHECK(!utf8.tokenize().ok());
}

static void testEmptyAndFinalDedent() {
    basicc::Lexer empty("");
    const auto emptyResult = empty.tokenize();
    CHECK(emptyResult.ok());
    CHECK(emptyResult.tokens.size() == 1);
    CHECK(emptyResult.tokens.front().kind == TokenKind::EndOfFile);

    basicc::Lexer nested("if true\n    if true\n        pass");
    const auto nestedResult = nested.tokenize();
    CHECK(nestedResult.ok());
    CHECK(nestedResult.tokens.back().kind == TokenKind::EndOfFile);
    CHECK(nestedResult.tokens[nestedResult.tokens.size() - 2].kind == TokenKind::Dedent);
}

int main() {
    testSwanKeywords();
    testThreadFunctionKeywordBoundaries();
    testIndentationAndNewlines();
    testWhitespaceTypeAnnotationsAndOperators();
    testFalseAliasesAndNull();
    testColonAndBracesAreRejected();
    testSwanUiMarkers();
    testArraysAndNestedCalls();
    testMalformedInputAndUtf8();
    testEmptyAndFinalDedent();
    return 0;
}