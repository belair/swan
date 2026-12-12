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

struct Diagnostic {
    std::string message;
    std::size_t offset{0};
};

struct Result {
    std::string source;
    std::vector<Diagnostic> diagnostics;
    std::size_t plannedOperations{0};
    std::size_t insertedKeywords{0};
    bool ok() const noexcept { return diagnostics.empty(); }
};

// Runs on raw source before the normal Swan lexer. This initial integration
// preserves source byte-for-byte; semantic lifetime decisions and keyword
// insertion are implemented incrementally in this dedicated pipeline.
class Pipeline {
public:
    static Result run(const std::string& source);
};

const char* stageName(Stage stage) noexcept;

} // namespace basicc::cmm::source
