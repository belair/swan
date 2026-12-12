#pragma once

#include "argonc/ir/IR.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace argonc::ir {

enum class OptimizationLevel {
    None = 0,
    Basic = 1,
    Aggressive = 2
};

struct OptimizationStatistics {
    std::size_t functionsVisited{0};
    std::size_t blocksRemoved{0};
    std::size_t instructionsRemoved{0};
    std::size_t passesExecuted{0};
    std::size_t constantBranchesFolded{0};
    std::size_t constantExpressionsFolded{0};
    std::size_t integerIdentitiesSimplified{0};
    std::size_t booleanIdentitiesSimplified{0};
    std::size_t commonExpressionsEliminated{0};
    std::size_t blocksMerged{0};
};

struct OptimizationResult {
    std::vector<Diagnostic> diagnostics;
    OptimizationStatistics statistics;

    bool ok() const noexcept {
        return diagnostics.empty();
    }
};

class Optimizer {
public:
    OptimizationResult optimize(
        Module& module,
        OptimizationLevel level = OptimizationLevel::Basic,
        bool verifyInput = true
    ) const;

private:
    static bool simplifyIntegerIdentities(
        Function& function,
        OptimizationStatistics& statistics
    );
    static bool simplifyBooleanIdentities(
        Function& function,
        OptimizationStatistics& statistics
    );
    static bool foldConstantExpressions(
        Function& function,
        OptimizationStatistics& statistics
    );
    static bool foldConstantBranches(
        Function& function,
        OptimizationStatistics& statistics
    );
    static bool eliminateUnreachableBlocks(
        Function& function,
        OptimizationStatistics& statistics
    );

    static bool eliminateDeadPureInstructions(
        Function& function,
        OptimizationStatistics& statistics
    );
    static bool eliminateCommonSubexpressions(
        Function& function,
        OptimizationStatistics& statistics
    );
    static bool mergeLinearBlocks(
        Function& function,
        OptimizationStatistics& statistics
    );
};

} // namespace argonc::ir
