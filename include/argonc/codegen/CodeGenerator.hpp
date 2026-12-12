#pragma once

#include "argonc/ir/IR.hpp"

#include <string>
#include <vector>

namespace argonc::codegen {

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct Result {
    std::string source;
    std::vector<Diagnostic> diagnostics;

    bool ok() const noexcept { return diagnostics.empty(); }
};

// Emits portable C11 from verified Argon IR. Clang is responsible for native
// instruction selection, register allocation, object emission and linking.
class CBackend {
public:
    Result generate(const ir::Module& module) const;
};

} // namespace argonc::codegen
