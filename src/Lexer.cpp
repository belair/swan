#include "basicc/Lexer.hpp"
#include <cstdint>
#include <algorithm>
#include <string_view>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace basicc {
namespace {
std::uint64_t fingerprintSource(const std::string& source) noexcept {
    // FNV-1a: checkpoints are tied to source contents, not merely source length.
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char byte : source) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

struct Utf8Scalar {
    std::uint32_t value = 0;
    std::size_t width = 0;
    bool valid = false;
};

Utf8Scalar decodeUtf8(const std::string& source, std::size_t offset) noexcept {
    if (offset >= source.size()) return {};
    const auto byte = [&source](std::size_t index) {
        return static_cast<unsigned char>(source[index]);
    };
    const unsigned char first = byte(offset);
    if (first <= 0x7F) return {first, 1, true};

    std::size_t width = 0;
    std::uint32_t value = 0;
    if (first >= 0xC2 && first <= 0xDF) {
        width = 2;
        value = first & 0x1F;
    } else if (first >= 0xE0 && first <= 0xEF) {
        width = 3;
        value = first & 0x0F;
    } else if (first >= 0xF0 && first <= 0xF4) {
        width = 4;
        value = first & 0x07;
    } else {
        return {0, 1, false};
    }
    if (offset + width > source.size()) return {0, 1, false};
    for (std::size_t i = 1; i < width; ++i) {
        const unsigned char continuation = byte(offset + i);
        if ((continuation & 0xC0) != 0x80) return {0, 1, false};
        value = (value << 6) | (continuation & 0x3F);
    }
    if ((width == 3 && value < 0x800) ||
        (width == 4 && value < 0x10000) ||
        value > 0x10FFFF ||
        (value >= 0xD800 && value <= 0xDFFF)) return {0, 1, false};
    return {value, width, true};
}

bool isUnicodeIdentifierStart(std::uint32_t value) noexcept {
    return (value >= 0x00C0 && value <= 0x02AF && value != 0x00D7 && value != 0x00F7) ||
           (value >= 0x1E00 && value <= 0x1EFF) ||
           (value >= 0x0370 && value <= 0x03FF) ||
           (value >= 0x0400 && value <= 0x052F) ||
           (value >= 0x0531 && value <= 0x0588) ||
           (value >= 0x05D0 && value <= 0x05EA) ||
           (value >= 0x0620 && value <= 0x064A) ||
           (value >= 0x066E && value <= 0x06D3) ||
           (value >= 0x06FA && value <= 0x06FC) ||
           (value >= 0x0710 && value <= 0x072F) ||
           (value >= 0x0780 && value <= 0x07A5) ||
           (value >= 0x0904 && value <= 0x0939) ||
           (value >= 0x0958 && value <= 0x0961) ||
           (value >= 0x0985 && value <= 0x09B9) ||
           (value >= 0x0A05 && value <= 0x0A39) ||
           (value >= 0x0A85 && value <= 0x0AB9) ||
           (value >= 0x0B05 && value <= 0x0B39) ||
           (value >= 0x0B85 && value <= 0x0BB9) ||
           (value >= 0x0C05 && value <= 0x0C39) ||
           (value >= 0x0C85 && value <= 0x0CB9) ||
           (value >= 0x0D05 && value <= 0x0D3A) ||
           (value >= 0x0E01 && value <= 0x0E30) ||
           (value >= 0x0E81 && value <= 0x0EB0) ||
           (value >= 0x10A0 && value <= 0x10FF) ||
           (value >= 0x1200 && value <= 0x137F) ||
           (value >= 0x13A0 && value <= 0x13F5) ||
           (value >= 0x1401 && value <= 0x167F) ||
           (value >= 0x16A0 && value <= 0x16EA) ||
           (value >= 0x1780 && value <= 0x17B3) ||
           (value >= 0x3041 && value <= 0x30FF) ||
           (value >= 0x3105 && value <= 0x312F) ||
           (value >= 0x3131 && value <= 0x318E) ||
           (value >= 0x3400 && value <= 0x4DBF) ||
           (value >= 0x4E00 && value <= 0x9FFF) ||
           (value >= 0xA000 && value <= 0xA48C) ||
           (value >= 0xAC00 && value <= 0xD7A3) ||
           (value >= 0xF900 && value <= 0xFAFF) ||
           (value >= 0xFF21 && value <= 0xFF3A) ||
           (value >= 0xFF41 && value <= 0xFF5A) ||
           (value >= 0x10400 && value <= 0x1044F) ||
           (value >= 0x20000 && value <= 0x3134F);
}

bool isUnicodeIdentifierContinue(std::uint32_t value) noexcept {
    return isUnicodeIdentifierStart(value) ||
           (value >= 0x0300 && value <= 0x036F) ||
           (value >= 0x0483 && value <= 0x0489) ||
           (value >= 0x0591 && value <= 0x05BD) ||
           (value >= 0x0610 && value <= 0x061A) ||
           (value >= 0x064B && value <= 0x0669) ||
           (value >= 0x06D6 && value <= 0x06ED) ||
           (value >= 0x0900 && value <= 0x0903) ||
           (value >= 0x093A && value <= 0x094F) ||
           (value >= 0x1AB0 && value <= 0x1AFF) ||
           (value >= 0x1DC0 && value <= 0x1DFF) ||
           (value >= 0x20D0 && value <= 0x20FF) ||
           (value >= 0xFE20 && value <= 0xFE2F) ||
           (value >= 0x0660 && value <= 0x0669) ||
           (value >= 0x06F0 && value <= 0x06F9) ||
           (value >= 0x0966 && value <= 0x096F) ||
           (value >= 0xFF10 && value <= 0xFF19);
}

const std::unordered_map<std::string, TokenKind> keywords = {
    {"fn", TokenKind::KwFn},
    {"fn-thread", TokenKind::KwFnThread},
    {"thread_fn", TokenKind::KwFnThread},
    {"return", TokenKind::KwReturn},
    {"let", TokenKind::KwLet},
    {"var", TokenKind::KwVar},
    {"const", TokenKind::KwConst},
    {"extern", TokenKind::KwExtern},
    {"if", TokenKind::KwIf},
    {"else", TokenKind::KwElse},
    {"while", TokenKind::KwWhile},
    {"for", TokenKind::KwFor},
    {"in", TokenKind::KwIn},
    {"loop", TokenKind::KwLoop},
    {"block", TokenKind::KwBlock},
    {"self", TokenKind::KwSelf},
    {"from", TokenKind::KwFrom},
    {"guard", TokenKind::KwGuard},
    {"match", TokenKind::KwMatch},
    {"break", TokenKind::KwBreak},
    {"continue", TokenKind::KwContinue},
    {"null", TokenKind::KwNull},
    {"true", TokenKind::KwTrue},
    {"false", TokenKind::KwFalse},
    {"none", TokenKind::KwFalse},
    {"?", TokenKind::KwFalse},
    {"upto", TokenKind::KwUpto},
    {"import", TokenKind::KwImport},
    {"export", TokenKind::KwExport},
    {"struct", TokenKind::KwStruct},
    {"enum", TokenKind::KwEnum},
    {"type", TokenKind::KwType},
    {"async", TokenKind::KwReserved},
    {"await", TokenKind::KwReserved},
    {"root", TokenKind::KwReserved},
    {"class", TokenKind::KwReserved},
    {"case", TokenKind::KwReserved},
    {"as", TokenKind::KwReserved},
    {"is", TokenKind::KwReserved},
    {"pass", TokenKind::KwReserved},
    {"try", TokenKind::KwReserved},
    {"trait", TokenKind::KwReserved},
    {"impl", TokenKind::KwReserved},
    {"init", TokenKind::KwReserved},
    {"throw", TokenKind::KwReserved},
    {"rethrow", TokenKind::KwReserved},
    {"catch", TokenKind::KwReserved},
    {"then", TokenKind::KwReserved},
    {"public", TokenKind::KwReserved},
    {"private", TokenKind::KwReserved},
    {"internal", TokenKind::KwReserved},
    {"protected", TokenKind::KwReserved},
    {"bool", TokenKind::KwReserved},
    {"int", TokenKind::KwReserved},
    {"float", TokenKind::KwReserved},
    {"union", TokenKind::KwReserved},
    {"switch", TokenKind::KwReserved},
    {"operator", TokenKind::KwReserved},
    {"static", TokenKind::KwReserved},
    {"inline", TokenKind::KwReserved},
    {"cast", TokenKind::KwReserved},
    {"namespace", TokenKind::KwReserved},
    {"not", TokenKind::KwReserved},
    {"final", TokenKind::KwReserved},
    {"pre", TokenKind::KwReserved},
    {"post", TokenKind::KwReserved}
};
}

