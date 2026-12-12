#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace basicc::pipeline {

// Canonical target order. This is an execution contract, not a claim that
// every stage or optimization pass is implemented or wired into swanc yet.
enum class PlannedStage {
    CMMOperationPlanning,
    CMMLifetimeAnalysis,
    CMMKeywordInsertion,
    CMMLowering,
    CMMOptimization,
    Lexer,
    MacroExpansion,
    Parser,
    ModuleResolution,
    HIRLoweringAndVerification,
    HIROptimization,
    SemanticAnalysis,
    THIRLoweringAndVerification,
    THIROptimization,
    Monomorphization,
    SILGeneration,
    SILVerification,
    SILDemandAnalysis,
    SILOptimization,
    IRGeneration,
    IROptimization,
    MIRConstructionAndVerification,
    MIROptimization,
    LLVMBackendAndMachineCode,
    LLVMOptimization,
    Linker,
    Emitter
};

struct PlannedStageInfo {
    PlannedStage stage;
    std::string_view name;
    unsigned optimizationPassBudget;
};

inline constexpr std::array<PlannedStageInfo, 27> TargetPipeline{{
    {PlannedStage::CMMOperationPlanning, "CMM operation planning", 0},
    {PlannedStage::CMMLifetimeAnalysis, "CMM lifetime analysis", 0},
    {PlannedStage::CMMKeywordInsertion, "CMM internal keyword insertion", 0},
    {PlannedStage::CMMLowering, "CMM lowering", 0},
    {PlannedStage::CMMOptimization, "CMM optimization", 15},
    {PlannedStage::Lexer, "lexer", 0},
    {PlannedStage::MacroExpansion, "macro expansion", 0},
    {PlannedStage::Parser, "parser", 0},
    {PlannedStage::ModuleResolution, "module resolution", 0},
    {PlannedStage::HIRLoweringAndVerification, "HIR lowering and verification", 0},
    {PlannedStage::HIROptimization, "HIR optimization", 25},
    {PlannedStage::SemanticAnalysis, "semantic analysis", 0},
    {PlannedStage::THIRLoweringAndVerification, "THIR lowering and verification", 0},
    {PlannedStage::THIROptimization, "THIR optimization", 35},
    {PlannedStage::Monomorphization, "monomorphization", 0},
    {PlannedStage::SILGeneration, "SIL generation", 0},
    {PlannedStage::SILVerification, "SIL verification", 0},
    {PlannedStage::SILDemandAnalysis, "SIL demand analysis", 0},
    {PlannedStage::SILOptimization, "SIL optimization", 40},
    {PlannedStage::IRGeneration, "IR generation", 0},
    {PlannedStage::IROptimization, "IR optimization", 90},
    {PlannedStage::MIRConstructionAndVerification, "MIR construction and verification", 0},
    {PlannedStage::MIROptimization, "MIR optimization", 65},
    {PlannedStage::LLVMBackendAndMachineCode, "LLVM backend and machine-code generation", 0},
    {PlannedStage::LLVMOptimization, "LLVM optimization", 100},
    {PlannedStage::Linker, "linker", 0},
    {PlannedStage::Emitter, "emitter", 0}
}};

constexpr unsigned targetOptimizationPassBudget() noexcept {
    unsigned total = 0;
    for (const auto& stage : TargetPipeline) total += stage.optimizationPassBudget;
    return total;
}

static_assert(TargetPipeline.size() == 27, "compiler pipeline stage count changed");
static_assert(targetOptimizationPassBudget() == 370,
              "compiler optimization budget must remain exactly 370 passes");

} // namespace basicc::pipeline
