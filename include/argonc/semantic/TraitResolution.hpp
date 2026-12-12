#pragma once

#include "basicc/semantic/SemanticModel.hpp"
#include <string>
#include <vector>

namespace basicc::semantic {

struct TraitResolutionDiagnostic {
    std::string message;
    SourceLocation location{};
};

struct TraitResolutionResult {
    std::vector<TraitResolutionDiagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class TraitResolver {
public:
    // Resolves every generic call's declared trait constraints before
    // monomorphization. Only language-defined primitive/composite conformances
    // are accepted until user-defined trait and conformance declarations exist.
    static TraitResolutionResult run(const SemanticModel& model);
};

} // namespace basicc::semantic
