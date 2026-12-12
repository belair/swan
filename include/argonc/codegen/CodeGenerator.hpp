#pragma once

#include "basicc/ir/IR.hpp"

#include <string>
#include <vector>

namespace basicc::codegen {

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct Result {
    std::string source;
    std::vector<Diagnostic> diagnostics;

    bool ok() const noexcept { return diagnostics.empty(); }
};

// Emits portable C11 from verified Swan IR. Clang is responsible for native
// instruction selection, register allocation, object emission and linking.
class CBackend {
public:
    Result generate(const ir::Module& module) const;
};

} // namespace basicc::codegen
