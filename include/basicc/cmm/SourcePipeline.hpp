#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace basicc::cmm::source {

enum class Stage {
    OperationPlanning,
    LifetimeAnalysis,
    KeywordInsertion,
    Lowering,
    Optimization
};

enum class TokenKind {
    Identifier,
    Number,
    String,
    Punctuation,
    Newline
};

struct Token {
    TokenKind kind{TokenKind::Punctuation};
    std::size_t begin{0};
    std::size_t end{0};
    std::size_t line{1};
    std::size_t column{1};
};

struct Diagnostic {
    std::string message;
    std::size_t offset{0};
};

struct Result {
    std::string source;
    std::vector<Token> tokens;
    std::vector<Diagnostic> diagnostics;
    std::size_t plannedOperations{0};
    std::size_t insertedKeywords{0};
    bool ok() const noexcept { return diagnostics.empty(); }
};

// A structural scanner for the pre-lexer CMM boundary. It preserves all source
// bytes and records spans; it deliberately does not make ownership decisions.
class Pipeline {
public:
    static Result run(const std::string& source);
};

const char* stageName(Stage stage) noexcept;

} // namespace basicc::cmm::source