Lexer::Lexer(std::string source,std::string filename)
    :source_(std::move(source)),filename_(std::move(filename)),sourceFingerprint_(fingerprintSource(source_)){reset();}
void Lexer::reset(){
    offset_=0;line_=1;column_=1;atLineStart_=true;finished_=false;
    lastTokenKind_=TokenKind::EndOfFile;indentation_.assign(1,0);
    pending_.clear();lookahead_.reset();errors_.clear();delimiters_.clear();
}
bool Lexer::atEnd()const noexcept{return offset_>=source_.size();}
char Lexer::peek()const noexcept{return atEnd()?'\0':source_[offset_];}
char Lexer::peekNext()const noexcept{return offset_+1>=source_.size()?'\0':source_[offset_+1];}
SourceLocation Lexer::location()const noexcept{return{offset_,line_,column_};}
char Lexer::advance(){if(atEnd())return'\0';++column_;return source_[offset_++];}
bool Lexer::match(char c){if(atEnd()||peek()!=c)return false;advance();return true;}
bool Lexer::isAsciiAlpha(char c)noexcept{return(c>='a'&&c<='z')||(c>='A'&&c<='Z');}
bool Lexer::isAsciiDigit(char c)noexcept{return c>='0'&&c<='9';}
bool Lexer::isIdentifierStart(char c)noexcept{return isAsciiAlpha(c)||c=='_';}
bool Lexer::isIdentifierPart(char c)noexcept{return isIdentifierStart(c)||isAsciiDigit(c);}
bool Lexer::startsSwiftRawString() const noexcept {
    if (peek() != '#') return false;
    std::size_t cursor = offset_;
    while (cursor < source_.size() && source_[cursor] == '#') ++cursor;
    return cursor < source_.size() && source_[cursor] == '"';
}
bool Lexer::startsComment() const noexcept {
    if (peek() == '#') return !startsSwiftRawString();
    return peek() == '/' && (peekNext() == '/' || peekNext() == '*');
}
void Lexer::enqueue(TokenKind k,std::string s,SourceLocation p){pending_.push_back({k,std::move(s),p,location()});lastTokenKind_=k;}
void Lexer::error(const std::string&m,SourceLocation p){errors_.push_back({m,p,filename_,location()});}
void Lexer::enqueueError(const std::string&m,SourceLocation p,std::string s){error(m,p);enqueue(TokenKind::Error,std::move(s),p);}

