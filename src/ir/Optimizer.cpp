#include "basicc/ir/Optimizer.hpp"

#include <algorithm>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace basicc::ir {
namespace {

// Only operations with no possible runtime effects or traps are removable.
// Arithmetic and memory reads stay intact until their semantics are proven non-trapping.
bool isPureRemovable(const Instruction& instruction) {
    switch (instruction.opcode) {
    case Opcode::Constant:
    case Opcode::FunctionReference:
        return instruction.result != InvalidValue;

    case Opcode::Unary:
    case Opcode::Binary:
    case Opcode::GetMember:
    case Opcode::GetIndex:
    case Opcode::Allocate:
    case Opcode::Load:
    case Opcode::Store:
    case Opcode::Call:
    case Opcode::IndirectCall:
    case Opcode::SetMember:
    case Opcode::SetIndex:
    case Opcode::IteratorBegin:
    case Opcode::IteratorHasNext:
    case Opcode::IteratorNext:
        return false;
    }

    return false;
}

void addUse(std::unordered_map<ValueId, std::size_t>& uses, ValueId value) {
    if (value != InvalidValue) {
        ++uses[value];
    }
}

} // namespace

bool Optimizer::eliminateUnreachableBlocks(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) {
        return false;
    }

    std::unordered_set<BlockId> reachable;
    std::unordered_map<BlockId, const BasicBlock*> blocksById;

    for (const BasicBlock& block : function.blocks) {
        blocksById.emplace(block.id, &block);
    }

    std::deque<BlockId> worklist;
    worklist.push_back(function.blocks.front().id);

    while (!worklist.empty()) {
        const BlockId current = worklist.front();
        worklist.pop_front();

        if (!reachable.insert(current).second) {
            continue;
        }

        const auto found = blocksById.find(current);
        if (found == blocksById.end()) {
            continue;
        }

        const Terminator& terminator = found->second->terminator;

        if (terminator.kind == Terminator::Kind::Branch) {
            worklist.push_back(terminator.first);
        } else if (terminator.kind == Terminator::Kind::ConditionalBranch) {
            worklist.push_back(terminator.first);
            worklist.push_back(terminator.second);
        }
    }

    const std::size_t originalSize = function.blocks.size();

    function.blocks.erase(
        std::remove_if(
            function.blocks.begin(),
            function.blocks.end(),
            [&reachable](const BasicBlock& block) {
                return reachable.find(block.id) == reachable.end();
            }
        ),
        function.blocks.end()
    );

    const std::size_t removed = originalSize - function.blocks.size();
    statistics.blocksRemoved += removed;

    return removed != 0;
}

bool Optimizer::eliminateDeadPureInstructions(
    Function& function,
    OptimizationStatistics& statistics
) {
    bool changed = false;
    bool iterationChanged = true;

    while (iterationChanged) {
        iterationChanged = false;
        std::unordered_map<ValueId, std::size_t> uses;

        for (const BasicBlock& block : function.blocks) {
            for (const Instruction& instruction : block.instructions) {
                for (const ValueId operand : instruction.operands) {
                    addUse(uses, operand);
                }
            }

            addUse(uses, block.terminator.condition);
            addUse(uses, block.terminator.value);
        }

        for (BasicBlock& block : function.blocks) {
            const std::size_t originalSize = block.instructions.size();

            block.instructions.erase(
                std::remove_if(
                    block.instructions.begin(),
                    block.instructions.end(),
                    [&uses, &iterationChanged](const Instruction& instruction) {
                        if (!isPureRemovable(instruction)) {
                            return false;
                        }

                        const auto found = uses.find(instruction.result);
                        const bool unused = found == uses.end() || found->second == 0;

                        if (unused) {
                            iterationChanged = true;
                        }

                        return unused;
                    }
                ),
                block.instructions.end()
            );

            const std::size_t removed = originalSize - block.instructions.size();
            statistics.instructionsRemoved += removed;
        }

        changed = changed || iterationChanged;
    }

    return changed;
}

OptimizationResult Optimizer::optimize(
    Module& module,
    OptimizationLevel level
) const {
    OptimizationResult result;

    if (level == OptimizationLevel::None) {
        return result;
    }

    Verifier verifier;
    result.diagnostics = verifier.verify(module);

    if (!result.diagnostics.empty()) {
        return result;
    }

    for (Function& function : module.functions) {
        if (function.external) {
            continue;
        }

        ++result.statistics.functionsVisited;

        eliminateUnreachableBlocks(function, result.statistics);

        if (level == OptimizationLevel::Basic ||
            level == OptimizationLevel::Aggressive) {
            eliminateDeadPureInstructions(function, result.statistics);
            ++result.statistics.passesExecuted;
        }
    }

    result.diagnostics = verifier.verify(module);

    return result;
}

} // namespace basicc::ir
