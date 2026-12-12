#pragma once

#include "basicc/hir/HIR.hpp"
#include "basicc/thir/THIR.hpp"
#include "basicc/ir/IR.hpp"
#include "basicc/ir/Optimizer.hpp"
#include "basicc/mir/MIR.hpp"
#include "basicc/cmm/CMM.hpp"
#include "basicc/sil/SIL.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace basicc {

enum class CompilationStage {
    CMMPreprocessing,
    Lexing,
    MacroExpansion,
    Parsing,
    HIRLowering,
    HIRVerification,
    HIROptimization,
    SemanticAnalysis,
    THIRLowering,
    THIRVerification,
    THIROptimization,
    THIRMonomorphizationPlanning,
    TraitResolution,
    IRGeneration,
    SILGeneration,
    SILVerification,
    SILDemandAnalysis,
    SILOptimization,
    Monomorphization,
    IRVerification,
    ModuleResolution,
    Optimization,
    MIRConstruction,
    MIRVerification,
    MIROptimization,
    CMMAnalysis,
    CMMPlanning,
    CMMVerification,
    CMMLowering
};

struct CompilerDiagnostic {
    CompilationStage stage{CompilationStage::Lexing};
    std::string filename;
    std::string message;
    SourceLocation location{};
};

struct CompilerOptions {
    ir::OptimizationLevel optimizationLevel{ir::OptimizationLevel::Basic};
    bool verifyIR{true};
    std::vector<std::string> moduleSearchPaths;
};

struct CompilationStatistics {
    std::size_t tokenCount{0};
    std::size_t topLevelStatementCount{0};
    std::size_t hirNodeCount{0};
    hir::OptimizationStatistics hirOptimization;
    thir::OptimizationStatistics thirOptimization;
    std::size_t thirGenericCallSiteCount{0};
    std::size_t thirUniqueSpecializationCount{0};
    std::size_t thirNodeCount{0};
    std::size_t symbolCount{0};
    std::size_t functionCount{0};
    std::size_t silFunctionCount{0};
    std::size_t silBlockCount{0};
    std::size_t silDemandedValueCount{0};
    std::size_t silDemandReachableBlockCount{0};
    std::size_t mirBlockCount{0};
    std::size_t mirLocalCount{0};
    std::size_t cmmOperationCount{0};
    std::size_t cmmPlannedOperationCount{0};
    std::size_t cmmBindingCount{0};
    std::size_t cmmEscapeCount{0};
    std::size_t cmmRuntimeCallCount{0};
    std::size_t stackFrameBytes{0};
    std::size_t asyncFrameBytes{0};
    ir::OptimizationStatistics optimization;
};

struct CompilationResult {
    hir::Module hirModule;
    thir::Module thirModule;
    ir::Module module;
    sil::Module silModule;
    mir::Module mirModule;
    cmm::Plan cmmPlan;
    std::vector<CompilerDiagnostic> diagnostics;
    CompilationStatistics statistics;

    bool ok() const noexcept { return diagnostics.empty(); }
};

class Compiler {
public:
    explicit Compiler(CompilerOptions options = {});
    CompilationResult compile(
        const std::string& source,
        const std::string& filename = "<memory>"
    ) const;

private:
    CompilerOptions options_;
};

const char* compilationStageName(CompilationStage stage) noexcept;

} // namespace basicc
