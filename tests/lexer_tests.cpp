#include "basicc/Lexer.hpp"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using basicc::TokenKind;
static void requireAt(bool condition, int line) {
    if (!condition) {
        std::cerr << "lexer test assertion failed at line " << line << '\n';
        std::abort();
    }
}
#define require(condition) requireAt((condition), __LINE__)
static std::vector<TokenKind> kinds(const basicc::LexResult& result) {
    std::vector<TokenKind> output;
    for (const auto& token : result.tokens) output.push_back(token.kind);
    return output;
}
static void testBasicCExampleAndIndentation() {
    const std::string source = "let: age = 13\nif: age < 13\n    log: You are not allowed in this app!\nelse:\n    log: Welcome!\n";
    basicc::Lexer lexer(source, "indentation.bac");
    const auto result = lexer.tokenize();
    require(result.ok());
    const auto tokens = kinds(result);
    require(tokens.front() == TokenKind::KwLet && tokens.back() == TokenKind::EndOfFile);
    require(tokens[0] == TokenKind::KwLet && tokens[1] == TokenKind::Colon);
    require(tokens[3] == TokenKind::Equal && tokens[4] == TokenKind::Integer);
    bool indent = false, dedent = false;
    for (const auto kind : tokens) { indent |= kind == TokenKind::Indent; dedent |= kind == TokenKind::Dedent; }
    require(indent && dedent);
}
static void testEveryReservedKeyword() {
    basicc::Lexer lexer("fn fn-thread import struct enum type export let var const extern if else while for in loop block guard match return break continue null self true false from upto");
    const auto result = lexer.tokenize();
    const std::vector<TokenKind> expected = {
        TokenKind::KwFn,TokenKind::KwFnThread,TokenKind::KwImport,TokenKind::KwStruct,TokenKind::KwEnum,TokenKind::KwType,TokenKind::KwExport,TokenKind::KwLet,TokenKind::KwVar,TokenKind::KwConst,TokenKind::KwExtern,TokenKind::KwIf,TokenKind::KwElse,TokenKind::KwWhile,TokenKind::KwFor,TokenKind::KwIn,TokenKind::KwLoop,TokenKind::KwBlock,TokenKind::KwGuard,TokenKind::KwMatch,TokenKind::KwReturn,TokenKind::KwBreak,TokenKind::KwContinue,TokenKind::KwNull,TokenKind::KwSelf,TokenKind::KwTrue,TokenKind::KwFalse,TokenKind::KwFrom,TokenKind::KwUpto,TokenKind::Newline,TokenKind::EndOfFile
    };
    require(result.ok() && kinds(result) == expected);
}
static void testOperatorsAndPunctuation() {
    basicc::Lexer lexer(": , . ( ) [ ] { } + - * / % = == ! != < <= > >= && || ->");
    const auto result = lexer.tokenize();
    const std::vector<TokenKind> expected = {
        TokenKind::Colon,TokenKind::Comma,TokenKind::Dot,TokenKind::LeftParen,TokenKind::RightParen,TokenKind::LeftBracket,TokenKind::RightBracket,TokenKind::LeftBrace,TokenKind::RightBrace,TokenKind::Plus,TokenKind::Minus,TokenKind::Star,TokenKind::Slash,TokenKind::Percent,TokenKind::Equal,TokenKind::EqualEqual,TokenKind::Bang,TokenKind::BangEqual,TokenKind::Less,TokenKind::LessEqual,TokenKind::Greater,TokenKind::GreaterEqual,TokenKind::AndAnd,TokenKind::OrOr,TokenKind::Arrow,TokenKind::Newline,TokenKind::EndOfFile
    };
    require(result.ok() && kinds(result) == expected);
}
static void testStringsCommentsAndNewlines() {
    basicc::Lexer lexer("fn: main()\r\n    log: \"Hello\\nworld\" // line comment\r\n    # full-line comment\r\n    return true\r\n");
    const auto result = lexer.tokenize();
    bool fn=false, str=false, ret=false;
    for (const auto& token : result.tokens) {
        fn |= token.kind == TokenKind::KwFn; ret |= token.kind == TokenKind::KwReturn;
        if (token.kind == TokenKind::String) { str=true; require(token.lexeme == "Hello\nworld"); }
    }
    require(result.ok() && fn && str && ret);
}
static void testNumericTokens() {
    basicc::Lexer lexer("let: whole = 42\nlet: decimal = 12.5\n");
    const auto result=lexer.tokenize(); bool integer=false, floating=false;
    for(const auto& t:result.tokens){integer|=t.kind==TokenKind::Integer&&t.lexeme=="42";floating|=t.kind==TokenKind::Float&&t.lexeme=="12.5";}
    require(result.ok()&&integer&&floating);
}
static void testLocations() {
    basicc::Lexer lexer("let: value = 1\n    log: done\n"); const auto result=lexer.tokenize(); bool found=false;
    for(const auto& t:result.tokens)if(t.lexeme=="log"){found=true;require(t.location.line==2&&t.location.column==5&&t.location.offset==19);}
    require(result.ok()&&found);
}
static void testBlankAndCommentIndentationIsIgnored() {
    basicc::Lexer lexer("if: true\n \t# mixed whitespace on a comment-only line\n    let: value = 1\n");
    require(lexer.tokenize().ok());
}
static void testInvalidIndentation() {
    basicc::Lexer lexer("if: true\n    let: x = 1\n  let: y = 2\n"); const auto result=lexer.tokenize();
    require(!result.ok()&&!result.errors.empty());
}
static void testUnterminatedString() {
    basicc::Lexer lexer("let: text = \"not closed\n","broken.bac"); const auto result=lexer.tokenize();
    require(!result.ok()&&result.errors.size()==1&&result.errors.front().filename=="broken.bac");
    bool preserved=false; for(const auto& t:result.tokens)if(t.kind==TokenKind::Error)preserved=t.lexeme=="\"not closed";
    require(preserved);
}
static void testInvalidOperator() {
    basicc::Lexer lexer("let: x = 1 @ 2"); const auto result=lexer.tokenize(); bool error=false;
    for(const auto& t:result.tokens)error|=t.kind==TokenKind::Error;
    require(!result.ok()&&error);
}
static void testAsciiIdentifiersAndFnThreadBoundary() {
    basicc::Lexer lexer("fn-thread fn-threaded fn_thread _name name2"); const auto result=lexer.tokenize();
    require(result.ok());
    require(result.tokens[0].kind == TokenKind::KwFnThread);
    // The longer spelling is tokenized as the keyword, minus, and identifier.
    require(result.tokens[1].kind == TokenKind::KwFn);
    require(result.tokens[2].kind == TokenKind::Minus);
    require(result.tokens[3].kind == TokenKind::Identifier);
    require(result.tokens[3].lexeme == "threaded");
    require(result.tokens[4].kind == TokenKind::Identifier);
    require(result.tokens[5].kind == TokenKind::Identifier);
    const std::string nonAscii=std::string("caf")+char(0xC3)+char(0xA9);
    basicc::Lexer unicode(nonAscii); const auto validUnicode=unicode.tokenize();
    require(validUnicode.ok());
    require(validUnicode.tokens.front().kind == TokenKind::Identifier);
    require(validUnicode.tokens.front().lexeme == nonAscii);
}
static void testUnknownEscapeIsDiagnosed() {
    basicc::Lexer lexer("let: text = \"bad\\q\""); const auto result=lexer.tokenize();
    require(!result.ok()&&result.errors.size()==1);
    require(result.tokens[4].kind==TokenKind::String&&result.tokens[4].lexeme=="badq");
}
static void testRepeatedTokenizationIsStable() {
    basicc::Lexer lexer("let: x = 1\n"); const auto a=lexer.tokenize(), b=lexer.tokenize();
    require(kinds(a)==kinds(b)&&a.tokens.size()==b.tokens.size());
    for(std::size_t i=0;i<a.tokens.size();++i) {
        require(a.tokens[i].lexeme==b.tokens[i].lexeme);
        require(a.tokens[i].location.offset==b.tokens[i].location.offset);
        require(a.tokens[i].location.line==b.tokens[i].location.line);
        require(a.tokens[i].location.column==b.tokens[i].location.column);
    }
}
static void testStandaloneCarriageReturnLineEndings() {
    basicc::Lexer lexer("let: first = 1\rlet: second = 2\r    log: done\r");
    const auto result = lexer.tokenize();
    require(result.ok());
    std::size_t newlines = 0;
    bool secondOnLineTwo = false;
    bool logOnLineThree = false;
    for (const auto& token : result.tokens) {
        if (token.kind == TokenKind::Newline) ++newlines;
        if (token.lexeme == "second")
            secondOnLineTwo = token.location.line == 2 && token.location.column == 6;
        if (token.lexeme == "log")
            logOnLineThree = token.location.line == 3 && token.location.column == 5;
    }
    require(newlines == 3);
    require(secondOnLineTwo && logOnLineThree);
}

