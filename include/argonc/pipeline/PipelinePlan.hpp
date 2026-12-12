#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace argonc::pipeline {

// Canonical target order. This is an execution contract, not a claim that
// every stage or optimization pass is implemented or wired into argonc yet.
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

enum class OptimizationOverflowPolicy {
    PreserveAndCarryForward
};

// A stage allocation is not a hard ceiling. Existing passes are never removed
// to meet a local allocation: excess work is reassigned to a later compatible
// stage. If no later representation can host it safely, preserve the pass in
// its original stage and revise the aggregate budget rather than dropping it.
inline constexpr OptimizationOverflowPolicy TargetOptimizationOverflowPolicy =
    OptimizationOverflowPolicy::PreserveAndCarryForward;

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
    {PlannedStage::CMMOptimization, "CMM optimization", 10},
    {PlannedStage::Lexer, "lexer", 0},
    {PlannedStage::MacroExpansion, "macro expansion", 0},
    {PlannedStage::Parser, "parser", 0},
    {PlannedStage::ModuleResolution, "module resolution", 0},
    {PlannedStage::HIRLoweringAndVerification, "HIR lowering and verification", 0},
    {PlannedStage::HIROptimization, "HIR optimization", 20},
    {PlannedStage::SemanticAnalysis, "semantic analysis", 0},
    {PlannedStage::THIRLoweringAndVerification, "THIR lowering and verification", 0},
    {PlannedStage::THIROptimization, "THIR optimization", 25},
    {PlannedStage::Monomorphization, "monomorphization", 0},
    {PlannedStage::SILGeneration, "SIL generation", 0},
    {PlannedStage::SILVerification, "SIL verification", 0},
    {PlannedStage::SILDemandAnalysis, "SIL demand analysis", 0},
    {PlannedStage::SILOptimization, "SIL optimization", 30},
    {PlannedStage::IRGeneration, "IR generation", 0},
    {PlannedStage::IROptimization, "IR optimization", 55},
    {PlannedStage::MIRConstructionAndVerification, "MIR construction and verification", 0},
    {PlannedStage::MIROptimization, "MIR optimization", 40},
    {PlannedStage::LLVMBackendAndMachineCode, "LLVM backend and machine-code generation", 0},
    {PlannedStage::LLVMOptimization, "LLVM optimization", 70},
    {PlannedStage::Linker, "linker", 0},
    {PlannedStage::Emitter, "emitter", 0}
}};

constexpr unsigned targetOptimizationPassBudget() noexcept {
    unsigned total = 0;
    for (const auto& stage : TargetPipeline) total += stage.optimizationPassBudget;
    return total;
}

static_assert(TargetPipeline.size() == 27, "compiler pipeline stage count changed");
static_assert(targetOptimizationPassBudget() == 250,
              "compiler optimization budget must remain exactly 250 passes");

} // namespace argonc::pipeline
