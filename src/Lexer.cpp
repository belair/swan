#include "basicc/Lexer.hpp"

#include <cctype>
#include <string>
#include <unordered_map>
#include <utility>

namespace basicc {
namespace {

const std::unordered_map<std::string, TokenKind> keywords = {
    {"fn", TokenKind::KwFn}, {"fn-thread", TokenKind::KwFnThread},
    {"import", TokenKind::KwImport}, {"struct", TokenKind::KwStruct},
    {"enum", TokenKind::KwEnum}, {"type", TokenKind::KwType},
    {"export", TokenKind::KwExport}, {"let", TokenKind::KwLet},
    {"var", TokenKind::KwVar}, {"const", TokenKind::KwConst},
    {"extern", TokenKind::KwExtern}, {"if", TokenKind::KwIf},
    {"else", TokenKind::KwElse}, {"while", TokenKind::KwWhile},
    {"for", TokenKind::KwFor}, {"in", TokenKind::KwIn},
    {"loop", TokenKind::KwLoop}, {"block", TokenKind::KwBlock},
    {"guard", TokenKind::KwGuard}, {"match", TokenKind::KwMatch},
    {"return", TokenKind::KwReturn}, {"break", TokenKind::KwBreak},
    {"continue", TokenKind::KwContinue}, {"null", TokenKind::KwNull},
    {"self", TokenKind::KwSelf}, {"true", TokenKind::KwTrue},
    {"false", TokenKind::KwFalse}, {"from", TokenKind::KwFrom},
    {"upto", TokenKind::KwUpto}
};

class Scanner {
public:
    explicit Scanner(const std::string& source, const std::string& filename)
        : source_(source), filename_(filename) {
        indentation_.push_back(0);
    }

    LexResult run() {
        while (!atEnd()) {
            if (atLineStart_) {
                scanIndentation();
                if (atEnd()) break;
                if (peek() == '\n' || peek() == '\r') {
                    consumeNewline();
                    continue;
                }
                if (startsComment()) {
                    skipComment();
                    continue;
                }
                atLineStart_ = false;
            }

            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\r') {
                advance();
            } else if (c == '\n') {
                consumeNewline();
            } else if (startsComment()) {
                skipComment();
            } else if (isIdentifierStart(c)) {
                scanIdentifier();
            } else if (std::isdigit(static_cast<unsigned char>(c))) {
                scanNumber();
            } else if (c == '"' || c == '\'') {
                scanString();
            } else {
                scanPunctuation();
            }
        }

        if (!tokens_.empty() && tokens_.back().kind != TokenKind::Newline &&
            tokens_.back().kind != TokenKind::Indent &&
            tokens_.back().kind != TokenKind::Dedent &&
            tokens_.back().kind != TokenKind::EndOfFile) {
            emit(TokenKind::Newline, "", location());
        }
        while (indentation_.size() > 1) {
            indentation_.pop_back();
            emit(TokenKind::Dedent, "", location());
        }
        emit(TokenKind::EndOfFile, "", location());
        return {std::move(tokens_), std::move(errors_)};
    }

private:
    const std::string& source_;
    const std::string filename_;
    std::size_t offset_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    bool atLineStart_ = true;
    std::vector<std::size_t> indentation_;
    std::vector<Token> tokens_;
    std::vector<LexError> errors_;

    bool atEnd() const noexcept { return offset_ >= source_.size(); }
    char peek() const noexcept { return atEnd() ? '\0' : source_[offset_]; }
    char peekNext() const noexcept {
        return offset_ + 1 >= source_.size() ? '\0' : source_[offset_ + 1];
    }
    SourceLocation location() const noexcept { return {offset_, line_, column_}; }

    char advance() {
        if (atEnd()) return '\0';
        const char c = source_[offset_++];
        ++column_;
        return c;
    }

    bool match(char expected) {
        if (atEnd() || peek() != expected) return false;
        advance();
        return true;
    }

    static bool isIdentifierStart(char c) {
        const auto value = static_cast<unsigned char>(c);
        return std::isalpha(value) || c == '_';
    }
    static bool isIdentifierPart(char c) {
        const auto value = static_cast<unsigned char>(c);
        return std::isalnum(value) || c == '_';
    }

    void emit(TokenKind kind, std::string text, SourceLocation where) {
        tokens_.push_back({kind, std::move(text), where});
    }
    void error(const std::string& message, SourceLocation where) {
        errors_.push_back({message, where, filename_});
    }
    void emitError(const std::string& message, SourceLocation where,
                   std::string text = {}) {
        error(message, where);
        emit(TokenKind::Error, std::move(text), where);
    }

    bool startsComment() const noexcept {
        return peek() == '#' || (peek() == '/' && peekNext() == '/');
    }

    void scanIndentation() {
        const SourceLocation start = location();
        std::size_t width = 0;
        bool sawSpace = false;
        bool sawTab = false;
        while (!atEnd() && (peek() == ' ' || peek() == '\t')) {
            if (peek() == ' ') {
                sawSpace = true;
                ++width;
            } else {
                sawTab = true;
                width += 4 - (width % 4);
            }
            advance();
        }

        // Blank and comment-only lines are ignored completely: their leading
        // whitespace must not trigger indentation diagnostics or stack changes.
        if (atEnd() || peek() == '\n' || peek() == '\r' || startsComment())
            return;

        if (sawSpace && sawTab)
            error("do not mix tabs and spaces in indentation", start);

        if (width > indentation_.back()) {
            indentation_.push_back(width);
            emit(TokenKind::Indent, "", start);
        } else if (width < indentation_.back()) {
            while (indentation_.size() > 1 && width < indentation_.back()) {
                indentation_.pop_back();
                emit(TokenKind::Dedent, "", start);
            }
            if (width != indentation_.back())
                error("indentation does not match an earlier indentation level", start);
        }
    }

