#include "argonc/cmm/SourcePipeline.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>
#include <vector>

namespace argonc::cmm::source {
namespace {

struct Delimiter {
    char value;
    std::size_t offset;
};

bool identifierStart(unsigned char c) noexcept {
    return c == '_' || std::isalpha(c) || c >= 0x80;
}

bool identifierContinue(unsigned char c) noexcept {
    return c == '_' || std::isalnum(c) || c >= 0x80;
}

bool isArgonAttribute(const std::string& source, std::size_t offset) {
    if (offset >= source.size() || source[offset] != '#') return false;
    std::size_t end = offset + 1;
    while (end < source.size() &&
           identifierContinue(static_cast<unsigned char>(source[end]))) ++end;
    if (end == offset + 1) return false;
    const std::string_view name(source.data() + offset + 1, end - offset - 1);
    constexpr std::string_view attributes[] = {
        "state", "binding", "observedobject", "environment",
        "query", "bindable", "event"
    };
    for (const std::string_view attribute : attributes)
        if (name == attribute) return true;
    return false;
}

char matchingClose(char open) noexcept {
    switch (open) {
    case '(': return ')';
    case '[': return ']';
    case '{': return '}';
    default: return '\0';
    }
}

} // namespace

Result Pipeline::run(const std::string& source) {
    Result result;
    result.source = source;
    result.tokens.reserve(source.size() / 3);

    std::vector<Delimiter> delimiters;
    delimiters.reserve(16);
    std::vector<std::pair<std::size_t, std::size_t>> bracePairs;
    bracePairs.reserve(16);
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;

    const auto advance = [&](std::size_t& at, std::size_t& currentLine,
                             std::size_t& currentColumn) {
        if (source[at] == '\r') {
            ++at;
            if (at < source.size() && source[at] == '\n') ++at;
            ++currentLine;
            currentColumn = 1;
        } else if (source[at] == '\n') {
            ++at;
            ++currentLine;
            currentColumn = 1;
        } else {
            ++at;
            ++currentColumn;
        }
    };

    const auto emit = [&](TokenKind kind, std::size_t begin,
                          std::size_t end, std::size_t tokenLine,
                          std::size_t tokenColumn) {
        result.tokens.push_back({kind, begin, end, tokenLine, tokenColumn});
    };

    while (offset < source.size()) {
        const unsigned char c = static_cast<unsigned char>(source[offset]);
        if (c == ' ' || c == '\t' || c == '\f' || c == '\v') {
            ++offset;
            ++column;
            continue;
        }

        if (c == '\r' || c == '\n') {
            const std::size_t begin = offset;
            const std::size_t tokenLine = line;
            const std::size_t tokenColumn = column;
            advance(offset, line, column);
            emit(TokenKind::Newline, begin, offset, tokenLine, tokenColumn);
            continue;
        }

        // Match the lexer's Swift-style raw string delimiters before
        // interpreting '#' as a line comment or 'r' as an identifier.
        if (c == '#' || c == 'r') {
            std::size_t cursor = offset;
            if (source[cursor] == 'r') ++cursor;
            std::size_t hashCount = 0;
            while (cursor < source.size() && source[cursor] == '#') {
                ++cursor;
                ++hashCount;
            }
            if (cursor < source.size() && source[cursor] == '"') {
                const std::size_t begin = offset;
                const std::size_t tokenLine = line;
                const std::size_t tokenColumn = column;
                const std::size_t prefixWidth = cursor - offset;
                for (std::size_t index = 0; index < prefixWidth; ++index)
                    advance(offset, line, column);
                const bool triple = offset + 2 < source.size() &&
                    source[offset + 1] == '"' && source[offset + 2] == '"';
                const std::size_t quoteWidth = triple ? 3 : 1;
                for (std::size_t index = 0; index < quoteWidth; ++index)
                    advance(offset, line, column);
                const std::string terminator =
                    std::string(triple ? "\"\"\"" : "\"") +
                    std::string(hashCount, '#');
                bool closed = false;
                while (offset < source.size()) {
                    if (source.compare(offset, terminator.size(), terminator) == 0) {
                        for (std::size_t index = 0; index < terminator.size(); ++index)
                            advance(offset, line, column);
                        closed = true;
                        break;
                    }
                    advance(offset, line, column);
                }
                if (!closed) {
                    result.diagnostics.push_back({
                        "unterminated raw string literal", begin
                    });
                    break;
                }
                emit(TokenKind::String, begin, offset, tokenLine, tokenColumn);
                continue;
            }
        }

        // Swift-style ArgonUI attributes beginning with # are syntax,
        // not comments. Preserve their marker as punctuation so the CMM
        // binding planner can still see a same-line let/var declaration.
        if (c == '#' && isArgonAttribute(source, offset)) {
            emit(TokenKind::Punctuation, offset, offset + 1, line, column);
            ++offset;
            ++column;
            continue;
        }

        // Argon supports both # and // line comments. Ignore delimiters and
        // quote characters inside comments; preserve the terminating newline.
        if (c == '#' || (c == '/' && offset + 1 < source.size() &&
                         source[offset + 1] == '/')) {
            while (offset < source.size() && source[offset] != '\r' &&
                   source[offset] != '\n') {
                ++offset;
                ++column;
            }
            continue;
        }

        // Block comments nest, matching the Argon lexer.
        if (c == '/' && offset + 1 < source.size() && source[offset + 1] == '*') {
            const std::size_t commentStart = offset;
            const std::size_t commentLine = line;
            const std::size_t commentColumn = column;
            offset += 2;
            column += 2;
            std::size_t depth = 1;
            while (offset < source.size() && depth != 0) {
                if (source[offset] == '/' && offset + 1 < source.size() &&
                    source[offset + 1] == '*') {
                    offset += 2;
                    column += 2;
                    ++depth;
                } else if (source[offset] == '*' && offset + 1 < source.size() &&
                           source[offset + 1] == '/') {
                    offset += 2;
                    column += 2;
                    --depth;
                } else if (source[offset] == '\r' || source[offset] == '\n') {
                    const std::size_t newlineBegin = offset;
                    const std::size_t newlineLine = line;
                    const std::size_t newlineColumn = column;
                    advance(offset, line, column);
                    emit(TokenKind::Newline, newlineBegin, offset,
                         newlineLine, newlineColumn);
                } else {
                    advance(offset, line, column);
                }
            }
            if (depth != 0) {
                result.diagnostics.push_back({
                    "unterminated block comment", commentStart
                });
                (void)commentLine;
                (void)commentColumn;
                break;
            }
            continue;
        }

        const std::size_t begin = offset;
        const std::size_t tokenLine = line;
        const std::size_t tokenColumn = column;

        if (c == '"' || c == '\'') {
            const char quote = static_cast<char>(c);
            const bool triple = quote == '"' && offset + 2 < source.size() &&
                source[offset + 1] == quote && source[offset + 2] == quote;
            const std::size_t quoteWidth = triple ? 3 : 1;
            offset += quoteWidth;
            column += quoteWidth;
            bool closed = false;
            while (offset < source.size()) {
                if (source[offset] == '\\') {
                    ++offset;
                    ++column;
                    if (offset < source.size())
                        advance(offset, line, column);
                    continue;
                }
                if (triple) {
                    if (source[offset] == quote && offset + 2 < source.size() &&
                        source[offset + 1] == quote && source[offset + 2] == quote) {
                        offset += 3;
                        column += 3;
                        closed = true;
                        break;
                    }
                    advance(offset, line, column);
                    continue;
                }
                if (source[offset] == quote) {
                    ++offset;
                    ++column;
                    closed = true;
                    break;
                }
                if (source[offset] == '\r' || source[offset] == '\n') break;
                advance(offset, line, column);
            }
            if (!closed) {
                result.diagnostics.push_back({
                    "unterminated string literal", begin
                });
                break;
            }
            emit(TokenKind::String, begin, offset, tokenLine, tokenColumn);
            continue;
        }

        if (identifierStart(c)) {
            ++offset;
            ++column;
            while (offset < source.size() &&
                   identifierContinue(static_cast<unsigned char>(source[offset]))) {
                ++offset;
                ++column;
            }
            emit(TokenKind::Identifier, begin, offset, tokenLine, tokenColumn);
            continue;
        }

        if (std::isdigit(c)) {
            ++offset;
            ++column;
            while (offset < source.size()) {
                const unsigned char next = static_cast<unsigned char>(source[offset]);
                if (!std::isalnum(next) && next != '_' && next != '.') break;
                ++offset;
                ++column;
            }
            emit(TokenKind::Number, begin, offset, tokenLine, tokenColumn);
            continue;
        }

        const char punctuation = static_cast<char>(c);
        if (matchingClose(punctuation) != '\0') {
            delimiters.push_back({punctuation, begin});
        } else if (punctuation == ')' || punctuation == ']' || punctuation == '}') {
            if (delimiters.empty() ||
                matchingClose(delimiters.back().value) != punctuation) {
                result.diagnostics.push_back({
                    "unmatched closing delimiter", begin
                });
                break;
            }
            if (punctuation == '}') {
                const Delimiter open = delimiters.back();
                if (open.value == '{') bracePairs.emplace_back(open.offset, begin);
            }
            delimiters.pop_back();
        }

        ++offset;
        ++column;
        emit(TokenKind::Punctuation, begin, offset, tokenLine, tokenColumn);
    }

    if (result.diagnostics.empty() && !delimiters.empty()) {
        result.diagnostics.push_back({
            "unclosed delimiter", delimiters.back().offset
        });
    }

    // Plan lexical lifetimes for local let/var/const bindings. This
    // conservative source analysis records lexical scopes, reads and writes,
    // return/call/closure/heap-store escapes, and aggregate/alias dependencies.
    // It intentionally does not claim typed borrow checking or full CFG
    // precision; ambiguous external calls and escaping closures are promoted.
    if (result.diagnostics.empty()) {
        std::vector<bool> declarationName(result.tokens.size(), false);
        for (std::size_t index = 0; index + 1 < result.tokens.size(); ++index) {
            const Token& keyword = result.tokens[index];
            const Token& name = result.tokens[index + 1];
            if (keyword.kind != TokenKind::Identifier ||
                name.kind != TokenKind::Identifier ||
                keyword.line != name.line || name.column <= 1) continue;
            const std::string_view word(source.data() + keyword.begin,
                                        keyword.end - keyword.begin);
            if (word != "let" && word != "var" && word != "const") continue;

            BindingLifetime lifetime;
            lifetime.name.assign(source.data() + name.begin, name.end - name.begin);
            lifetime.declarationOffset = name.begin;
            lifetime.lastUseOffset = name.begin;
            lifetime.mutableBinding = word == "var";
            lifetime.scopeEndOffset = source.size();
            // Attributes such as #state precede the binding keyword on the
            // same line. Use the line's first token for indentation scope,
            // not the shifted column of "var"/"let" after the attribute.
            std::size_t bindingIndent = keyword.column;
            std::size_t lineStart = index;
            while (lineStart > 0 &&
                   result.tokens[lineStart - 1].line == keyword.line)
                --lineStart;
            for (std::size_t prefix = lineStart; prefix < index; ++prefix) {
                if (result.tokens[prefix].kind == TokenKind::Punctuation &&
                    source[result.tokens[prefix].begin] == '#') {
                    bindingIndent = result.tokens[prefix].column;
                    break;
                }
            }
            for (std::size_t next = index + 2; next < result.tokens.size(); ++next) {
                const Token& candidate = result.tokens[next];
                if (candidate.line > name.line && candidate.column < bindingIndent) {
                    lifetime.scopeEndOffset = candidate.begin;
                    break;
                }
            }
            // Braced Argon blocks define lexical scope independently of
            // indentation. Prefer the innermost enclosing brace pair when
            // one exists; otherwise retain the indentation-based scope end.
            std::size_t enclosingBraceWidth = source.size() + 1;
            for (const auto& [openOffset, closeOffset] : bracePairs) {
                if (openOffset >= name.begin || closeOffset <= name.begin) continue;
                const std::size_t width = closeOffset - openOffset;
                if (width < enclosingBraceWidth) {
                    enclosingBraceWidth = width;
                    lifetime.scopeEndOffset = closeOffset;
                }
            }
            declarationName[index + 1] = true;
            result.lifetimes.push_back(std::move(lifetime));
        }

        // Mark complete return-expression spans, including expressions
        // continued across newlines inside delimiters or after an operator.
        std::vector<bool> returnExpressionToken(result.tokens.size(), false);
        std::vector<char> returnDelimiters;
        bool inReturnExpression = false;
        std::size_t returnBaseDepth = 0;
        for (std::size_t tokenIndex = 0; tokenIndex < result.tokens.size(); ++tokenIndex) {
            const Token& current = result.tokens[tokenIndex];
            if (current.kind == TokenKind::Newline) {
                if (inReturnExpression && returnDelimiters.size() == returnBaseDepth) {
                    std::size_t previous = tokenIndex;
                    while (previous > 0 &&
                           result.tokens[previous - 1].kind == TokenKind::Newline) --previous;
                    bool operatorContinuation = false;
                    if (previous > 0 &&
                        result.tokens[previous - 1].kind == TokenKind::Punctuation) {
                        const char operation = source[result.tokens[previous - 1].begin];
                        operatorContinuation = operation == '+' || operation == '-' ||
                            operation == '*' || operation == '/' || operation == '%' ||
                            operation == '=' || operation == '.' || operation == ',' ||
                            operation == '&' || operation == '|' || operation == '^' ||
                            operation == '<' || operation == '>' || operation == '?';
                    }
                    if (!operatorContinuation) inReturnExpression = false;
                }
                continue;
            }
            if (current.kind == TokenKind::Identifier) {
                const std::string_view word(
                    source.data() + current.begin, current.end - current.begin);
                if (word == "return") {
                    inReturnExpression = true;
                    returnBaseDepth = returnDelimiters.size();
                    continue;
                }
                if (inReturnExpression) returnExpressionToken[tokenIndex] = true;
            }
            if (current.kind == TokenKind::Punctuation) {
                const char punctuation = source[current.begin];
                if (punctuation == ';' && inReturnExpression &&
                    returnDelimiters.size() == returnBaseDepth) {
                    inReturnExpression = false;
                    continue;
                }
                if (punctuation == '(' || punctuation == '[' || punctuation == '{')
                    returnDelimiters.push_back(punctuation);
                else if (punctuation == ')' || punctuation == ']' || punctuation == '}') {
                    if (!returnDelimiters.empty()) returnDelimiters.pop_back();
                }
            }
        }

        for (std::size_t index = 0; index < result.tokens.size(); ++index) {
            const Token& token = result.tokens[index];
            if (token.kind != TokenKind::Identifier || declarationName[index]) continue;
            const std::string_view spelling(source.data() + token.begin,
                                            token.end - token.begin);
            // Lambda parameter declarations are not reads of same-named
            // outer locals. Find the nearest preceding fn(...) parameter list
            // and recognize only top-level parameter-start identifiers.
            bool lambdaParameterDeclaration = false;
            for (std::size_t lambdaIndex = index; lambdaIndex > 0;) {
                --lambdaIndex;
                const Token& candidate = result.tokens[lambdaIndex];
                if (candidate.kind != TokenKind::Identifier ||
                    source.compare(candidate.begin, candidate.end - candidate.begin, "fn") != 0)
                    continue;
                const std::size_t open = lambdaIndex + 1;
                if (open >= result.tokens.size() ||
                    result.tokens[open].kind != TokenKind::Punctuation ||
                    source[result.tokens[open].begin] != '(') break;
                std::size_t depth = 1;
                for (std::size_t cursor = open + 1; cursor < index; ++cursor) {
                    const Token& part = result.tokens[cursor];
                    if (part.kind == TokenKind::Punctuation) {
                        const char punctuation = source[part.begin];
                        if (punctuation == '(' || punctuation == '[' ||
                            punctuation == '{' || punctuation == '<') ++depth;
                        else if ((punctuation == ')' || punctuation == ']' ||
                                  punctuation == '}' || punctuation == '>') && depth > 1)
                            --depth;
                        else if (punctuation == ',' && depth == 1 &&
                                 cursor + 1 == index)
                            lambdaParameterDeclaration = true;
                    }
                }
                if (index == open + 1) lambdaParameterDeclaration = true;
                break;
            }
            if (lambdaParameterDeclaration) continue;

            std::size_t binding = result.lifetimes.size();
            std::size_t latestDeclaration = 0;
            for (std::size_t candidate = 0; candidate < result.lifetimes.size(); ++candidate) {
                const BindingLifetime& lifetime = result.lifetimes[candidate];
                if (lifetime.name == spelling &&
                    lifetime.declarationOffset < token.begin &&
                    token.begin < lifetime.scopeEndOffset &&
                    lifetime.declarationOffset >= latestDeclaration) {
                    binding = candidate;
                    latestDeclaration = lifetime.declarationOffset;
                }
            }
            if (binding == result.lifetimes.size()) continue;

            BindingLifetime& lifetime = result.lifetimes[binding];
            // Distinguish a direct assignment target from a value read. The
            // scanner emits one-character punctuation tokens, so a single
            // '=' immediately after the identifier is assignment unless it
            // begins '==' or '=>'. Compound assignments are also writes.
            bool writeTarget = false;
            bool readModifyWrite = false;
            bool compound = false;
            bool postfixIncrement = false;
            if (index + 1 < result.tokens.size() &&
                result.tokens[index + 1].kind == TokenKind::Punctuation) {
                const char next = source[result.tokens[index + 1].begin];
                const bool equality = next == '=' && index + 2 < result.tokens.size() &&
                    result.tokens[index + 2].kind == TokenKind::Punctuation &&
                    source[result.tokens[index + 2].begin] == '=';
                const bool arrow = next == '=' && index + 2 < result.tokens.size() &&
                    result.tokens[index + 2].kind == TokenKind::Punctuation &&
                    source[result.tokens[index + 2].begin] == '>';
                compound = (next == '+' || next == '-' || next == '*' ||
                    next == '/' || next == '%' || next == '&' || next == '|' ||
                    next == '^') && index + 2 < result.tokens.size() &&
                    result.tokens[index + 2].kind == TokenKind::Punctuation &&
                    source[result.tokens[index + 2].begin] == '=';
                postfixIncrement = (next == '+' || next == '-') &&
                    index + 2 < result.tokens.size() &&
                    result.tokens[index + 2].kind == TokenKind::Punctuation &&
                    source[result.tokens[index + 2].begin] == next &&
                    result.tokens[index + 1].end == result.tokens[index + 2].begin;
                writeTarget = (next == '=' && !equality && !arrow) || compound ||
                    postfixIncrement;
            }
            const bool prefixIncrement = index >= 2 &&
                result.tokens[index - 1].kind == TokenKind::Punctuation &&
                result.tokens[index - 2].kind == TokenKind::Punctuation &&
                source[result.tokens[index - 1].begin] ==
                    source[result.tokens[index - 2].begin] &&
                (source[result.tokens[index - 1].begin] == '+' ||
                 source[result.tokens[index - 1].begin] == '-') &&
                result.tokens[index - 2].end == result.tokens[index - 1].begin &&
                result.tokens[index - 1].end == token.begin;
            readModifyWrite = compound || postfixIncrement || prefixIncrement;
            writeTarget = writeTarget || prefixIncrement;
            lifetime.lastUseOffset = token.begin;
            if (!writeTarget || readModifyWrite) {
                ++lifetime.useCount;
                result.operations.push_back({
                    OperationKind::UseBinding, binding, token.begin
                });
            }
            if (writeTarget) {
                ++lifetime.writeCount;
                result.operations.push_back({
                    OperationKind::WriteBinding, binding, token.begin
                });
            }
            // A returned value escapes even when the expression spans lines.
            const bool returnedFromScope =
                !writeTarget && returnExpressionToken[index];

            // Storing a local into a field or indexed aggregate can outlive
            // the current lexical scope. A plain assignment to another local
            // remains an alias edge and is handled by dependency propagation.
            bool storedOutsideLocal = false;
            if (!writeTarget) {
                for (std::size_t previous = index; previous > 0;) {
                    --previous;
                    const Token& candidate = result.tokens[previous];
                    if (candidate.kind == TokenKind::Newline) break;
                    if (candidate.kind != TokenKind::Punctuation ||
                        source[candidate.begin] != '=') continue;
                    if (previous == 0) break;
                    const Token& lhs = result.tokens[previous - 1];
                    if (lhs.kind == TokenKind::Punctuation &&
                        (source[lhs.begin] == '.' || source[lhs.begin] == ']')) {
                        storedOutsideLocal = true;
                    } else if (lhs.kind == TokenKind::Identifier &&
                               !declarationName[previous - 1]) {
                        const std::string_view lhsName(
                            source.data() + lhs.begin, lhs.end - lhs.begin);
                        bool localTarget = false;
                        for (const BindingLifetime& candidate : result.lifetimes) {
                            if (candidate.name == lhsName &&
                                candidate.declarationOffset < lhs.begin &&
                                lhs.begin < candidate.scopeEndOffset) {
                                localTarget = true;
                                break;
                            }
                        }
                        storedOutsideLocal = !localTarget;
                        if (previous >= 2 &&
                            result.tokens[previous - 2].kind == TokenKind::Punctuation &&
                            (source[result.tokens[previous - 2].begin] == '.' ||
                             source[result.tokens[previous - 2].begin] == ']'))
                            storedOutsideLocal = true;
                    }
                    break;
                }
            }

            // Passing a local to an unknown call is conservatively treated as
            // an escape until typed noescape contracts are available.
            bool passedToCall = false;
            std::size_t nestedClosers = 0;
            for (std::size_t previousIndex = index; !writeTarget && previousIndex > 0;) {
                --previousIndex;
                const Token& previous = result.tokens[previousIndex];
                if (previous.kind != TokenKind::Punctuation) continue;
                const char punctuation = source[previous.begin];
                if (punctuation == ')') {
                    ++nestedClosers;
                } else if (punctuation == '(') {
                    if (nestedClosers != 0) {
                        --nestedClosers;
                        continue;
                    }
                    if (previousIndex > 0) {
                        const Token& callee = result.tokens[previousIndex - 1];
                        if (callee.kind == TokenKind::Identifier) {
                            const std::string_view calleeName(
                                source.data() + callee.begin, callee.end - callee.begin);
                            const bool controlOrReturn = calleeName == "if" ||
                                calleeName == "while" || calleeName == "for" ||
                                calleeName == "switch" || calleeName == "match" ||
                                calleeName == "return" || calleeName == "fn";
                            if (controlOrReturn) break;
                            passedToCall = true;
                            break;
                        }
                    }
                    // This opening parenthesis may only group the expression.
                    // Continue outward so consume((value)) is still recognized.
                } else if (punctuation == ';') {
                    break;
                }
            }

            // Capturing an outer local in a closure is conservatively an
            // escape. This intentionally prefers a longer-lived storage
            // class until the language has typed closure-escape contracts.
            bool capturedByLambda = false;
            bool shadowsWithLambdaParameter = false;
            for (std::size_t lambdaIndex = index; lambdaIndex > 0;) {
                --lambdaIndex;
                const Token& lambdaToken = result.tokens[lambdaIndex];
                if (lambdaToken.kind != TokenKind::Identifier ||
                    source.compare(lambdaToken.begin, lambdaToken.end - lambdaToken.begin, "fn") != 0 ||
                    lambdaToken.begin <= lifetime.declarationOffset) continue;
                const std::size_t open = lambdaIndex + 1;
                if (open >= result.tokens.size() ||
                    result.tokens[open].kind != TokenKind::Punctuation ||
                    source[result.tokens[open].begin] != '(') continue;
                std::size_t close = open + 1;
                std::size_t nesting = 1;
                std::vector<std::string_view> lambdaParameters;
                for (; close < result.tokens.size() && nesting != 0; ++close) {
                    const Token& parameterToken = result.tokens[close];
                    if (parameterToken.kind == TokenKind::Punctuation) {
                        const char punctuation = source[parameterToken.begin];
                        if (punctuation == '(') ++nesting;
                        else if (punctuation == ')') --nesting;
                        else if (punctuation == ',' && nesting == 1) continue;
                    }
                    if (nesting == 1 && parameterToken.kind == TokenKind::Identifier) {
                        const bool parameterPosition = close == open + 1 ||
                            (close > open + 1 &&
                             result.tokens[close - 1].kind == TokenKind::Punctuation &&
                             source[result.tokens[close - 1].begin] == ',');
                        if (parameterPosition)
                            lambdaParameters.emplace_back(
                                source.data() + parameterToken.begin,
                                parameterToken.end - parameterToken.begin);
                    }
                }
                if (nesting != 0 || close == 0) continue;
                const std::size_t closeIndex = close - 1;
                bool expressionBody = false;
                std::size_t bodyStart = close;
                for (std::size_t cursor = close; cursor + 1 < result.tokens.size(); ++cursor) {
                    if (result.tokens[cursor].line != result.tokens[closeIndex].line) break;
                    if (result.tokens[cursor].kind == TokenKind::Punctuation &&
                        source[result.tokens[cursor].begin] == '=' &&
                        result.tokens[cursor + 1].kind == TokenKind::Punctuation &&
                        source[result.tokens[cursor + 1].begin] == '>') {
                        expressionBody = true;
                        bodyStart = cursor + 2;
                        break;
                    }
                }
                std::size_t lambdaLineStart = lambdaIndex;
                while (lambdaLineStart > 0 &&
                       result.tokens[lambdaLineStart - 1].line == lambdaToken.line)
                    --lambdaLineStart;
                const std::size_t lambdaIndent =
                    result.tokens[lambdaLineStart].column;
                bool insideBody = expressionBody && token.line == lambdaToken.line &&
                    index >= bodyStart;
                if (!expressionBody) {
                    // Braced closure bodies do not depend on indentation.
                    // Select the first brace pair opened after the parameter
                    // list that encloses this candidate use.
                    std::size_t bodyBraceOpen = source.size() + 1;
                    for (const auto& [openOffset, closeOffset] : bracePairs) {
                        if (openOffset < result.tokens[closeIndex].end ||
                            openOffset >= token.begin || closeOffset <= token.begin)
                            continue;
                        bodyBraceOpen = std::min(bodyBraceOpen, openOffset);
                    }
                    if (bodyBraceOpen <= token.begin) {
                        insideBody = true;
                    } else {
                    std::size_t firstBody = result.tokens.size();
                    for (std::size_t cursor = close; cursor < result.tokens.size(); ++cursor) {
                        if (result.tokens[cursor].kind == TokenKind::Newline) continue;
                        if (result.tokens[cursor].line > result.tokens[closeIndex].line) {
                            firstBody = cursor;
                            break;
                        }
                        if (result.tokens[cursor].line > token.line) break;
                    }
                    if (firstBody < result.tokens.size() &&
                        result.tokens[firstBody].column > lambdaIndent &&
                        index >= firstBody) {
                        insideBody = true;
                        for (std::size_t cursor = firstBody; cursor < index; ++cursor) {
                            if (result.tokens[cursor].line > result.tokens[firstBody].line &&
                                result.tokens[cursor].column <= lambdaIndent) {
                                insideBody = false;
                                break;
                            }
                        }
                    }
                    }
                }
                if (!insideBody) continue;
                const bool isParameter = std::find(
                    lambdaParameters.begin(), lambdaParameters.end(), spelling
                ) != lambdaParameters.end();
                if (isParameter) {
                    shadowsWithLambdaParameter = true;
                    break;
                }
                capturedByLambda = true;
                break;
            }

            if (shadowsWithLambdaParameter) {
                if (writeTarget) {
                    if (lifetime.writeCount != 0) --lifetime.writeCount;
                } else if (lifetime.useCount != 0) {
                    --lifetime.useCount;
                }
                if (!result.operations.empty() &&
                    result.operations.back().bindingIndex == binding &&
                    result.operations.back().offset == token.begin &&
                    (result.operations.back().kind == OperationKind::UseBinding ||
                     result.operations.back().kind == OperationKind::WriteBinding))
                    result.operations.pop_back();
                lifetime.lastUseOffset = lifetime.declarationOffset;
                for (const PlannedOperation& operation : result.operations) {
                    if ((operation.kind == OperationKind::UseBinding ||
                         operation.kind == OperationKind::WriteBinding) &&
                        operation.bindingIndex == binding)
                        lifetime.lastUseOffset = std::max(
                            lifetime.lastUseOffset, operation.offset);
                }
                continue;
            }

            if (capturedByLambda) {
                result.operations.push_back({
                    OperationKind::CaptureBinding, binding, token.begin
                });
            }
            if ((returnedFromScope || passedToCall || storedOutsideLocal ||
                 capturedByLambda) && !lifetime.escapes) {
                lifetime.escapes = true;
                result.operations.push_back({
                    OperationKind::EscapeBinding, binding, token.begin
                });
            }
        }

        // Preserve ownership dependencies through local aliases and
        // aggregate initializers. If an aggregate/alias later escapes, the
        // values stored inside it must be promoted as well.
        for (std::size_t bindingIndex = 0;
             bindingIndex < result.lifetimes.size(); ++bindingIndex) {
            BindingLifetime& owner = result.lifetimes[bindingIndex];
            std::size_t declarationToken = result.tokens.size();
            for (std::size_t tokenIndex = 0; tokenIndex < result.tokens.size(); ++tokenIndex) {
                const Token& candidate = result.tokens[tokenIndex];
                if (candidate.begin == owner.declarationOffset) {
                    declarationToken = tokenIndex;
                    break;
                }
            }
            if (declarationToken == result.tokens.size()) continue;
            std::size_t expressionEnd = declarationToken + 1;
            std::size_t initializerDepth = 0;
            while (expressionEnd < result.tokens.size()) {
                const Token& candidate = result.tokens[expressionEnd];
                if (candidate.kind == TokenKind::Newline &&
                    initializerDepth == 0) break;
                if (candidate.kind == TokenKind::Punctuation) {
                    const char punctuation = source[candidate.begin];
                    if (punctuation == ';' && initializerDepth == 0) break;
                    if (punctuation == '(' || punctuation == '[' ||
                        punctuation == '{') ++initializerDepth;
                    else if ((punctuation == ')' || punctuation == ']' ||
                              punctuation == '}') && initializerDepth != 0)
                        --initializerDepth;
                }
                ++expressionEnd;
            }
            std::size_t initializerStart = expressionEnd;
            for (std::size_t cursor = declarationToken + 1;
                 cursor < expressionEnd; ++cursor) {
                if (result.tokens[cursor].kind == TokenKind::Punctuation &&
                    source[result.tokens[cursor].begin] == '=') {
                    initializerStart = cursor + 1;
                    break;
                }
            }
            bool aggregateInitializer = false;
            std::size_t initializerIdentifierCount = 0;
            std::size_t initializerSignificantCount = 0;
            bool tupleInitializer = false;
            std::size_t parenDepth = 0;
            for (std::size_t cursor = initializerStart;
                 cursor < expressionEnd; ++cursor) {
                const Token& candidate = result.tokens[cursor];
                if (candidate.kind == TokenKind::Newline) continue;
                ++initializerSignificantCount;
                if (candidate.kind == TokenKind::Identifier)
                    ++initializerIdentifierCount;
                if (candidate.kind == TokenKind::Punctuation) {
                    const char punctuation = source[candidate.begin];
                    aggregateInitializer = aggregateInitializer ||
                        punctuation == '[' || punctuation == '{';
                    if (punctuation == '(') ++parenDepth;
                    else if (punctuation == ')' && parenDepth != 0) --parenDepth;
                    else if (punctuation == ',' && parenDepth == 1)
                        tupleInitializer = true;
                }
            }
            aggregateInitializer = aggregateInitializer || tupleInitializer;
            const bool simpleAliasInitializer =
                initializerSignificantCount == 1 && initializerIdentifierCount == 1;
            if (aggregateInitializer || simpleAliasInitializer) {
                for (std::size_t cursor = initializerStart;
                     cursor < expressionEnd; ++cursor) {
                    const Token& candidate = result.tokens[cursor];
                    if (candidate.kind != TokenKind::Identifier) continue;
                    const std::string_view spelling(
                        source.data() + candidate.begin, candidate.end - candidate.begin);
                    // Only a standalone aggregate element creates an alias/
                    // containment edge. Identifiers used by arithmetic,
                    // indexing, member access, or calls are evaluated to a
                    // value and must not be promoted as if stored by reference.
                    const auto punctuationAt = [&](std::size_t token) {
                        if (token >= result.tokens.size() ||
                            result.tokens[token].kind != TokenKind::Punctuation)
                            return '\0';
                        return source[result.tokens[token].begin];
                    };
                    const auto aggregateOpening = [&](std::size_t before) {
                        std::size_t depth = 0;
                        for (std::size_t position = before + 1;
                             position > initializerStart;) {
                            --position;
                            const char punctuation = punctuationAt(position);
                            if (punctuation == ')' || punctuation == ']' ||
                                punctuation == '}') {
                                ++depth;
                            } else if (punctuation == '(' || punctuation == '[' ||
                                       punctuation == '{') {
                                if (depth == 0) return position;
                                --depth;
                            }
                        }
                        return result.tokens.size();
                    };
                    std::size_t previousSignificant = cursor;
                    while (previousSignificant > initializerStart) {
                        --previousSignificant;
                        if (result.tokens[previousSignificant].kind != TokenKind::Newline)
                            break;
                    }
                    const char previousPunctuation = previousSignificant < cursor
                        ? punctuationAt(previousSignificant) : '\0';
                    const bool elementBoundary =
                        previousPunctuation == '[' || previousPunctuation == '(' ||
                        previousPunctuation == '{' || previousPunctuation == ',' ||
                        previousPunctuation == ':';
                    const std::size_t openingToken = elementBoundary
                        ? (previousPunctuation == '[' || previousPunctuation == '(' ||
                           previousPunctuation == '{'
                            ? previousSignificant : aggregateOpening(previousSignificant))
                        : result.tokens.size();
                    bool aggregateContext = openingToken < result.tokens.size();
                    if (aggregateContext && openingToken != initializerStart) {
                        if (openingToken == 0) {
                            aggregateContext = true;
                        } else {
                            const Token& beforeOpening = result.tokens[openingToken - 1];
                            const char beforePunctuation = punctuationAt(openingToken - 1);
                            const bool keywordReturn =
                                beforeOpening.kind == TokenKind::Identifier &&
                                source.compare(beforeOpening.begin,
                                    beforeOpening.end - beforeOpening.begin, "return") == 0;
                            aggregateContext = keywordReturn ||
                                beforePunctuation == '=' || beforePunctuation == ',' ||
                                beforePunctuation == ':' || beforePunctuation == '(' ||
                                beforePunctuation == '[' || beforePunctuation == '{';
                        }
                    }
                    std::size_t nextSignificant = cursor + 1;
                    while (nextSignificant < expressionEnd &&
                           result.tokens[nextSignificant].kind == TokenKind::Newline)
                        ++nextSignificant;
                    const bool standaloneElement =
                        aggregateContext && nextSignificant < expressionEnd &&
                        (punctuationAt(nextSignificant) == ']' ||
                         punctuationAt(nextSignificant) == ')' ||
                         punctuationAt(nextSignificant) == '}' ||
                         punctuationAt(nextSignificant) == ',');
                    if (!simpleAliasInitializer && !standaloneElement) continue;
                    // Resolve shadowed names to the nearest preceding
                    // declaration whose lexical scope contains this use.
                    // Choosing the first declaration would incorrectly attach
                    // nested aggregates to an outer binding with the same name.
                    std::size_t sourceIndex = result.lifetimes.size();
                    std::size_t latestDeclaration = 0;
                    for (std::size_t candidateIndex = 0;
                         candidateIndex < result.lifetimes.size(); ++candidateIndex) {
                        if (candidateIndex == bindingIndex) continue;
                        const BindingLifetime& possibleSource =
                            result.lifetimes[candidateIndex];
                        if (possibleSource.name == spelling &&
                            possibleSource.declarationOffset < candidate.begin &&
                            candidate.begin < possibleSource.scopeEndOffset &&
                            possibleSource.declarationOffset >= latestDeclaration) {
                            sourceIndex = candidateIndex;
                            latestDeclaration = possibleSource.declarationOffset;
                        }
                    }
                    if (sourceIndex < result.lifetimes.size() &&
                        std::find(owner.containedBindings.begin(),
                                  owner.containedBindings.end(), sourceIndex) ==
                            owner.containedBindings.end())
                        owner.containedBindings.push_back(sourceIndex);
                }
            }
            owner.aggregateMember = aggregateInitializer &&
                                    !owner.containedBindings.empty();
            if (owner.aggregateMember)
                result.operations.push_back({
                    OperationKind::AggregateBinding, bindingIndex,
                    owner.declarationOffset
                });
        }

        // Escape facts flow backwards through alias/aggregate dependencies.
        // Iterate to a fixed point because aggregates can contain aggregates.
        bool escapeChanged = true;
        while (escapeChanged) {
            escapeChanged = false;
            for (std::size_t ownerIndex = 0;
                 ownerIndex < result.lifetimes.size(); ++ownerIndex) {
                const BindingLifetime& owner = result.lifetimes[ownerIndex];
                if (!owner.escapes) continue;
                for (const std::size_t contained : owner.containedBindings) {
                    if (contained >= result.lifetimes.size() ||
                        result.lifetimes[contained].escapes) continue;
                    BindingLifetime& child = result.lifetimes[contained];
                    child.escapes = true;
                    result.operations.push_back({
                        OperationKind::EscapeBinding, contained,
                        owner.declarationOffset
                    });
                    escapeChanged = true;
                }
            }
        }

        for (std::size_t index = 0; index < result.lifetimes.size(); ++index) {
            BindingLifetime& lifetime = result.lifetimes[index];
            if (lifetime.escapes) {
                lifetime.storageClass = StorageClass::Heap;
            } else {
                // A local used on both sides of an await in an async function
                // must survive suspension and belongs in the coroutine frame.
                std::size_t enclosingFunction = result.tokens.size();
                std::size_t functionScopeEnd = 0;
                bool asyncFunction = false;
                for (std::size_t tokenIndex = 0; tokenIndex < result.tokens.size(); ++tokenIndex) {
                    const Token& candidate = result.tokens[tokenIndex];
                    if (candidate.begin >= lifetime.declarationOffset ||
                        candidate.kind != TokenKind::Identifier)
                        continue;
                    const std::string_view functionWord(
                        source.data() + candidate.begin, candidate.end - candidate.begin);
                    if (functionWord != "fn" && functionWord != "func") continue;
                    const std::size_t functionIndent =
                        tokenIndex > 0 &&
                        result.tokens[tokenIndex - 1].line == candidate.line &&
                        result.tokens[tokenIndex - 1].kind == TokenKind::Identifier &&
                        source.compare(result.tokens[tokenIndex - 1].begin,
                            result.tokens[tokenIndex - 1].end -
                            result.tokens[tokenIndex - 1].begin, "async") == 0
                            ? result.tokens[tokenIndex - 1].column : candidate.column;
                    std::size_t scopeEnd = source.size();
                    for (std::size_t next = tokenIndex + 1; next < result.tokens.size(); ++next) {
                        const Token& following = result.tokens[next];
                        if (following.line > candidate.line &&
                            following.column <= functionIndent) {
                            scopeEnd = following.begin;
                            break;
                        }
                    }
                    // A braced function body is authoritative even when
                    // its contents use a different indentation level.
                    std::size_t functionBraceOpen = source.size() + 1;
                    for (const auto& [openOffset, closeOffset] : bracePairs) {
                        if (openOffset <= candidate.begin ||
                            openOffset >= lifetime.declarationOffset ||
                            closeOffset <= lifetime.declarationOffset)
                            continue;
                        // The first opening brace after the function header
                        // encloses the complete function body, including any
                        // nested lexical blocks.
                        if (openOffset < functionBraceOpen) {
                            functionBraceOpen = openOffset;
                            scopeEnd = closeOffset;
                        }
                    }
                    if (lifetime.declarationOffset >= scopeEnd) continue;
                    if (enclosingFunction == result.tokens.size() ||
                        candidate.begin > result.tokens[enclosingFunction].begin) {
                        enclosingFunction = tokenIndex;
                        functionScopeEnd = scopeEnd;
                        asyncFunction = tokenIndex > 0 &&
                            result.tokens[tokenIndex - 1].kind == TokenKind::Identifier &&
                            source.compare(result.tokens[tokenIndex - 1].begin,
                                result.tokens[tokenIndex - 1].end -
                                result.tokens[tokenIndex - 1].begin, "async") == 0;
                    }
                }
                if (asyncFunction && enclosingFunction < result.tokens.size()) {
                    for (const Token& candidate : result.tokens) {
                        if (candidate.begin <= lifetime.declarationOffset ||
                            candidate.begin >= lifetime.lastUseOffset ||
                            candidate.begin >= functionScopeEnd ||
                            candidate.kind != TokenKind::Identifier) continue;
                        if (source.compare(candidate.begin,
                            candidate.end - candidate.begin, "await") == 0) {
                            lifetime.storageClass = StorageClass::AsyncFrame;
                            break;
                        }
                    }
                }
            }
            // Materialize the pre-lexer keyword phase as typed compiler
            // annotations. These are not source tokens and never reach the
            // normal lexer/parser.
            InternalKeywordKind keyword = InternalKeywordKind::StackStorage;
            switch (lifetime.storageClass) {
            case StorageClass::Stack:
                keyword = InternalKeywordKind::StackStorage;
                break;
            case StorageClass::Heap:
                keyword = InternalKeywordKind::HeapStorage;
                break;
            case StorageClass::AsyncFrame:
                keyword = InternalKeywordKind::AsyncFrameStorage;
                break;
            }
            result.internalKeywords.push_back({
                keyword, index, lifetime.declarationOffset
            });
            result.operations.push_back({
                OperationKind::SelectStorage, index, lifetime.declarationOffset
            });
            result.operations.push_back({
                OperationKind::DeclareBinding, index, lifetime.declarationOffset
            });
            result.operations.push_back({
                OperationKind::EndLifetime, index, lifetime.scopeEndOffset
            });
        }
        std::stable_sort(
            result.operations.begin(), result.operations.end(),
            [](const PlannedOperation& left, const PlannedOperation& right) {
                return left.offset < right.offset;
            }
        );
        result.plannedOperations = result.operations.size();
        result.insertedKeywords = result.internalKeywords.size();

        // Validate the source-level plan before it is consumed by the normal
        // lexer. This catches stale binding indices and inconsistent lifetime
        // facts at the phase boundary instead of propagating them downstream.
        std::vector<std::size_t> uses(result.lifetimes.size(), 0);
        std::vector<std::size_t> writes(result.lifetimes.size(), 0);
        std::vector<std::size_t> declarations(result.lifetimes.size(), 0);
        std::vector<std::size_t> storageSelections(result.lifetimes.size(), 0);
        std::vector<std::size_t> keywordSelections(result.lifetimes.size(), 0);
        for (const InternalKeyword& keyword : result.internalKeywords) {
            if (keyword.bindingIndex >= result.lifetimes.size() ||
                keyword.offset != result.lifetimes[keyword.bindingIndex].declarationOffset) {
                result.diagnostics.push_back({
                    "CMM internal keyword references an invalid binding or offset",
                    keyword.offset
                });
                continue;
            }
            ++keywordSelections[keyword.bindingIndex];
            const StorageClass storage = result.lifetimes[keyword.bindingIndex].storageClass;
            const bool matches =
                (storage == StorageClass::Stack &&
                 keyword.kind == InternalKeywordKind::StackStorage) ||
                (storage == StorageClass::Heap &&
                 keyword.kind == InternalKeywordKind::HeapStorage) ||
                (storage == StorageClass::AsyncFrame &&
                 keyword.kind == InternalKeywordKind::AsyncFrameStorage);
            if (!matches)
                result.diagnostics.push_back({
                    "CMM internal keyword does not match selected storage",
                    keyword.offset
                });
        }
        std::vector<std::size_t> lifetimeEnds(result.lifetimes.size(), 0);
        std::vector<std::size_t> escapes(result.lifetimes.size(), 0);
        std::vector<std::size_t> aggregates(result.lifetimes.size(), 0);
        for (const PlannedOperation& operation : result.operations) {
            if (operation.bindingIndex >= result.lifetimes.size()) {
                result.diagnostics.push_back({
                    "CMM operation references an unknown binding", operation.offset
                });
                continue;
            }
            if (operation.offset > source.size()) {
                result.diagnostics.push_back({
                    "CMM operation lies outside the source buffer", source.size()
                });
                continue;
            }
            switch (operation.kind) {
            case OperationKind::UseBinding:
                ++uses[operation.bindingIndex];
                break;
            case OperationKind::WriteBinding:
                ++writes[operation.bindingIndex];
                break;
            case OperationKind::DeclareBinding:
                ++declarations[operation.bindingIndex];
                break;
            case OperationKind::SelectStorage:
                ++storageSelections[operation.bindingIndex];
                break;
            case OperationKind::EndLifetime:
                ++lifetimeEnds[operation.bindingIndex];
                break;
            case OperationKind::EscapeBinding:
                ++escapes[operation.bindingIndex];
                break;
            case OperationKind::CaptureBinding:
                break;
            case OperationKind::AggregateBinding:
                ++aggregates[operation.bindingIndex];
                break;
            }
        }
        for (std::size_t index = 0; index < result.lifetimes.size(); ++index) {
            const BindingLifetime& lifetime = result.lifetimes[index];
            if (lifetime.name.empty() ||
                lifetime.declarationOffset >= source.size() ||
                lifetime.scopeEndOffset <= lifetime.declarationOffset ||
                lifetime.scopeEndOffset > source.size() ||
                lifetime.lastUseOffset < lifetime.declarationOffset ||
                lifetime.lastUseOffset >= lifetime.scopeEndOffset) {
                result.diagnostics.push_back({
                    "CMM binding has an invalid declaration, use, or scope range",
                    lifetime.declarationOffset
                });
            }
            if (uses[index] != lifetime.useCount ||
                writes[index] != lifetime.writeCount || declarations[index] != 1 ||
                storageSelections[index] != 1 || keywordSelections[index] != 1 ||
                lifetimeEnds[index] != 1 ||
                escapes[index] != (lifetime.escapes ? 1u : 0u) ||
                aggregates[index] != (lifetime.aggregateMember ? 1u : 0u)) {
                result.diagnostics.push_back({
                    "CMM binding facts do not match their planned operations",
                    lifetime.declarationOffset
                });
            }
            for (const std::size_t contained : lifetime.containedBindings) {
                if (contained >= result.lifetimes.size() || contained == index ||
                    (contained < result.lifetimes.size() &&
                     result.lifetimes[contained].declarationOffset >=
                         lifetime.declarationOffset)) {
                    result.diagnostics.push_back({
                        "CMM aggregate/alias dependency is invalid",
                        lifetime.declarationOffset
                    });
                }
            }
            if ((lifetime.escapes &&
                 lifetime.storageClass != StorageClass::Heap) ||
                (!lifetime.escapes &&
                 lifetime.storageClass == StorageClass::Heap)) {
                result.diagnostics.push_back({
                    "CMM escape and storage decisions are inconsistent",
                    lifetime.declarationOffset
                });
            }
        }
    }
    return result;
}

const char* stageName(Stage stage) noexcept {
    switch (stage) {
    case Stage::OperationPlanning: return "CMM operation planning";
    case Stage::LifetimeAnalysis: return "CMM lifetime analysis";
    case Stage::KeywordInsertion: return "CMM keyword insertion";
    case Stage::Lowering: return "CMM lowering";
    case Stage::Optimization: return "CMM optimization";
    }
    return "unknown CMM source stage";
}

} // namespace argonc::cmm::source
