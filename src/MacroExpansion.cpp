#include "basicc/semantic/MacroExpansion.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace basicc::macro {
namespace {

using MacroMap = std::unordered_map<std::string, struct MacroDefinition>;

struct MacroDefinition {
    std::vector<std::string> parameters;
    std::vector<Token> body;
    SourceLocation location{};
};

bool isName(const Token& token, const char* name) {
    return token.kind == TokenKind::Identifier && token.lexeme == name;
}

bool isSeparator(const Token& token) {
    return token.kind == TokenKind::Newline || token.kind == TokenKind::Semicolon;
}

bool matchingClose(TokenKind open, TokenKind close) {
    return (open == TokenKind::LeftParen && close == TokenKind::RightParen) ||
           (open == TokenKind::LeftBracket && close == TokenKind::RightBracket) ||
           (open == TokenKind::LeftBrace && close == TokenKind::RightBrace);
}

class DelimiterStack {
public:
    void push(TokenKind kind) {
        if (overflow_.empty() && size_ < inline_.size()) inline_[size_++] = kind;
        else overflow_.push_back(kind);
    }
    bool empty() const noexcept { return size_ == 0 && overflow_.empty(); }
    TokenKind back() const noexcept {
        return overflow_.empty() ? inline_[size_ - 1] : overflow_.back();
    }
    void pop() noexcept {
        if (!overflow_.empty()) overflow_.pop_back();
        else if (size_ != 0) --size_;
    }
private:
    std::array<TokenKind, 64> inline_{};
    std::size_t size_{0};
    std::vector<TokenKind> overflow_;
};

class ExpansionStack {
public:
    bool contains(std::string_view name) const noexcept {
        for (std::size_t i = 0; i < size_; ++i)
            if (inline_[i] == name) return true;
        for (const auto value : overflow_)
            if (value == name) return true;
        return false;
    }
    void push(std::string_view name) {
        if (overflow_.empty() && size_ < inline_.size()) inline_[size_++] = name;
        else overflow_.push_back(name);
    }
    void pop() noexcept {
        if (!overflow_.empty()) overflow_.pop_back();
        else if (size_ != 0) --size_;
    }
private:
    std::array<std::string_view, 64> inline_{};
    std::size_t size_{0};
    std::vector<std::string_view> overflow_;
};

bool findIndentEnd(const std::vector<Token>& tokens, std::size_t indent,
                   std::size_t end, std::size_t& dedent) {
    if (indent >= end || tokens[indent].kind != TokenKind::Indent) return false;
    std::size_t depth = 1;
    for (std::size_t i = indent + 1; i < end; ++i) {
        if (tokens[i].kind == TokenKind::Indent) {
            ++depth;
        } else if (tokens[i].kind == TokenKind::Dedent) {
            if (--depth == 0) {
                dedent = i;
                return true;
            }
        }
    }
    return false;
}

bool findMatching(const std::vector<Token>& tokens, std::size_t open,
                  std::size_t end, std::size_t& close) {
    if (open >= end) return false;
    DelimiterStack stack;
    const TokenKind first = tokens[open].kind;
    if (first != TokenKind::LeftParen && first != TokenKind::LeftBracket &&
        first != TokenKind::LeftBrace) return false;
    stack.push(first);
    for (std::size_t i = open + 1; i < end; ++i) {
        const auto kind = tokens[i].kind;
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            stack.push(kind);
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
                   kind == TokenKind::RightBrace) {
            if (stack.empty() || !matchingClose(stack.back(), kind)) return false;
            stack.pop();
            if (stack.empty()) {
                close = i;
                return true;
            }
        }
    }
    return false;
}

void report(std::vector<Diagnostic>& diagnostics, const std::string& message,
            SourceLocation location) {
    diagnostics.push_back({message, location});
}