void Lexer::scanIndentation(){
    const auto start=location();std::size_t width=0;bool spaces=false,tabs=false;
    while(!atEnd()&&(peek()==' '||peek()=='\t')){
        if(peek()==' '){spaces=true;++width;}else{tabs=true;width+=4-(width%4);}advance();
    }
    if(atEnd()||peek()=='\n'||peek()=='\r'||startsComment())return;
    if (std::any_of(delimiters_.begin(), delimiters_.end(), [](const LexDelimiter& d) {
            return d.opening == TokenKind::LeftParen || d.opening == TokenKind::LeftBracket;
        })) return;
    if(spaces&&tabs)error("do not mix tabs and spaces in indentation",start);
    if(width>indentation_.back()){indentation_.push_back(width);enqueue(TokenKind::Indent,"",start);}
    else if(width<indentation_.back()){
        while(indentation_.size()>1&&width<indentation_.back()){
            indentation_.pop_back();enqueue(TokenKind::Dedent,"",start);
        }
        if(width!=indentation_.back())error("indentation does not match an earlier indentation level",start);
    }
}
void Lexer::consumeNewline(){
    const auto start=location();
    if(peek()=='\r'){advance();if(peek()=='\n')advance();}else advance();
    if (std::none_of(delimiters_.begin(), delimiters_.end(), [](const LexDelimiter& d) { return d.opening == TokenKind::LeftParen || d.opening == TokenKind::LeftBracket; })) enqueue(TokenKind::Newline,"",start);
    ++line_;column_=1;atLineStart_=true;
}
void Lexer::skipComment(){
    if (peek() == '/' && peekNext() == '*') {
        skipBlockComment();
        return;
    }
    while (!atEnd() && peek() != '\n' && peek() != '\r') advance();
}

