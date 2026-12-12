#pragma once

#include "argonc/ir/IR.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

namespace argonc::llvm_backend {

struct LLVMModuleResult {
    std::unique_ptr<llvm::LLVMContext> context;
    std::unique_ptr<llvm::Module> module;
    std::vector<ir::Diagnostic> diagnostics;

    bool ok() const noexcept {
        return module != nullptr && diagnostics.empty();
    }
};

class IRGenerator {
public:
    LLVMModuleResult generate(const ir::Module& source) const;
};

struct LLVMObjectResult {
    std::vector<std::uint8_t> bytes;
    std::string targetTriple;
    std::vector<std::string> diagnostics;

    bool ok() const noexcept {
        return !bytes.empty() && diagnostics.empty();
    }
};

} // namespace argonc::llvm_backend
