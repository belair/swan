#pragma once

#include "basicc/ir/IR.hpp"

#include <memory>
#include <string>
#include <vector>

#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

namespace basicc::llvm_backend {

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

} // namespace basicc::llvm_backend