void Lexer::skipBlockComment() {
    const auto start = location();
    advance();
    advance();
    std::size_t depth = 1;

    while (!atEnd() && depth > 0) {
        if (peek() == '/' && peekNext() == '*') {
            advance();
            advance();
            ++depth;
            continue;
        }
        if (peek() == '*' && peekNext() == '/') {
            advance();
            advance();
            --depth;
            continue;
        }
        if (peek() == '\r' || peek() == '\n') {
            const auto newlineLocation = location();
            if (peek() == '\r') {
                advance();
                if (peek() == '\n') advance();
            } else {
                advance();
            }
            if (std::none_of(delimiters_.begin(), delimiters_.end(), [](const LexDelimiter& d) { return d.opening == TokenKind::LeftParen || d.opening == TokenKind::LeftBracket; })) enqueue(TokenKind::Newline, "", newlineLocation);
            ++line_;
            column_ = 1;
            atLineStart_ = true;
            continue;
        }
        advance();
    }

    if (depth == 0) atLineStart_ = false;
    if (depth != 0) {
        enqueueError("unterminated block comment", start,
                     source_.substr(start.offset, offset_ - start.offset));
    }
}
void Lexer::scanIdentifier(){
    const auto start = location();
    const auto begin = offset_;
    while (!atEnd()) {
        const auto scalar = decodeUtf8(source_, offset_);
        if (!scalar.valid) break;
        if (scalar.value < 0x80) {
            if (!isIdentifierPart(static_cast<char>(scalar.value))) break;
        } else if (!isUnicodeIdentifierContinue(scalar.value)) {
            break;
        }
        for (std::size_t i = 0; i < scalar.width; ++i) advance();
    }

    constexpr std::size_t threadKeywordLength = 9;
    if (source_.compare(begin, threadKeywordLength, "fn-thread") == 0) {
        const std::size_t boundary = begin + threadKeywordLength;
        const auto next = decodeUtf8(source_, boundary);
        const bool continuesIdentifier = next.valid &&
            (next.value < 0x80
                ? isIdentifierPart(static_cast<char>(next.value))
                : isUnicodeIdentifierContinue(next.value));
        if (!continuesIdentifier) {
            while (offset_ < boundary) advance();
        }
    }

    std::string text = source_.substr(begin, offset_ - begin);
    const auto found = keywords.find(text);
    enqueue(found == keywords.end() ? TokenKind::Identifier : found->second,
            std::move(text), start);
}
void Lexer::scanNumber(){
    const auto start = location();
    const auto begin = offset_;
    bool valid = true;
    bool floating = false;

    const auto digitValue = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return 10 + ch - 'a';
        if (ch >= 'A' && ch <= 'F') return 10 + ch - 'A';
        return -1;
    };

    const auto consumeDigits = [&](unsigned base, bool requireDigits = true) {
        bool sawDigit = false;
        bool previousSeparator = false;
        while (!atEnd()) {
            const char ch = peek();
            if (ch == '_') {
                if (!sawDigit || previousSeparator) valid = false;
                previousSeparator = true;
                advance();
                continue;
            }
            const int value = digitValue(ch);
            if (value < 0 || static_cast<unsigned>(value) >= base) break;
            sawDigit = true;
            previousSeparator = false;
            advance();
        }
        if (!sawDigit && requireDigits) valid = false;
        if (previousSeparator) valid = false;
        return sawDigit;
    };

    if (peek() == '0' && (peekNext() == 'x' || peekNext() == 'X' ||
                          peekNext() == 'b' || peekNext() == 'B' ||
                          peekNext() == 'o' || peekNext() == 'O')) {
        advance();
        const char prefix = advance();
        const unsigned base = (prefix == 'x' || prefix == 'X') ? 16U :
                              (prefix == 'b' || prefix == 'B') ? 2U : 8U;
        const bool hasWholeDigits = consumeDigits(base, base != 16U);

        if (base == 16U) {
            bool hasFractionDigits = false;
            if (peek() == '.' && peekNext() != '.') {
                floating = true;
                advance();
                if (!atEnd() && digitValue(peek()) >= 0 &&
                    static_cast<unsigned>(digitValue(peek())) < 16U) {
                    hasFractionDigits = consumeDigits(16);
                }
            }
            if (peek() == 'p' || peek() == 'P') {
                floating = true;
                advance();
                if (peek() == '+' || peek() == '-') advance();
                consumeDigits(10);
            } else if (floating) {
                valid = false;
            }
            if (!hasWholeDigits && !hasFractionDigits) valid = false;
        }

        if (!atEnd() && (isAsciiAlpha(peek()) || isAsciiDigit(peek()) || peek() == '_')) {
            valid = false;
            while (!atEnd() && (isAsciiAlpha(peek()) || isAsciiDigit(peek()) || peek() == '_')) advance();
        }
    } else {
        if (peek() == '.') {
            floating = true;
            advance();
            consumeDigits(10);
        } else {
            consumeDigits(10);
            if (peek() == '.' && peekNext() != '.') {
                floating = true;
                advance();
                if (isAsciiDigit(peek()) || peek() == '_') consumeDigits(10);
            }
        }

        if (peek() == 'e' || peek() == 'E') {
            floating = true;
            advance();
            if (peek() == '+' || peek() == '-') advance();
            consumeDigits(10);
        }

        if (isIdentifierStart(peek())) {
            valid = false;
            while (!atEnd() && isIdentifierPart(peek())) advance();
        }
    }

    std::string spelling = source_.substr(begin, offset_ - begin);
    if (!valid) {
        enqueueError("malformed numeric literal '" + spelling + "'", start, std::move(spelling));
        return;
    }
    enqueue(floating ? TokenKind::Float : TokenKind::Integer, std::move(spelling), start);
}
void Lexer::scanString(){
    const auto start = location();
    const auto begin = offset_;
    const char quote = advance();
    const bool multiline = quote == '"' && peek() == '"' && peekNext() == '"';
    if (multiline) {
        advance();
        advance();
    }

    std::string value;
    bool closed = false;
    const auto appendUnicodeScalar = [&value](std::uint32_t scalar) {
        if (scalar <= 0x7F) {
            value.push_back(static_cast<char>(scalar));
        } else if (scalar <= 0x7FF) {
            value.push_back(static_cast<char>(0xC0 | (scalar >> 6)));
            value.push_back(static_cast<char>(0x80 | (scalar & 0x3F)));
        } else if (scalar <= 0xFFFF) {
            value.push_back(static_cast<char>(0xE0 | (scalar >> 12)));
            value.push_back(static_cast<char>(0x80 | ((scalar >> 6) & 0x3F)));
            value.push_back(static_cast<char>(0x80 | (scalar & 0x3F)));
        } else {
            value.push_back(static_cast<char>(0xF0 | (scalar >> 18)));
            value.push_back(static_cast<char>(0x80 | ((scalar >> 12) & 0x3F)));
            value.push_back(static_cast<char>(0x80 | ((scalar >> 6) & 0x3F)));
            value.push_back(static_cast<char>(0x80 | (scalar & 0x3F)));
        }
    };
    while (!atEnd()) {
        if (multiline && peek() == '"' && peekNext() == '"' &&
            offset_ + 2 < source_.size() && source_[offset_ + 2] == '"') {
            advance();
            advance();
            advance();
            closed = true;
            break;
        }
        if (!multiline && peek() == quote) {
            advance();
            closed = true;
            break;
        }
        if (!multiline && (peek() == '\n' || peek() == '\r')) break;

        if (peek() == '\r' || peek() == '\n') {
            const char newline = advance();
            if (newline == '\r' && peek() == '\n') advance();
            value.push_back('\n');
            ++line_;
            column_ = 1;
            atLineStart_ = true;
            continue;
        }

        const auto characterLocation = location();
        const char ch = advance();
        if (ch != '\\') {
            value.push_back(ch);
            atLineStart_ = false;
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
            case 'u':
            case 'U': {
                const bool braced = escaped == 'u' && peek() == '{';
                if (braced) advance();
                const std::size_t requiredDigits = escaped == 'U' ? 8 : 4;
                std::size_t digits = 0;
                std::uint32_t scalar = 0;
                bool validEscape = true;
                while (!atEnd()) {
                    const char digit = peek();
                    int valueDigit = -1;
                    if (digit >= '0' && digit <= '9') valueDigit = digit - '0';
                    else if (digit >= 'a' && digit <= 'f') valueDigit = 10 + digit - 'a';
                    else if (digit >= 'A' && digit <= 'F') valueDigit = 10 + digit - 'A';
                    if (valueDigit < 0 || (!braced && digits == requiredDigits)) break;
                    if (digits >= 8) validEscape = false;
                    else scalar = (scalar << 4) | static_cast<std::uint32_t>(valueDigit);
                    ++digits;
                    advance();
                }
                if (braced) {
                    if (peek() == '}') advance();
                    else validEscape = false;
                    if (digits == 0 || digits > 6) validEscape = false;
                } else if (digits != requiredDigits) {
                    validEscape = false;
                }
                if (scalar > 0x10FFFF || (scalar >= 0xD800 && scalar <= 0xDFFF)) {
                    validEscape = false;
                }
                if (validEscape) appendUnicodeScalar(scalar);
                else error("invalid Unicode escape sequence", characterLocation);
                break;
            }
            default:
                error("unknown string escape sequence", characterLocation);
                value.push_back(escaped);
                break;
        }
    }

    if (!closed) {
        enqueueError("unterminated string literal", start,
                     source_.substr(begin, offset_ - begin));
        return;
    }
    atLineStart_ = false;
    enqueue(TokenKind::String, std::move(value), start);
}