static void testIncrementalLookaheadAndCheckpoint() {
    basicc::Lexer lexer("if: true\n    log: ready\n");
    require(lexer.peekNextToken().kind == TokenKind::KwIf);
    require(lexer.peekNextToken().lexeme == "if");
    const auto checkpoint = lexer.saveState();
    const auto first = lexer.nextToken();
    require(first.kind == TokenKind::KwIf && first.lexeme == "if");
    require(lexer.nextToken().kind == TokenKind::Colon);
    lexer.restoreState(checkpoint);
    const auto replayed = lexer.nextToken();
    require(replayed.kind == first.kind && replayed.lexeme == first.lexeme);
    require(replayed.location.offset == first.location.offset);
    bool sawIndent = false, sawDedent = false;
    for (;;) {
        const auto token = lexer.nextToken();
        sawIndent |= token.kind == TokenKind::Indent;
        sawDedent |= token.kind == TokenKind::Dedent;
        if (token.kind == TokenKind::EndOfFile) break;
    }
    require(sawIndent && sawDedent);
}

static void testTokenizeAfterIncrementalUseResets() {
    basicc::Lexer lexer("let: x = 1\n");
    require(lexer.nextToken().kind == TokenKind::KwLet);
    const auto batch = lexer.tokenize();
    require(batch.ok() && batch.tokens.front().kind == TokenKind::KwLet);
    require(batch.tokens.back().kind == TokenKind::EndOfFile);
}