bool collectDefinitions(const std::vector<Token>& input, MacroMap& macros,
                        std::vector<bool>& removed,
                        std::vector<Diagnostic>& diagnostics) {
    bool valid = true;
    std::size_t indentationDepth = 0;
    DelimiterStack delimiters;
    for (std::size_t i = 0; i < input.size();) {
        const bool atModuleScope = indentationDepth == 0 && delimiters.empty();
        const bool macroHeaderShape = i + 2 < input.size() &&
            input[i + 1].kind != TokenKind::LeftParen &&
            input[i + 2].kind == TokenKind::LeftParen;
        if (!atModuleScope || !isName(input[i], "macro") || !macroHeaderShape) {
            if (input[i].kind == TokenKind::Indent) ++indentationDepth;
            else if (input[i].kind == TokenKind::Dedent && indentationDepth > 0)
                --indentationDepth;
            else if (input[i].kind == TokenKind::LeftParen ||
                     input[i].kind == TokenKind::LeftBracket ||
                     input[i].kind == TokenKind::LeftBrace)
                delimiters.push(input[i].kind);
            else if ((input[i].kind == TokenKind::RightParen ||
                      input[i].kind == TokenKind::RightBracket ||
                      input[i].kind == TokenKind::RightBrace) && !delimiters.empty() &&
                     matchingClose(delimiters.back(), input[i].kind))
                delimiters.pop();
            ++i;
            continue;
        }
        const SourceLocation location = input[i].location;
        std::size_t cursor = i + 1;
        if (cursor >= input.size() || input[cursor].kind != TokenKind::Identifier) {
            report(diagnostics, "Expected macro name after 'macro'", location);
            valid = false;
            ++i;
            continue;
        }
        const std::string name = input[cursor++].lexeme;
        if (cursor >= input.size() || input[cursor].kind != TokenKind::LeftParen) {
            report(diagnostics, "Expected '(' after macro name '" + name + "'", location);
            valid = false;
            ++i;
            continue;
        }
        ++cursor;
        std::vector<std::string> parameters;
        std::unordered_set<std::string> unique;
        bool parameterListValid = true;
        while (cursor < input.size() && input[cursor].kind != TokenKind::RightParen) {
            if (input[cursor].kind != TokenKind::Dollar || cursor + 1 >= input.size() ||
                input[cursor + 1].kind != TokenKind::Identifier) {
                report(diagnostics, "Macro parameters must use the form '$name'", input[cursor].location);
                parameterListValid = false;
                break;
            }
            const std::string parameter = input[cursor + 1].lexeme;
            if (!unique.insert(parameter).second) {
                report(diagnostics, "Duplicate macro parameter '$" + parameter + "'", input[cursor].location);
                parameterListValid = false;
            }
            parameters.push_back(parameter);
            cursor += 2;
            if (cursor < input.size() && input[cursor].kind == TokenKind::Comma) {
                ++cursor;
                if (cursor < input.size() && input[cursor].kind == TokenKind::RightParen) break;
            } else if (cursor < input.size() && input[cursor].kind != TokenKind::RightParen) {
                report(diagnostics, "Expected ',' or ')' in macro parameter list", input[cursor].location);
                parameterListValid = false;
                break;
            }
        }
        if (cursor >= input.size() || input[cursor].kind != TokenKind::RightParen) {
            report(diagnostics, "Unterminated parameter list for macro '" + name + "'", location);
            valid = false;
            ++i;
            continue;
        }
        ++cursor;
        while (cursor < input.size() && input[cursor].kind == TokenKind::Newline) ++cursor;
        if (cursor >= input.size() || input[cursor].kind != TokenKind::Indent) {
            report(diagnostics, "Expected an indented body for macro '" + name + "'", location);
            valid = false;
            ++i;
            continue;
        }
        std::size_t bodyEnd = 0;
        if (!findIndentEnd(input, cursor, input.size(), bodyEnd)) {
            report(diagnostics, "Unterminated indented body of macro '" + name + "'", location);
            valid = false;
            break;
        }
        std::vector<Token> body(
            input.begin() + static_cast<std::ptrdiff_t>(cursor + 1),
            input.begin() + static_cast<std::ptrdiff_t>(bodyEnd));
        while (!body.empty() && isSeparator(body.back())) body.pop_back();
        for (std::size_t tokenIndex = 0; tokenIndex < body.size(); ++tokenIndex) {
            if (body[tokenIndex].kind != TokenKind::Dollar) continue;
            if (tokenIndex + 1 >= body.size() ||
                body[tokenIndex + 1].kind != TokenKind::Identifier ||
                unique.find(body[tokenIndex + 1].lexeme) == unique.end()) {
                const std::string placeholder =
                    tokenIndex + 1 < body.size() ? body[tokenIndex + 1].lexeme : std::string{};
                report(diagnostics, "Unknown or malformed macro parameter '$" +
                       placeholder + "'", body[tokenIndex].location);
                parameterListValid = false;
            } else {
                ++tokenIndex;
            }
        }
        if (macros.find(name) != macros.end()) {
            report(diagnostics, "Duplicate macro definition '" + name + "'", location);
            valid = false;
        } else if (parameterListValid) {
            MacroDefinition definition;
            definition.parameters = std::move(parameters);
            definition.body = std::move(body);
            definition.location = location;
            macros.emplace(name, std::move(definition));
        }
        for (std::size_t n = i; n <= bodyEnd; ++n) removed[n] = true;
        i = bodyEnd + 1;
        while (i < input.size() && isSeparator(input[i])) {
            removed[i] = true;
            ++i;
        }
    }
    return valid;
}

