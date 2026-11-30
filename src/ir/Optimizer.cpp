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
    // Build use counts and definitions once, then propagate deadness backwards.
    // This avoids repeatedly rescanning the entire function as the IR grows.
    std::unordered_map<ValueId, std::size_t> uses;
    std::unordered_map<ValueId, const Instruction*> definitions;
    std::deque<ValueId> worklist;
    std::unordered_set<ValueId> deadValues;

    std::size_t instructionCount = 0;
    std::size_t operandCount = 0;

    for (const BasicBlock& block : function.blocks) {
        instructionCount += block.instructions.size();

        for (const Instruction& instruction : block.instructions) {
            operandCount += instruction.operands.size();
        }
    }

    uses.reserve(operandCount);
    definitions.reserve(instructionCount);
    deadValues.reserve(instructionCount);

    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions) {
            if (instruction.result != InvalidValue) {
                definitions.emplace(instruction.result, &instruction);
            }

            for (const ValueId operand : instruction.operands) {
                addUse(uses, operand);
            }
        }

        addUse(uses, block.terminator.condition);
        addUse(uses, block.terminator.value);
    }

    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions) {
            if (!isPureRemovable(instruction)) {
                continue;
            }

            const auto use = uses.find(instruction.result);
            if (use == uses.end() || use->second == 0) {
                worklist.push_back(instruction.result);
            }
        }
    }

    while (!worklist.empty()) {
        const ValueId value = worklist.front();
        worklist.pop_front();

        if (!deadValues.insert(value).second) {
            continue;
        }

        const auto definition = definitions.find(value);
        if (definition == definitions.end()) {
            continue;
        }

        for (const ValueId operand : definition->second->operands) {
            if (operand == InvalidValue) {
                continue;
            }

            auto use = uses.find(operand);
            if (use == uses.end() || use->second == 0) {
                continue;
            }

            --use->second;

            if (use->second == 0) {
                const auto producer = definitions.find(operand);

                if (producer != definitions.end() &&
                    isPureRemovable(*producer->second)) {
                    worklist.push_back(operand);
                }
            }
        }
    }

    if (deadValues.empty()) {
        return false;
    }

    for (BasicBlock& block : function.blocks) {
        const std::size_t originalSize = block.instructions.size();

        block.instructions.erase(
            std::remove_if(
                block.instructions.begin(),
                block.instructions.end(),
                [&deadValues](const Instruction& instruction) {
                    return instruction.result != InvalidValue &&
                           deadValues.find(instruction.result) != deadValues.end();
                }
            ),
            block.instructions.end()
        );

        statistics.instructionsRemoved +=
            originalSize - block.instructions.size();
    }

    return true;
}

OptimizationResult Optimizer::optimize(
    Module& module,
    OptimizationLevel level,
    bool verifyInput
) const {
    OptimizationResult result;

    if (level == OptimizationLevel::None) {
        return result;
    }

    Verifier verifier;

    if (verifyInput) {
        result.diagnostics = verifier.verify(module);

        if (!result.diagnostics.empty()) {
            return result;
        }
    }

    for (Function& function : module.functions) {
        if (function.external) {
            continue;
        }

        ++result.statistics.functionsVisited;

        ++result.statistics.passesExecuted;
        eliminateUnreachableBlocks(function, result.statistics);

        if (level == OptimizationLevel::Basic ||
            level == OptimizationLevel::Aggressive) {
            ++result.statistics.passesExecuted;
            eliminateDeadPureInstructions(function, result.statistics);
        }
    }

    result.diagnostics = verifier.verify(module);

    return result;
}

} // namespace basicc::ir