static void testEmptyAndNoFinalNewline() {
    basicc::Lexer empty(""); const auto a=empty.tokenize();
    require(a.ok()&&a.tokens.size()==1&&a.tokens.front().kind==TokenKind::EndOfFile);
    basicc::Lexer noNewline("let: x = 1"); const auto b=noNewline.tokenize();
    require(b.ok()&&b.tokens.back().kind==TokenKind::EndOfFile);
    require(b.tokens[b.tokens.size()-2].kind==TokenKind::Newline);
}

static void testCheckpointCannotCrossSourceInstances() {
    basicc::Lexer original("let: value = 1");
    const auto checkpoint = original.saveState();

    basicc::Lexer differentSource("let: other = 2");
    bool rejected = false;
    try {
        differentSource.restoreState(checkpoint);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }

    require(rejected);
}

static void testCheckpointRejectsCorruptIndentationStack() {
    basicc::Lexer lexer("if: true\\n    log: ready\\n");
    auto checkpoint = lexer.saveState();
    checkpoint.indentation = {0, 4, 2};

    bool rejected = false;
    try {
        lexer.restoreState(checkpoint);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }

    require(rejected);
}

static void testUnknownEscapeDiagnosticPointsAtEscape() {
    basicc::Lexer lexer("\"bad\\q\"");
    const auto result = lexer.tokenize();

    require(!result.ok());
    require(result.errors.size() == 1);
    require(result.errors.front().location.line == 1);
    require(result.errors.front().location.column == 5);
    require(result.errors.front().location.offset == 4);
}