using TokenRange = std::pair<std::size_t, std::size_t>;

bool parseArguments(const std::vector<Token>& tokens, std::size_t open,
                    std::size_t close, std::vector<TokenRange>& arguments) {
    if (open + 1 == close) return true;
    std::size_t start = open + 1;
    DelimiterStack stack;
    for (std::size_t i = start; i < close; ++i) {
        const auto kind = tokens[i].kind;
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            stack.push(kind);
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
                   kind == TokenKind::RightBrace) {
            if (!stack.empty() && matchingClose(stack.back(), kind)) stack.pop();
        } else if (kind == TokenKind::Comma && stack.empty()) {
            arguments.emplace_back(start, i);
            start = i + 1;
        }
    }
    if (start < close) arguments.emplace_back(start, close);
    return true;
}

bool expandTokens(const std::vector<Token>& input, std::size_t begin, std::size_t end,
                  const MacroMap& macros, const ExpansionLimits& limits,
                  std::size_t depth, ExpansionStack& expansionStack,
                  std::size_t& emitted, std::vector<Token>& output,
                  std::vector<Diagnostic>& diagnostics) {
    if (depth > limits.maxDepth) {
        report(diagnostics, "Macro expansion exceeded maximum recursion depth",
               begin < end ? input[begin].location : SourceLocation{});
        return false;
    }
    for (std::size_t i = begin; i < end;) {
        if (input[i].kind == TokenKind::EndOfFile) {
            ++i;
            continue;
        }
        if (input[i].kind == TokenKind::Identifier && i + 2 < end &&
            input[i + 1].kind == TokenKind::Bang &&
            input[i + 2].kind == TokenKind::LeftParen) {
            const auto found = macros.find(input[i].lexeme);
            if (found != macros.end()) {
                std::size_t close = 0;
                if (!findMatching(input, i + 2, end, close)) {
                    report(diagnostics, "Unterminated invocation of macro '" + input[i].lexeme + "'",
                           input[i].location);
                    return false;
                }
                const std::string& name = input[i].lexeme;
                if (expansionStack.contains(name)) {
                    report(diagnostics, "Recursive macro expansion detected for '" + name + "'",
                           input[i].location);
                    return false;
                }
                std::vector<TokenRange> arguments;
                arguments.reserve(found->second.parameters.size());
                parseArguments(input, i + 2, close, arguments);
                const auto& definition = found->second;
                if (arguments.size() != definition.parameters.size()) {
                    report(diagnostics, "Macro '" + name + "' expects " +
                           std::to_string(definition.parameters.size()) + " argument(s), but " +
                           std::to_string(arguments.size()) + " provided", input[i].location);
                    return false;
                }
                // Expand argument token trees before entering the current macro's
                // recursion frame. A finite nested call such as m!(m!(x)) is not
                // recursive expansion of the template itself.
                // Keep all expanded arguments in one contiguous buffer. This
                // avoids one vector allocation per argument.
                std::vector<Token> expandedArguments;
                expandedArguments.reserve(close - (i + 3));
                std::vector<TokenRange> expandedArgumentRanges;
                expandedArgumentRanges.reserve(arguments.size());
                std::size_t argumentExpansionTokens = 0;
                for (const auto& argumentRange : arguments) {
                    const std::size_t argumentBegin = expandedArguments.size();
                    if (!expandTokens(input, argumentRange.first, argumentRange.second,
                                      macros, limits, depth + 1, expansionStack,
                                      argumentExpansionTokens, expandedArguments,
                                      diagnostics))
                        return false;
                    expandedArgumentRanges.emplace_back(
                        argumentBegin, expandedArguments.size()
                    );
                }

                // Macro arity is normally small. A linear lookup avoids building
                // a heap-allocated hash table for every invocation.
                std::vector<Token> replacement;
                replacement.reserve(definition.body.size());
                for (std::size_t t = 0; t < definition.body.size(); ++t) {
                    const Token& token = definition.body[t];
                    if (token.kind == TokenKind::Dollar && t + 1 < definition.body.size() &&
                        definition.body[t + 1].kind == TokenKind::Identifier) {
                        const auto parameter = std::find(
                            definition.parameters.begin(), definition.parameters.end(),
                            definition.body[t + 1].lexeme
                        );
                        if (parameter == definition.parameters.end()) {
                            report(diagnostics, "Unknown macro parameter '$" +
                                   definition.body[t + 1].lexeme + "'", token.location);
                            return false;
                        }
                        const auto parameterIndex = static_cast<std::size_t>(
                            parameter - definition.parameters.begin()
                        );
                        const auto range = expandedArgumentRanges[parameterIndex];
                        replacement.insert(
                            replacement.end(),
                            expandedArguments.begin() + static_cast<std::ptrdiff_t>(range.first),
                            expandedArguments.begin() + static_cast<std::ptrdiff_t>(range.second)
                        );
                        ++t;
                    } else {
                        Token generated = token;
                        generated.location = input[i].location;
                        generated.endLocation = input[i].location;
                        replacement.push_back(std::move(generated));
                    }
                }
                expansionStack.push(name);
                const bool ok = expandTokens(replacement, 0, replacement.size(),
                                             macros, limits, depth + 1, expansionStack,
                                             emitted, output, diagnostics);
                expansionStack.pop();
                if (!ok) return false;
                i = close + 1;
                continue;
            }
        }
        if (++emitted > limits.maxExpandedTokens) {
            report(diagnostics, "Macro expansion exceeded maximum output token count", input[i].location);
            return false;
        }
        output.push_back(input[i]);
        ++i;
    }
    return true;
}

} // namespace

