#pragma once

#include "basicc/Token.hpp"

#include <string>
#include <vector>

namespace basicc {

struct LexError {
    std::string message;
    SourceLocation location;
};

struct LexResult {
    std::vector<Token> tokens;
    std::vector<LexError> errors;

    bool ok() const noexcept { return errors.empty(); }
};

// Lexer contract for the parser:
// - Emits Newline at the end of each non-empty logical line.
// - Emits Indent/Dedent when leading indentation changes.
// - Always ends with any required Dedent tokens followed by EndOfFile.
// - Preserves each token's original lexeme and 1-based source location.
class Lexer {
public:
    explicit Lexer(std::string source, std::string filename = "<memory>");

    LexResult tokenize();

private:
    std::string source_;
    std::string filename_;
};

} // namespace basicc
