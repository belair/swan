#pragma once

#include "argonc/Token.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace argonc::macro {

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct ExpansionLimits {
    std::size_t maxDepth{64};
    std::size_t maxExpandedTokens{1'000'000};
};

struct ExpansionResult {
    std::vector<Token> tokens;
    std::vector<Diagnostic> diagnostics;

    bool ok() const noexcept { return diagnostics.empty(); }
};

class Expander {
public:
    explicit Expander(ExpansionLimits limits = {});
    ExpansionResult expand(const std::vector<Token>& input) const;
    ExpansionResult expand(std::vector<Token>&& input) const;

private:
    ExpansionLimits limits_;
};

} // namespace argonc::macro