Expander::Expander(ExpansionLimits limits) : limits_(limits) {}

ExpansionResult Expander::expand(std::vector<Token>&& input) const {
    const bool mayContainMacro = std::any_of(
        input.begin(), input.end(),
        [](const Token& token) { return isName(token, "macro"); }
    );
    if (mayContainMacro)
        return expand(static_cast<const std::vector<Token>&>(input));

    ExpansionResult result;
    result.tokens = std::move(input);
    if (result.tokens.empty() || result.tokens.back().kind != TokenKind::EndOfFile) {
        const SourceLocation endLocation = result.tokens.empty()
            ? SourceLocation{} : result.tokens.back().location;
        result.tokens.push_back({TokenKind::EndOfFile, "", endLocation, endLocation});
    }
    return result;
}

ExpansionResult Expander::expand(const std::vector<Token>& input) const {
    ExpansionResult result;

    // Most source files contain no macro declarations. Detect that case
    // before allocating the per-token removal bitmap or macro tables.
    const bool mayContainMacro = std::any_of(
        input.begin(), input.end(),
        [](const Token& token) { return isName(token, "macro"); }
    );
    if (!mayContainMacro) {
        result.tokens.reserve(input.size());
        for (const Token& token : input) {
            if (token.kind != TokenKind::EndOfFile) result.tokens.push_back(token);
        }
        const SourceLocation endLocation = input.empty()
            ? SourceLocation{} : input.back().location;
        result.tokens.push_back({TokenKind::EndOfFile, "", endLocation, endLocation});
        return result;
    }

    std::vector<bool> removed(input.size(), false);
    MacroMap macros;
    collectDefinitions(input, macros, removed, result.diagnostics);
    if (!result.diagnostics.empty()) return result;

    // A 'macro' identifier may also occur in a non-declaration context.
    if (macros.empty()) {
        result.tokens.reserve(input.size());
        for (const Token& token : input) {
            if (token.kind != TokenKind::EndOfFile) result.tokens.push_back(token);
        }
        const SourceLocation endLocation = input.empty()
            ? SourceLocation{} : input.back().location;
        result.tokens.push_back({TokenKind::EndOfFile, "", endLocation, endLocation});
        return result;
    }

    std::vector<Token> filtered;
    filtered.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (!removed[i] && input[i].kind != TokenKind::EndOfFile)
            filtered.push_back(input[i]);
    }
    ExpansionStack stack;
    std::size_t emitted = 0;
    result.tokens.reserve(filtered.size());
    if (!expandTokens(filtered, 0, filtered.size(), macros, limits_, 0, stack,
                      emitted, result.tokens, result.diagnostics)) {
        result.tokens.clear();
        return result;
    }
    SourceLocation endLocation = input.empty() ? SourceLocation{} : input.back().location;
    if (!input.empty() && input.back().kind == TokenKind::EndOfFile)
        endLocation = input.back().location;
    result.tokens.push_back({TokenKind::EndOfFile, "", endLocation, endLocation});
    return result;
}

} // namespace basicc::macro