    void consumeNewline() {
        const SourceLocation start = location();
        if (peek() == '\r') {
            advance();
            if (peek() == '\n') advance();
        } else {
            advance();
        }
        emit(TokenKind::Newline, "", start);
        ++line_;
        column_ = 1;
        atLineStart_ = true;
    }

    void skipComment() {
        while (!atEnd() && peek() != '\n' && peek() != '\r')
            advance();
    }

    void scanIdentifier() {
        const SourceLocation start = location();
        const std::size_t begin = offset_;
        while (!atEnd() && isIdentifierPart(peek()))
            advance();

        // fn-thread is a single reserved token; other hyphens remain operators.
        constexpr std::size_t threadLength = 9;
        if (source_.compare(begin, threadLength, "fn-thread") == 0 &&
            (begin + threadLength == source_.size() ||
             !isIdentifierPart(source_[begin + threadLength]))) {
            while (offset_ < begin + threadLength)
                advance();
        }

        std::string text = source_.substr(begin, offset_ - begin);
        const auto found = keywords.find(text);
        emit(found == keywords.end() ? TokenKind::Identifier : found->second,
             std::move(text), start);
    }

    void scanNumber() {
        const SourceLocation start = location();
        const std::size_t begin = offset_;
        while (!atEnd() && std::isdigit(static_cast<unsigned char>(peek())))
            advance();

        bool isFloat = false;
        if (peek() == '.' &&
            std::isdigit(static_cast<unsigned char>(peekNext()))) {
            isFloat = true;
            advance();
            while (!atEnd() &&
                   std::isdigit(static_cast<unsigned char>(peek())))
                advance();
        }

        emit(isFloat ? TokenKind::Float : TokenKind::Integer,
             source_.substr(begin, offset_ - begin), start);
    }

    void scanString() {
        const SourceLocation start = location();
        const std::size_t begin = offset_;
        const char quote = advance();
        std::string value;
        bool closed = false;

        while (!atEnd()) {
            if (peek() == '\n' || peek() == '\r') break;
            const char c = advance();
            if (c == quote) {
                closed = true;
                break;
            }
            if (c != '\\') {
                value.push_back(c);
                continue;
            }
            if (atEnd() || peek() == '\n' || peek() == '\r') break;

            const char escaped = advance();
            switch (escaped) {
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                case '0': value.push_back('\0'); break;
                case '\\': value.push_back('\\'); break;
                case '"': value.push_back('"'); break;
                case '\'': value.push_back('\''); break;
                default:
                    error("unknown string escape sequence", location());
                    value.push_back(escaped);
                    break;
            }
        }

        if (!closed) {
            emitError("unterminated string literal", start,
                      source_.substr(begin, offset_ - begin));
            return;
        }
        emit(TokenKind::String, std::move(value), start);
    }

    void scanPunctuation() {
        const SourceLocation start = location();
        const char c = advance();
        switch (c) {
            case ':': emit(TokenKind::Colon, ":", start); break;
            case ',': emit(TokenKind::Comma, ",", start); break;
            case '.': emit(TokenKind::Dot, ".", start); break;
            case '(': emit(TokenKind::LeftParen, "(", start); break;
            case ')': emit(TokenKind::RightParen, ")", start); break;
            case '[': emit(TokenKind::LeftBracket, "[", start); break;
            case ']': emit(TokenKind::RightBracket, "]", start); break;
            case '{': emit(TokenKind::LeftBrace, "{", start); break;
            case '}': emit(TokenKind::RightBrace, "}", start); break;
            case '+': emit(TokenKind::Plus, "+", start); break;
            case '-':
                if (match('>')) emit(TokenKind::Arrow, "->", start);
                else emit(TokenKind::Minus, "-", start);
                break;
            case '*': emit(TokenKind::Star, "*", start); break;
            case '/': emit(TokenKind::Slash, "/", start); break;
            case '%': emit(TokenKind::Percent, "%", start); break;
            case '=':
                if (match('=')) emit(TokenKind::EqualEqual, "==", start);
                else emit(TokenKind::Equal, "=", start);
                break;
            case '!':
                if (match('=')) emit(TokenKind::BangEqual, "!=", start);
                else emit(TokenKind::Bang, "!", start);
                break;
            case '<':
                if (match('=')) emit(TokenKind::LessEqual, "<=", start);
                else emit(TokenKind::Less, "<", start);
                break;
            case '>':
                if (match('=')) emit(TokenKind::GreaterEqual, ">=", start);
                else emit(TokenKind::Greater, ">", start);
                break;
            case '&':
                if (match('&')) emit(TokenKind::AndAnd, "&&", start);
                else emitError("expected '&' after '&'", start, "&");
                break;
            case '|':
                if (match('|')) emit(TokenKind::OrOr, "||", start);
                else emitError("expected '|' after '|'", start, "|");
                break;
            default:
                emitError(std::string("unexpected character '") + c + "'",
                          start, std::string(1, c));
                break;
        }
    }
};

} // namespace

Lexer::Lexer(std::string source, std::string filename)
    : source_(std::move(source)), filename_(std::move(filename)) {}

LexResult Lexer::tokenize() {
    return Scanner(source_, filename_).run();
}

} // namespace basicc
