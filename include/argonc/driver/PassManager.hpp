#pragma once
#include "argonc/pipeline/Stage.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace argonc::driver {
class PassManager {
public:
    using Pass = pipeline::StageResult (*)();
    void add(Pass pass);
    pipeline::StageResult run() const;
private:
    std::vector<Pass> passes_;
};

// Optimization passes declare every IR stage that can safely host them.
// Compatibility is explicit: a pass is never moved to a representation whose
// invariants or semantic preconditions it does not support.
enum class OptimizationStage : std::uint8_t {
    CMM, HIR, THIR, SIL, IR, MIR, LLVM, Count
};
inline constexpr std::size_t OptimizationStageCount =
    static_cast<std::size_t>(OptimizationStage::Count);
using OptimizationBudgets = std::array<unsigned, OptimizationStageCount>;

constexpr std::uint32_t optimizationStageBit(OptimizationStage stage) noexcept {
    return std::uint32_t{1} << static_cast<unsigned>(stage);
}

struct OptimizationPass {
    std::string name;
    OptimizationStage preferredStage{OptimizationStage::HIR};
    std::uint32_t compatibleStages{0};
    std::function<pipeline::StageResult()> run;
};

struct ScheduledOptimizationPass {
    OptimizationPass pass;
    OptimizationStage assignedStage{OptimizationStage::HIR};
    bool carriedForward{false};
    bool exceedsAggregateBudget{false};
};

struct OptimizationSchedule {
    std::array<std::vector<ScheduledOptimizationPass>, OptimizationStageCount> stages;
    std::vector<std::string> diagnostics;
    unsigned targetBudget{0};
    unsigned revisedBudget{0};
    std::size_t carriedPasses{0};
    std::size_t overflowPasses{0};
    bool ok() const noexcept { return diagnostics.empty(); }
};

class OptimizationPassManager {
public:
    // Budgets are soft per-stage allocations. All registered passes are kept.
    // Overflow moves to the earliest later compatible stage with spare budget.
    // If none exists, the pass remains at its preferred stage and the
    // aggregate budget is revised upward rather than deleting the pass.
    static OptimizationSchedule plan(
        const std::vector<OptimizationPass>& passes,
        const OptimizationBudgets& budgets
    );

    static pipeline::StageResult run(const OptimizationSchedule& schedule);
};
}