void Lexer::scanRawString() {
    const auto start = location();
    std::string value;
    bool closed = false;

    if (peek() == 'R' && peekNext() == '"') {
        advance();
        advance();

        std::string delimiter;
        while (!atEnd() && peek() != '(') {
            const char ch = peek();
            if (delimiter.size() == 16 || ch == ' ' || ch == '\t' ||
                ch == '\r' || ch == '\n' || ch == '\\' || ch == ')') {
                enqueueError("invalid C++ raw string delimiter", start,
                             source_.substr(start.offset, offset_ - start.offset));
                return;
            }
            delimiter.push_back(advance());
        }

        if (atEnd()) {
            enqueueError("unterminated C++ raw string delimiter", start,
                         source_.substr(start.offset, offset_ - start.offset));
            return;
        }

        advance();
        const std::string terminator = ")" + delimiter + "\"";
        while (!atEnd()) {
            if (source_.compare(offset_, terminator.size(), terminator) == 0) {
                for (std::size_t i = 0; i < terminator.size(); ++i) advance();
                closed = true;
                break;
            }
            if (peek() == '\r' || peek() == '\n') {
                const char newline = advance();
                if (newline == '\r' && peek() == '\n') advance();
                value.push_back('\n');
                ++line_;
                column_ = 1;
                atLineStart_ = true;
                continue;
            }
            value.push_back(advance());
            atLineStart_ = false;
        }
    } else {
        std::size_t hashCount = 0;
        if (peek() == 'r') {
            advance();
            while (!atEnd() && peek() == '#') {
                advance();
                ++hashCount;
            }
        } else {
            while (!atEnd() && peek() == '#') {
                advance();
                ++hashCount;
            }
        }

        if (atEnd() || peek() != '"') {
            enqueueError("malformed raw string delimiter", start,
                         source_.substr(start.offset, offset_ - start.offset));
            return;
        }

        advance();
        const bool multiline = peek() == '"' && peekNext() == '"';
        if (multiline) {
            advance();
            advance();
        }

        const std::string quotes = multiline ? "\"\"\"" : "\"";
        const std::string terminator = quotes + std::string(hashCount, '#');
        while (!atEnd()) {
            if (source_.compare(offset_, terminator.size(), terminator) == 0) {
                for (std::size_t i = 0; i < terminator.size(); ++i) advance();
                closed = true;
                break;
            }
            if (peek() == '\r' || peek() == '\n') {
                const char newline = advance();
                if (newline == '\r' && peek() == '\n') advance();
                value.push_back('\n');
                ++line_;
                column_ = 1;
                atLineStart_ = true;
                continue;
            }
            value.push_back(advance());
            atLineStart_ = false;
        }
    }

    if (!closed) {
        enqueueError("unterminated raw string literal", start,
                     source_.substr(start.offset, offset_ - start.offset));
        return;
    }

    atLineStart_ = false;
    enqueue(TokenKind::String, std::move(value), start);
}
void Lexer::scanOperator(char first, SourceLocation start) {
    struct OperatorEntry { std::string_view spelling; TokenKind kind; };
    static constexpr OperatorEntry operators[] = {
        {">>>=", TokenKind::ShiftRightUnsignedEqual},
        {"**=", TokenKind::PowerEqual}, {"//=", TokenKind::IntegerDivideEqual},
        {"<<=", TokenKind::ShiftLeftEqual}, {">>=", TokenKind::ShiftRightEqual},
        {"??=", TokenKind::NullCoalescingEqual}, {"<=>", TokenKind::Spaceship},
        {"->*", TokenKind::ArrowStar}, {">>>", TokenKind::ShiftRightUnsigned},
        {"**", TokenKind::Power}, {"//", TokenKind::IntegerDivide},
        {"++", TokenKind::PlusPlus}, {"--", TokenKind::MinusMinus},
        {"&&", TokenKind::AndAnd}, {"||", TokenKind::OrOr}, {"^^", TokenKind::LogicalXor},
        {"->", TokenKind::Arrow}, {"+=", TokenKind::PlusEqual}, {"-=", TokenKind::MinusEqual},
        {"*=", TokenKind::StarEqual}, {"/=", TokenKind::SlashEqual}, {"%=", TokenKind::PercentEqual},
        {"&=", TokenKind::AmpersandEqual}, {"|=", TokenKind::PipeEqual}, {"^=", TokenKind::CaretEqual},
        {"<<", TokenKind::ShiftLeft}, {">>", TokenKind::ShiftRight},
        {"??", TokenKind::QuestionQuestion}, {"?.", TokenKind::QuestionDot},
        {"?[", TokenKind::QuestionLeftBracket},
        {"=>", TokenKind::FatArrow}, {"==", TokenKind::EqualEqual}, {"!=", TokenKind::BangEqual},
        {"<=", TokenKind::LessEqual}, {">=", TokenKind::GreaterEqual},
        {"+", TokenKind::Plus}, {"-", TokenKind::Minus}, {"*", TokenKind::Star},
        {"/", TokenKind::Slash}, {"%", TokenKind::Percent}, {"=", TokenKind::Equal},
        {"!", TokenKind::Bang}, {"<", TokenKind::Less}, {">", TokenKind::Greater},
        {"&", TokenKind::Ampersand}, {"|", TokenKind::Pipe}, {"^", TokenKind::Caret},
        {"~", TokenKind::Tilde}, {"?", TokenKind::Question}
    };

    for (const auto& candidate : operators) {
        if (candidate.spelling.front() != first ||
            source_.compare(start.offset, candidate.spelling.size(), candidate.spelling) != 0) {
            continue;
        }
        while (offset_ < start.offset + candidate.spelling.size()) advance();
        if (candidate.kind == TokenKind::QuestionLeftBracket) {
            delimiters_.push_back({TokenKind::LeftBracket, start});
        }
        enqueue(candidate.kind, std::string(candidate.spelling), start);
        return;
    }

    enqueueError(std::string("unsupported operator '") + first + "'", start,
                 std::string(1, first));
}

