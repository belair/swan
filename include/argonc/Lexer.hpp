#pragma once
#include "basicc/Token.hpp"
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>
namespace basicc {
struct BorrowedSourceTag {};

struct LexError { std::string message; SourceLocation location; std::string filename; SourceLocation endLocation; };
struct LexResult {
    std::vector<Token> tokens;
    std::vector<LexError> errors;
    bool ok() const noexcept { return errors.empty(); }
};
struct LexDelimiter {
    TokenKind opening = TokenKind::LeftParen;
    SourceLocation location{};
};
struct LexerState {
    std::size_t offset=0, line=1, column=1;
    bool atLineStart=true, finished=false;
    TokenKind lastTokenKind=TokenKind::EndOfFile;
    std::vector<std::size_t> indentation;
    std::vector<LexDelimiter> delimiters;
    std::deque<Token> pending;
    std::optional<Token> lookahead;
    std::vector<LexError> errors;
    std::uint64_t sourceFingerprint = 0;
};
// Stateful, incremental lexer. Checkpoints are valid on the Lexer/source that
// created them. tokenize() remains the parser-compatible batch interface.
class Lexer {
public:
    explicit Lexer(std::string source, std::string filename="<memory>");
    // The caller must keep source alive for the entire Lexer lifetime.
    Lexer(const std::string& source, std::string filename, BorrowedSourceTag);
    Token nextToken();
    const Token& peekNextToken();
    LexerState saveState() const;
    void restoreState(const LexerState&);
    const std::vector<LexError>& errors() const noexcept { return errors_; }
    void reset();
    LexResult tokenize();
private:
    std::string source_, filename_;
    const std::string* borrowedSource_ = nullptr;
    const std::string& sourceBuffer() const noexcept {
        return borrowedSource_ ? *borrowedSource_ : source_;
    }
    mutable std::uint64_t sourceFingerprint_ = 0;
    mutable bool sourceFingerprintReady_ = false;
    std::size_t offset_=0, line_=1, column_=1;
    bool atLineStart_=true, finished_=false;
    TokenKind lastTokenKind_=TokenKind::EndOfFile;
    std::vector<std::size_t> indentation_;
    std::vector<LexDelimiter> delimiters_;
    std::deque<Token> pending_;
    std::optional<Token> lookahead_;
    std::vector<LexError> errors_;
    bool atEnd() const noexcept;
    char peek() const noexcept;
    char peekNext() const noexcept;
    SourceLocation location() const noexcept;
    char advance();
    bool match(char);
    static bool isAsciiAlpha(char) noexcept;
    static bool isAsciiDigit(char) noexcept;
    static bool isIdentifierStart(char) noexcept;
    static bool isIdentifierPart(char) noexcept;
    bool startsComment() const noexcept;
    bool startsSwiftRawString() const noexcept;
    void enqueue(TokenKind,std::string,SourceLocation);
    void error(const std::string&,SourceLocation);
    void enqueueError(const std::string&,SourceLocation,std::string={});
    void scanIndentation();
    void consumeNewline();
    void skipComment();
    void skipBlockComment();
    void scanIdentifier();
    void scanNumber();
    void scanString();
    void scanRawString();
    void scanPunctuation();
    void scanOperator(char, SourceLocation);
    void finish();
    void scanUntilToken();
};
} // namespace basicc
