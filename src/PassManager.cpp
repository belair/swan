#include "basicc/driver/PassManager.hpp"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace basicc::driver {
void PassManager::add(Pass pass) {
    if (pass) passes_.push_back(pass);
}

pipeline::StageResult PassManager::run() const {
    for (Pass pass : passes_) {
        if (!pass) continue;
        pipeline::StageResult result = pass();
        if (result.state != pipeline::StageState::Implemented) return result;
    }
    pipeline::StageResult result;
    result.state = pipeline::StageState::Implemented;
    result.stage = "PassManager";
    return result;
}

namespace {
pipeline::StageResult failed(const std::string& message) {
    pipeline::StageResult result;
    result.state = pipeline::StageState::Failed;
    result.stage = "OptimizationPassManager";
    result.diagnostics.push_back(message);
    return result;
}
}

OptimizationSchedule OptimizationPassManager::plan(
    const std::vector<OptimizationPass>& passes,
    const OptimizationBudgets& budgets
) {
    OptimizationSchedule schedule;
    std::array<unsigned, OptimizationStageCount> assigned{};
    for (unsigned budget : budgets) {
        if (schedule.targetBudget > std::numeric_limits<unsigned>::max() - budget) {
            schedule.diagnostics.emplace_back("optimization budget total overflows unsigned range");
            return schedule;
        }
        schedule.targetBudget += budget;
    }
    schedule.revisedBudget = schedule.targetBudget;

    std::unordered_set<std::string> registeredNames;
    for (const OptimizationPass& pass : passes) {
        const auto preferred = static_cast<std::size_t>(pass.preferredStage);
        if (pass.name.empty()) {
            schedule.diagnostics.emplace_back("optimization pass has an empty name");
            continue;
        }
        if (!registeredNames.insert(pass.name).second) {
            schedule.diagnostics.push_back("duplicate optimization pass name '" + pass.name + "'");
            continue;
        }
        if (!pass.run) {
            schedule.diagnostics.push_back("optimization pass '" + pass.name + "' has no implementation");
            continue;
        }
        if (preferred >= OptimizationStageCount) {
            schedule.diagnostics.push_back("optimization pass '" + pass.name + "' has an invalid preferred stage");
            continue;
        }
        if ((pass.compatibleStages & optimizationStageBit(pass.preferredStage)) == 0) {
            schedule.diagnostics.push_back("optimization pass '" + pass.name +
                "' is not compatible with its preferred stage");
            continue;
        }

        std::size_t destination = preferred;
        bool carried = false;
        bool overflow = false;
        if (assigned[preferred] >= budgets[preferred]) {
            bool foundCapacity = false;
            for (std::size_t candidate = preferred + 1;
                 candidate < OptimizationStageCount; ++candidate) {
                const auto stage = static_cast<OptimizationStage>(candidate);
                if ((pass.compatibleStages & optimizationStageBit(stage)) == 0)
                    continue;
                if (assigned[candidate] < budgets[candidate]) {
                    destination = candidate;
                    carried = true;
                    foundCapacity = true;
                    break;
                }
            }
            if (!foundCapacity) {
                // No later compatible stage has room. Preserve the pass in its
                // original stage and make the aggregate allocation honest.
                overflow = true;
                if (schedule.revisedBudget == std::numeric_limits<unsigned>::max()) {
                    schedule.diagnostics.emplace_back("revised optimization budget overflows unsigned range");
                    continue;
                }
                ++schedule.revisedBudget;
                ++schedule.overflowPasses;
            }
        }

        ++assigned[destination];
        if (carried) ++schedule.carriedPasses;
        schedule.stages[destination].push_back(
            ScheduledOptimizationPass{pass, static_cast<OptimizationStage>(destination),
                                      carried, overflow});
    }

    return schedule;
}

pipeline::StageResult OptimizationPassManager::run(
    const OptimizationSchedule& schedule
) {
    if (!schedule.ok()) return failed("cannot execute an invalid optimization schedule");

    // Validate the complete schedule before running any pass. Otherwise an
    // invalid later-stage entry could be hidden by an earlier pass that stops
    // with a scaffolded result after partially executing the schedule.
    for (std::size_t stage = 0; stage < schedule.stages.size(); ++stage) {
        for (const auto& scheduled : schedule.stages[stage]) {
            if (static_cast<std::size_t>(scheduled.assignedStage) != stage ||
                static_cast<std::size_t>(scheduled.pass.preferredStage) > stage ||
                (scheduled.pass.compatibleStages & optimizationStageBit(scheduled.assignedStage)) == 0)
                return failed("scheduled optimization pass '" + scheduled.pass.name +
                              "' violates its stage compatibility contract");
            if (!scheduled.pass.run)
                return failed("scheduled optimization pass '" + scheduled.pass.name +
                              "' has no implementation");
        }
    }

    for (std::size_t stage = 0; stage < schedule.stages.size(); ++stage) {
        for (const auto& scheduled : schedule.stages[stage]) {
            pipeline::StageResult result = scheduled.pass.run();
            if (result.state != pipeline::StageState::Implemented) {
                if (result.stage.empty()) result.stage = scheduled.pass.name;
                result.diagnostics.insert(result.diagnostics.begin(),
                    "optimization stage " + std::to_string(stage) +
                    " stopped at pass '" + scheduled.pass.name + "'");
                return result;
            }
        }
    }
    pipeline::StageResult result;
    result.state = pipeline::StageState::Implemented;
    result.stage = "OptimizationPassManager";
    return result;
}
}