static void testArrayAndNestedArrayTokenization() {
    basicc::Lexer lexer("let: values = [1, 2, [3, 4], names[0]]");
    const auto result = lexer.tokenize();
    require(result.ok());

    const std::vector<TokenKind> expected = {
        TokenKind::KwLet, TokenKind::Colon, TokenKind::Identifier, TokenKind::Equal,
        TokenKind::LeftBracket, TokenKind::Integer, TokenKind::Comma, TokenKind::Integer,
        TokenKind::Comma, TokenKind::LeftBracket, TokenKind::Integer, TokenKind::Comma,
        TokenKind::Integer, TokenKind::RightBracket, TokenKind::Comma,
        TokenKind::Identifier, TokenKind::LeftBracket, TokenKind::Integer,
        TokenKind::RightBracket, TokenKind::RightBracket, TokenKind::Newline,
        TokenKind::EndOfFile
    };
    require(kinds(result) == expected);
}

static void testDelimiterDiagnostics() {
    basicc::Lexer missingClose("[1, [2, 3]");
    const auto missing = missingClose.tokenize();
    require(!missing.ok());
    require(missing.errors.size() == 1);
    require(missing.errors.front().message.find("unclosed opening bracket") != std::string::npos);

    basicc::Lexer extraClose("[1, 2]]");
    const auto extra = extraClose.tokenize();
    require(!extra.ok());
    require(extra.errors.size() == 1);
    bool emittedErrorToken = false;
    for (const auto& token : extra.tokens) emittedErrorToken |= token.kind == TokenKind::Error;
    require(emittedErrorToken);

    basicc::Lexer wrongClose("(1, 2]");
    const auto wrong = wrongClose.tokenize();
    require(!wrong.ok());
    require(wrong.errors.size() == 2);
}


static void testCheckpointPreservesOpenArrayDelimiters() {
    basicc::Lexer lexer("[1, 2]");
    require(lexer.nextToken().kind == TokenKind::LeftBracket);
    const auto checkpoint = lexer.saveState();
    require(lexer.nextToken().kind == TokenKind::Integer);
    lexer.restoreState(checkpoint);
    require(lexer.nextToken().kind == TokenKind::Integer);
    require(lexer.nextToken().kind == TokenKind::Comma);
    require(lexer.tokenize().ok());
}