void Lexer::scanPunctuation(){
    const auto start = location();
    const char ch = advance();
    if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '%' ||
        ch == '=' || ch == '!' || ch == '<' || ch == '>' || ch == '&' ||
        ch == '|' || ch == '^' || ch == '~' || ch == '?') {
        scanOperator(ch, start);
        return;
    }
    switch (ch) {
        case '@': enqueue(TokenKind::At, "@", start); break;
        case 0x24: enqueue(TokenKind::Dollar, std::string(1, static_cast<char>(0x24)), start); break;
        case ':': enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
        case ':':
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
        case ':'::
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
        case ':':
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
        case ':':
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
        case ':'::
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc: enqueue(TokenKind::Dollar, "$", start); break;
        case ':':
            enqueueError("':' is not part of Swan syntax", start, ":");
            break;
        case ',':
            enqueue(TokenKind::Comma, ",", start);
            break;
        case ';':
            enqueue(TokenKind::Semicolon, ";", start);
            break;
        case '.':
            if (match('*')) enqueue(TokenKind::DotStar, ".*", start);
            else if (match('.')) {
                if (match('.')) enqueue(TokenKind::Ellipsis, "...", start);
                else if (match('=')) enqueue(TokenKind::RangeInclusive, "..=", start);
                else if (match('<')) enqueue(TokenKind::RangeExclusive, "..<", start);
                else enqueue(TokenKind::Range, "..", start);
            } else {
                enqueue(TokenKind::Dot, ".", start);
            }
            break;
        case '(':
            delimiters_.push_back({TokenKind::LeftParen, start});
            enqueue(TokenKind::LeftParen, "(", start);
            break;
        case ')':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftParen)
                enqueueError("unmatched closing parenthesis ')'", start, ")");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightParen, ")", start);
            }
            break;
        case '[':
            delimiters_.push_back({TokenKind::LeftBracket, start});
            enqueue(TokenKind::LeftBracket, "[", start);
            break;
        case ']':
            if (delimiters_.empty() || delimiters_.back().opening != TokenKind::LeftBracket)
                enqueueError("unmatched closing bracket ']'", start, "]");
            else {
                delimiters_.pop_back();
                enqueue(TokenKind::RightBracket, "]", start);
            }
            break;
        case '{':
        case '}':
            enqueueError("brace-delimited blocks are not part of Swan syntax", start,
                         std::string(1, ch));
            break;
        default:
            enqueueError(std::string("unexpected character '") + ch + "'", start,
                         std::string(1, ch));
            break;
    }
}
void Lexer::finish(){
    if(finished_)return;
    for (auto it = delimiters_.rbegin(); it != delimiters_.rend(); ++it) {
        const char* name = it->opening == TokenKind::LeftParen ? "parenthesis" :
                           it->opening == TokenKind::LeftBracket ? "bracket" : "brace";
        error(std::string("unclosed opening ") + name, it->location);
    }
    delimiters_.clear();
    if (lastTokenKind_ != TokenKind::Newline &&
        lastTokenKind_ != TokenKind::Indent &&
        lastTokenKind_ != TokenKind::Dedent &&
        lastTokenKind_ != TokenKind::EndOfFile) {
        enqueue(TokenKind::Newline, "", location());
    }
    while (indentation_.size() > 1) {
        indentation_.pop_back();
        enqueue(TokenKind::Dedent, "", location());
    }
    enqueue(TokenKind::EndOfFile, "", location());
    finished_ = true;
}
void Lexer::scanUntilToken() {
    while (pending_.empty() && !finished_) {
        if (atEnd()) {
            finish();
            break;
        }

        if (atLineStart_) {
            const auto before = offset_;
            scanIndentation();
            atLineStart_ = false;
            if (!pending_.empty()) break;
            if (atEnd()) continue;
            if (peek() == '\n' || peek() == '\r') {
                consumeNewline();
                continue;
            }
            if (startsComment()) {
                skipComment();
                continue;
            }
            (void)before;
        }

        const char c = peek();
        if (c == ' ' || c == '\t') {
            advance();
        } else if (c == '\n' || c == '\r') {
            consumeNewline();
        } else if (startsComment()) {
            skipComment();
        } else if ((c == 'r' && (peekNext() == '"' || peekNext() == '#')) ||
                   (c == 'R' && peekNext() == '"') ||
                   (c == '#' && startsSwiftRawString())) {
            scanRawString();
        } else if (isIdentifierStart(c)) {
            scanIdentifier();
        } else if (static_cast<unsigned char>(c) >= 0x80) {
            const auto scalar = decodeUtf8(source_, offset_);
            if (!scalar.valid) {
                enqueueError("invalid UTF-8 sequence", location(), std::string(1, c));
                advance();
            } else if (isUnicodeIdentifierStart(scalar.value)) {
                scanIdentifier();
            } else {
                const auto start = location();
                std::string spelling;
                for (std::size_t i = 0; i < scalar.width; ++i) spelling.push_back(advance());
                enqueueError("Unicode character is not valid at the start of an identifier", start, std::move(spelling));
            }
        } else if (isAsciiDigit(c) || (c == '.' && isAsciiDigit(peekNext()))) {
            scanNumber();
        } else if (c == '"' || c == '\'') {
            scanString();
        } else {
            scanPunctuation();
        }
    }
}
Token Lexer::nextToken(){
    if(lookahead_){Token t=std::move(*lookahead_);lookahead_.reset();return t;}
    scanUntilToken();
    if(pending_.empty())return{TokenKind::EndOfFile,"",location(),location()};
    Token t=std::move(pending_.front());pending_.pop_front();return t;
}
const Token& Lexer::peekNextToken(){if(!lookahead_)lookahead_=nextToken();return*lookahead_;}
LexerState Lexer::saveState()const{
    return{offset_,line_,column_,atLineStart_,finished_,lastTokenKind_,indentation_,delimiters_,pending_,lookahead_,errors_,sourceFingerprint_};
}
void Lexer::restoreState(const LexerState&s){
    if (s.sourceFingerprint != sourceFingerprint_ ||
        s.offset > source_.size() ||
        s.line == 0 ||
        s.column == 0 ||
        s.indentation.empty() ||
        s.indentation.front() != 0) {
        throw std::invalid_argument("invalid lexer checkpoint for this source");
    }

    for (const auto& delimiter : s.delimiters) {
        if (delimiter.location.offset > source_.size() || delimiter.location.line == 0 || delimiter.location.column == 0 ||
            (delimiter.opening != TokenKind::LeftParen && delimiter.opening != TokenKind::LeftBracket && delimiter.opening != TokenKind::LeftBrace)) {
            throw std::invalid_argument("invalid delimiter stack in lexer checkpoint");
        }
    }

    for (std::size_t i = 1; i < s.indentation.size(); ++i) {
        if (s.indentation[i] <= s.indentation[i - 1]) {
            throw std::invalid_argument("invalid indentation stack in lexer checkpoint");
        }
    }

    const auto validTokenLocation = [this](const Token& token) {
        return token.location.offset <= source_.size() &&
               token.location.line > 0 &&
               token.location.column > 0 &&
               token.endLocation.offset <= source_.size() &&
               token.endLocation.line > 0 &&
               token.endLocation.column > 0 &&
               token.endLocation.offset >= token.location.offset;
    };

    for (const auto& token : s.pending) {
        if (!validTokenLocation(token)) {
            throw std::invalid_argument("invalid pending token in lexer checkpoint");
        }
    }

    for (const auto& diagnostic : s.errors) {
        if (diagnostic.location.offset > source_.size() ||
            diagnostic.endLocation.offset > source_.size() ||
            diagnostic.location.line == 0 || diagnostic.location.column == 0 ||
            diagnostic.endLocation.line == 0 || diagnostic.endLocation.column == 0 ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            throw std::invalid_argument("invalid diagnostic in lexer checkpoint");
        }
    }

    if (s.lookahead && !validTokenLocation(*s.lookahead)) {
        throw std::invalid_argument("invalid lookahead token in lexer checkpoint");
    }
    offset_=s.offset;line_=s.line;column_=s.column;atLineStart_=s.atLineStart;
    finished_=s.finished;lastTokenKind_=s.lastTokenKind;indentation_=s.indentation;delimiters_=s.delimiters;
    pending_=s.pending;lookahead_=s.lookahead;errors_=s.errors;
}
LexResult Lexer::tokenize(){
    reset();LexResult result;
    for(;;){Token t=nextToken();const bool done=t.kind==TokenKind::EndOfFile;result.tokens.push_back(std::move(t));if(done)break;}
    result.errors=errors_;return result;
}

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(KwReserved);
        BASIC_C_TOKEN(Power);
        BASIC_C_TOKEN(IntegerDivide);
        BASIC_C_TOKEN(PlusPlus);
        BASIC_C_TOKEN(MinusMinus);
        BASIC_C_TOKEN(PowerEqual);
        BASIC_C_TOKEN(IntegerDivideEqual);
        BASIC_C_TOKEN(LogicalXor);
        BASIC_C_TOKEN(ShiftRightUnsigned);
        BASIC_C_TOKEN(ShiftRightUnsignedEqual);
        BASIC_C_TOKEN(At);
        BASIC_C_TOKEN(Dollar);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
        BASIC_C_TOKEN(PlusEqual);
        BASIC_C_TOKEN(MinusEqual);
        BASIC_C_TOKEN(StarEqual);
        BASIC_C_TOKEN(SlashEqual);
        BASIC_C_TOKEN(PercentEqual);
        BASIC_C_TOKEN(Ampersand);
        BASIC_C_TOKEN(Pipe);
        BASIC_C_TOKEN(Caret);
        BASIC_C_TOKEN(Tilde);
        BASIC_C_TOKEN(AmpersandEqual);
        BASIC_C_TOKEN(PipeEqual);
        BASIC_C_TOKEN(CaretEqual);
        BASIC_C_TOKEN(ShiftLeft);
        BASIC_C_TOKEN(ShiftRight);
        BASIC_C_TOKEN(ShiftLeftEqual);
        BASIC_C_TOKEN(ShiftRightEqual);
        BASIC_C_TOKEN(Question);
        BASIC_C_TOKEN(QuestionQuestion);
        BASIC_C_TOKEN(QuestionDot);
        BASIC_C_TOKEN(DoubleColon);
        BASIC_C_TOKEN(Semicolon);
        BASIC_C_TOKEN(FatArrow);
        BASIC_C_TOKEN(Range);
        BASIC_C_TOKEN(RangeInclusive);
        BASIC_C_TOKEN(Ellipsis);
        BASIC_C_TOKEN(Spaceship);
        BASIC_C_TOKEN(DotStar);
        BASIC_C_TOKEN(ArrowStar);
        BASIC_C_TOKEN(CustomOperator);
        BASIC_C_TOKEN(RangeExclusive);
        BASIC_C_TOKEN(QuestionLeftBracket);
        BASIC_C_TOKEN(NullCoalescingEqual);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc