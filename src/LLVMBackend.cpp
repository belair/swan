#include "basicc/pipeline/Stages.hpp"
#include "basicc/llvm/LLVMIR.hpp"

#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/raw_ostream.h>

namespace basicc::llvm_backend {

pipeline::StageResult Optimizer::run() {
    return pipeline::scaffolded("LLVM optimization requires a generated LLVM module");
}

pipeline::StageResult Optimizer::run(LLVMModuleResult& result, unsigned optimizationLevel) {
    pipeline::StageResult stage;
    stage.stage = "LLVM optimization";
    if (!result.context || !result.module) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM module or context is missing");
        return stage;
    }
    if (optimizationLevel > 3) {
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM optimization level must be between 0 and 3");
        return stage;
    }

    std::string verificationMessage;
    llvm::raw_string_ostream verificationStream(verificationMessage);
    if (llvm::verifyModule(*result.module, &verificationStream)) {
        verificationStream.flush();
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM input verification failed: " + verificationMessage);
        return stage;
    }

    llvm::PassBuilder passBuilder;
    llvm::LoopAnalysisManager loopAnalysisManager;
    llvm::FunctionAnalysisManager functionAnalysisManager;
    llvm::CGSCCAnalysisManager cgsccAnalysisManager;
    llvm::ModuleAnalysisManager moduleAnalysisManager;

    passBuilder.registerModuleAnalyses(moduleAnalysisManager);
    passBuilder.registerCGSCCAnalyses(cgsccAnalysisManager);
    passBuilder.registerFunctionAnalyses(functionAnalysisManager);
    passBuilder.registerLoopAnalyses(loopAnalysisManager);
    passBuilder.crossRegisterProxies(
        loopAnalysisManager,
        functionAnalysisManager,
        cgsccAnalysisManager,
        moduleAnalysisManager
    );

    llvm::OptimizationLevel level = llvm::OptimizationLevel::O2;
    switch (optimizationLevel) {
    case 0: level = llvm::OptimizationLevel::O0; break;
    case 1: level = llvm::OptimizationLevel::O1; break;
    case 2: level = llvm::OptimizationLevel::O2; break;
    case 3: level = llvm::OptimizationLevel::O3; break;
    }

    auto modulePipeline = passBuilder.buildPerModuleDefaultPipeline(level);
    modulePipeline.run(*result.module, moduleAnalysisManager);

    verificationMessage.clear();
    llvm::raw_string_ostream outputStream(verificationMessage);
    if (llvm::verifyModule(*result.module, &outputStream)) {
        outputStream.flush();
        stage.state = pipeline::StageState::Failed;
        stage.diagnostics.emplace_back("LLVM optimization produced invalid IR: " + verificationMessage);
        return stage;
    }

    stage.state = pipeline::StageState::Implemented;
    return stage;
}

pipeline::StageResult TargetCodeGenerator::run() {
    return pipeline::scaffolded("LLVM target code generation requires a target and output artifact");
}

} // namespace basicc::llvm_backend