static void testMultilineArraysIgnoreInternalIndentation() {
    basicc::Lexer lexer(
        "let: values = [\n"
        "    1,\n"
        "    [2, 3],\n"
        "    4\n"
        "]\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    std::size_t newlines = 0;
    std::size_t indents = 0;
    std::size_t dedents = 0;
    for (const auto& token : result.tokens) {
        newlines += token.kind == TokenKind::Newline;
        indents += token.kind == TokenKind::Indent;
        dedents += token.kind == TokenKind::Dedent;
    }
    require(newlines == 1);
    require(indents == 0);
    require(dedents == 0);
}


static void testAdvancedNumericLiterals() {
    basicc::Lexer lexer(
        "let: hex = 0xCA_FE\n"
        "let: binary = 0b1010_0101\n"
        "let: octal = 0o755\n"
        "let: large = 1_000_000\n"
        "let: exponent = 6.02e+23\n"
        "let: small = .5e-2\n"
        "let: trailing = 42.\n"
        "let: hexFloat = 0x1.fp3\n"
        "let: hexFraction = 0x.8p0\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool hex = false;
    bool binary = false;
    bool octal = false;
    bool large = false;
    bool exponent = false;
    bool small = false;
    bool trailing = false;
    bool hexFloat = false;
    bool hexFraction = false;
    for (const auto& token : result.tokens) {
        hex |= token.kind == TokenKind::Integer && token.lexeme == "0xCA_FE";
        binary |= token.kind == TokenKind::Integer && token.lexeme == "0b1010_0101";
        octal |= token.kind == TokenKind::Integer && token.lexeme == "0o755";
        large |= token.kind == TokenKind::Integer && token.lexeme == "1_000_000";
        exponent |= token.kind == TokenKind::Float && token.lexeme == "6.02e+23";
        small |= token.kind == TokenKind::Float && token.lexeme == ".5e-2";
        trailing |= token.kind == TokenKind::Float && token.lexeme == "42.";
        hexFloat |= token.kind == TokenKind::Float && token.lexeme == "0x1.fp3";
        hexFraction |= token.kind == TokenKind::Float && token.lexeme == "0x.8p0";
    }
    require(hex && binary && octal && large && exponent && small && trailing && hexFloat && hexFraction);
}

static void testMalformedNumericLiterals() {
    basicc::Lexer lexer(
        "let: a = 0x\n"
        "let: b = 1__2\n"
        "let: c = 3e+\n"
        "let: d = 123abc\n"
        "let: e = 0x_1.2p3\n");
    const auto result = lexer.tokenize();
    require(!result.ok());
    require(result.errors.size() == 5);
    std::size_t errorTokens = 0;
    for (const auto& token : result.tokens) errorTokens += token.kind == TokenKind::Error;
    require(errorTokens == 5);
}

static void testNestedBlockComments() {
    basicc::Lexer lexer(
        "let: first = 1\n"
        "/* outer comment\n"
        "   /* nested comment */\n"
        "   end outer */\n"
        "let: second = 2\n");
    const auto result = lexer.tokenize();
    require(result.ok());
    std::size_t identifiers = 0;
    for (const auto& token : result.tokens) {
        if (token.kind == TokenKind::Identifier &&
            (token.lexeme == "first" || token.lexeme == "second")) {
            ++identifiers;
        }
    }
    require(identifiers == 2);
}

static void testUnterminatedBlockComment() {
    basicc::Lexer lexer("let: value = 1\n/* never closed");
    const auto result = lexer.tokenize();
    require(!result.ok());
    require(result.errors.size() == 1);
    require(result.errors.front().message == "unterminated block comment");
}


static void testRawAndMultilineStrings() {
    basicc::Lexer lexer(R"BAC(let: raw = r#"raw \n text"#
let: multi = """first
second"""
)BAC");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool raw = false;
    bool multiline = false;
    for (const auto& token : result.tokens) {
        if (token.kind != TokenKind::String) continue;
        raw |= token.lexeme == R"(raw \n text)";
        multiline |= token.lexeme == "first\nsecond";
    }
    require(raw && multiline);
}

static void testUnterminatedRawAndMultilineStrings() {
    basicc::Lexer raw("let: value = r##\"never closed\"#");
    const auto rawResult = raw.tokenize();
    require(!rawResult.ok());
    require(rawResult.errors.front().message == "unterminated raw string literal");

    basicc::Lexer multiline("let: value = \"\"\"never closed");
    const auto multilineResult = multiline.tokenize();
    require(!multilineResult.ok());
    require(multilineResult.errors.front().message == "unterminated string literal");
}


static void testCppRawStringsAndUnicodeEscapes() {
    basicc::Lexer lexer(R"BAC(let: cpp = R"tag(raw\ntext)tag"
let: smile = "\u{1F600}"
let: omega = "\u03A9"
)BAC");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool cppRaw = false;
    bool smile = false;
    bool omega = false;
    for (const auto& token : result.tokens) {
        if (token.kind != TokenKind::String) continue;
        cppRaw |= token.lexeme == "raw\\ntext";
        smile |= token.lexeme == "\xF0\x9F\x98\x80";
        omega |= token.lexeme == "\xCE\xA9";
    }
    require(cppRaw && smile && omega);
}

static void testInvalidUnicodeEscape() {
    basicc::Lexer lexer(R"BAC(let: bad = "\u{110000}")BAC");
    const auto result = lexer.tokenize();
    require(!result.ok());
    require(result.errors.size() == 1);
    require(result.errors.front().message == "invalid Unicode escape sequence");
}


static void testUnicodeIdentifiers() {
    basicc::Lexer lexer(
        "let: café = 1\n"
        "let: 東京 = 2\n"
        "let: привет = café\n"
        "let: á = 3\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    std::size_t identifiers = 0;
    bool foundCafe = false;
    bool foundTokyo = false;
    bool foundCyrillic = false;
    for (const auto& token : result.tokens) {
        if (token.kind != TokenKind::Identifier) continue;
        ++identifiers;
        foundCafe |= token.lexeme == "café";
        foundTokyo |= token.lexeme == "東京";
        foundCyrillic |= token.lexeme == "привет";
    }
    require(identifiers >= 5);
    require(foundCafe && foundTokyo && foundCyrillic);
}

static void testInvalidUtf8IsDiagnosed() {
    std::string source = "let: value = ";
    source.push_back(static_cast<char>(0xC3));
    source.push_back(' ');
    basicc::Lexer lexer(source);
    const auto result = lexer.tokenize();
    require(!result.ok());
    require(result.errors.front().message == "invalid UTF-8 sequence");
}

static void testBlockCommentPreservesStatementNewlines() {
    basicc::Lexer lexer(
        "let: first = 1 /* comment starts\n"
        "and ends */ let: second = 2\n");
    const auto result = lexer.tokenize();
    require(result.ok());
    std::size_t newlines = 0;
    for (const auto& token : result.tokens) {
        newlines += token.kind == TokenKind::Newline;
    }
    require(newlines == 2);
}


static void testModernOperatorTokenization() {
    basicc::Lexer lexer(
        "a += b -= c *= d /= e %= f\n"
        "x &= y |= z ^= q\n"
        "a << b >> c <<= d >>= e\n"
        "a && b || c & d | e ^ f ~g\n"
        "a ?? b ?. c ? d :: e => f -> g\n"
        "a .. b ..= c ... d; \n");
    const auto result = lexer.tokenize();
    require(result.ok());

    const std::vector<TokenKind> expected = {
        TokenKind::Identifier, TokenKind::PlusEqual, TokenKind::Identifier,
        TokenKind::MinusEqual, TokenKind::Identifier, TokenKind::StarEqual,
        TokenKind::Identifier, TokenKind::SlashEqual, TokenKind::Identifier,
        TokenKind::PercentEqual, TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::AmpersandEqual, TokenKind::Identifier,
        TokenKind::PipeEqual, TokenKind::Identifier, TokenKind::CaretEqual,
        TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::ShiftLeft, TokenKind::Identifier,
        TokenKind::ShiftRight, TokenKind::Identifier, TokenKind::ShiftLeftEqual,
        TokenKind::Identifier, TokenKind::ShiftRightEqual, TokenKind::Identifier,
        TokenKind::Newline,
        TokenKind::Identifier, TokenKind::AndAnd, TokenKind::Identifier,
        TokenKind::OrOr, TokenKind::Identifier, TokenKind::Ampersand,
        TokenKind::Identifier, TokenKind::Pipe, TokenKind::Identifier,
        TokenKind::Caret, TokenKind::Identifier, TokenKind::Tilde,
        TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::QuestionQuestion, TokenKind::Identifier,
        TokenKind::QuestionDot, TokenKind::Identifier, TokenKind::Question,
        TokenKind::Identifier, TokenKind::DoubleColon, TokenKind::Identifier,
        TokenKind::FatArrow, TokenKind::Identifier, TokenKind::Arrow,
        TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::Range, TokenKind::Identifier,
        TokenKind::RangeInclusive, TokenKind::Identifier, TokenKind::Ellipsis,
        TokenKind::Identifier, TokenKind::Semicolon, TokenKind::Newline,
        TokenKind::EndOfFile
    };
    if (kinds(result) != expected) {
        for (const auto& token : result.tokens) {
            std::cerr << basicc::tokenKindName(token.kind) << ":" << token.lexeme << " | ";
        }
        std::cerr << '\n';
    }
    require(kinds(result) == expected);
}


static void testTokenAndDiagnosticSourceRanges() {
    basicc::Lexer lexer("let: value += 12\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    bool compound = false;
    bool integer = false;
    for (const auto& token : result.tokens) {
        if (token.kind == TokenKind::PlusEqual) {
            compound = true;
            require(token.location.offset == 11);
            require(token.endLocation.offset == 13);
        }
        if (token.kind == TokenKind::Integer) {
            integer = true;
            require(token.endLocation.offset == 16);
        }
    }
    require(compound && integer);

    basicc::Lexer invalid(R"BAC(let: value = "\q")BAC");
    const auto invalidResult = invalid.tokenize();
    require(!invalidResult.ok());
    require(invalidResult.errors.front().endLocation.offset >
            invalidResult.errors.front().location.offset);
}


static void testSwiftRawStrings() {
    basicc::Lexer lexer(
        "let: one = #\"raw \\n text\"#\n"
        "let: two = ##\"a # quote and \\ slash\"##\n"
        "let: three = #\"\"\"multi\nline\"\"\"#\n");
    const auto result = lexer.tokenize();
    require(result.ok());

    std::vector<std::string> strings;
    for (const auto& token : result.tokens) {
        if (token.kind == TokenKind::String) strings.push_back(token.lexeme);
    }
    require(strings.size() == 3);
    for (std::size_t index = 0; index < strings.size(); ++index) {
        std::cerr << "swift raw[" << index << "] size=" << strings[index].size() << " bytes=";
        for (const unsigned char byte : strings[index]) {
            std::cerr << std::hex << static_cast<unsigned>(byte) << ' ';
        }
        std::cerr << std::dec << '\n';
    }
    require(strings[0] == "raw \\n text");
    require(strings[1] == "a # quote and \\ slash");
    require(strings[2] == "multi\nline");
}


static void testSwiftAndCppOperatorForms() {
    basicc::Lexer lexer(
        "left <=> right\n"
        "object.*member pointer->*member\n"
        "first ..< last\n"
        "value?.field matrix?[0]\n"
        "left ??= right\n"
        "value +- other\n");
    const auto result = lexer.tokenize();
    require(result.ok());
    const std::vector<TokenKind> expected = {
        TokenKind::Identifier, TokenKind::Spaceship, TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::DotStar, TokenKind::Identifier,
        TokenKind::Identifier, TokenKind::ArrowStar, TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::RangeExclusive, TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::QuestionDot, TokenKind::Identifier,
        TokenKind::Identifier, TokenKind::QuestionLeftBracket, TokenKind::Integer,
        TokenKind::RightBracket, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::NullCoalescingEqual, TokenKind::Identifier, TokenKind::Newline,
        TokenKind::Identifier, TokenKind::CustomOperator, TokenKind::Identifier, TokenKind::Newline,
        TokenKind::EndOfFile
    };
    require(kinds(result) == expected);
}

int main() {
    testBasicCExampleAndIndentation(); testEveryReservedKeyword(); testOperatorsAndPunctuation();
    testStringsCommentsAndNewlines(); testNumericTokens(); testLocations();
    testBlankAndCommentIndentationIsIgnored(); testInvalidIndentation(); testUnterminatedString();
    testInvalidOperator(); testAsciiIdentifiersAndFnThreadBoundary(); testUnknownEscapeIsDiagnosed();
    testRepeatedTokenizationIsStable(); testStandaloneCarriageReturnLineEndings(); testIncrementalLookaheadAndCheckpoint(); testTokenizeAfterIncrementalUseResets(); testEmptyAndNoFinalNewline();
    testCheckpointCannotCrossSourceInstances(); testCheckpointRejectsCorruptIndentationStack();
    testUnknownEscapeDiagnosticPointsAtEscape();
    testArrayAndNestedArrayTokenization();
    testDelimiterDiagnostics();
    testCheckpointPreservesOpenArrayDelimiters();
    testMultilineArraysIgnoreInternalIndentation();
    testAdvancedNumericLiterals();
    testMalformedNumericLiterals();
    testNestedBlockComments();
    testUnterminatedBlockComment();
    testRawAndMultilineStrings();
    testUnterminatedRawAndMultilineStrings();
    testCppRawStringsAndUnicodeEscapes();
    testSwiftRawStrings();
    testInvalidUnicodeEscape();
    testUnicodeIdentifiers();
    testInvalidUtf8IsDiagnosed();
    testBlockCommentPreservesStatementNewlines();
    testModernOperatorTokenization();
    testSwiftAndCppOperatorForms();
    testTokenAndDiagnosticSourceRanges();
    return 0;
}
