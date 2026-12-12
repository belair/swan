#include "argonc/ir/Optimizer.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace argonc::ir {
namespace {

// Only operations with no possible runtime effects or traps are removable.
// Arithmetic and memory reads stay intact until their semantics are proven non-trapping.
bool isPureRemovable(const Instruction& instruction) {
    switch (instruction.opcode) {
    case Opcode::Constant:
    case Opcode::ArrayConstruct:
    case Opcode::EnumConstruct:
    case Opcode::TaskConstruct:
    case Opcode::FunctionReference:
        return instruction.result != InvalidValue;

    case Opcode::Unary:
    case Opcode::Binary:
    case Opcode::GetMember:
    case Opcode::GetIndex:
    case Opcode::Allocate:
    case Opcode::Load:
    case Opcode::Store:
    case Opcode::TaskGet:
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

bool Optimizer::simplifyIntegerIdentities(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) return false;

    std::unordered_map<ValueId, std::int64_t> constants;
    std::size_t instructionCount = 0;
    for (const BasicBlock& block : function.blocks)
        instructionCount += block.instructions.size();
    constants.reserve(instructionCount);
    std::unordered_map<ValueId, TypeKind> valueKinds;
    valueKinds.reserve(instructionCount + function.parameters.size() +
                       function.captures.size());
    for (const Parameter& parameter : function.parameters)
        if (parameter.value != InvalidValue)
            valueKinds.emplace(parameter.value, parameter.type.kind);
    for (const Parameter& capture : function.captures)
        if (capture.value != InvalidValue)
            valueKinds.emplace(capture.value, capture.type.kind);
    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions) {
            if (instruction.result != InvalidValue)
                valueKinds[instruction.result] = instruction.type.kind;
            if (instruction.opcode != Opcode::Constant ||
                instruction.result == InvalidValue ||
                instruction.type.kind != TypeKind::Int) continue;
            std::int64_t value = 0;
            const auto parsed = std::from_chars(
                instruction.text.data(),
                instruction.text.data() + instruction.text.size(),
                value
            );
            if (parsed.ec == std::errc{} &&
                parsed.ptr == instruction.text.data() + instruction.text.size())
                constants.emplace(instruction.result, value);
        }
    }

    std::unordered_map<ValueId, ValueId> replacements;
    replacements.reserve(instructionCount / 4 + 1);
    bool changed = false;

    for (BasicBlock& block : function.blocks) {
        for (Instruction& instruction : block.instructions) {
            if (instruction.opcode != Opcode::Binary ||
                instruction.result == InvalidValue ||
                instruction.symbol != InvalidSymbol ||
                instruction.operands.size() != 2) continue;

            const ValueId lhs = instruction.operands[0];
            const ValueId rhs = instruction.operands[1];
            if (instruction.type.kind == TypeKind::Bool && lhs == rhs) {
                const auto operandType = valueKinds.find(lhs);
                if (operandType == valueKinds.end() ||
                    operandType->second != TypeKind::Int)
                    continue;
                bool value = false;
                if (instruction.text == "==") value = true;
                else if (instruction.text == "!=") value = false;
                else if (instruction.text == "<") value = false;
                else if (instruction.text == "<=") value = true;
                else if (instruction.text == ">") value = false;
                else if (instruction.text == ">=") value = true;
                else continue;
                instruction.opcode = Opcode::Constant;
                instruction.text = value ? "true" : "false";
                instruction.operands.clear();
                instruction.sideEffect = false;
                instruction.mayTrap = false;
                ++statistics.integerIdentitiesSimplified;
                changed = true;
                continue;
            }
            if (instruction.type.kind != TypeKind::Int) continue;
            const auto left = constants.find(lhs);
            const auto right = constants.find(rhs);
            const bool leftZero = left != constants.end() && left->second == 0;
            const bool rightZero = right != constants.end() && right->second == 0;
            const bool leftOne = left != constants.end() && left->second == 1;
            const bool rightOne = right != constants.end() && right->second == 1;

            ValueId replacement = InvalidValue;
            bool replaceWithZero = false;
            if (instruction.text == "+") {
                if (leftZero) replacement = rhs;
                else if (rightZero) replacement = lhs;
            } else if (instruction.text == "-") {
                if (rightZero) replacement = lhs;
                else if (lhs == rhs) replaceWithZero = true;
            } else if (instruction.text == "*") {
                if (leftZero || rightZero) replaceWithZero = true;
                else if (leftOne) replacement = rhs;
                else if (rightOne) replacement = lhs;
            } else if (instruction.text == "/" && rightOne) {
                replacement = lhs;
            } else if (instruction.text == "%" && rightOne) {
                replaceWithZero = true;
            } else if ((instruction.text == "/" || instruction.text == "%") &&
                       leftZero && right != constants.end() && right->second != 0) {
                replaceWithZero = true;
            }

            if (replacement != InvalidValue) {
                replacements.emplace(instruction.result, replacement);
                ++statistics.integerIdentitiesSimplified;
                changed = true;
            } else if (replaceWithZero) {
                instruction.opcode = Opcode::Constant;
                instruction.operands.clear();
                instruction.text = "0";
                constants[instruction.result] = 0;
                ++statistics.integerIdentitiesSimplified;
                changed = true;
            }
        }
    }

    if (!replacements.empty()) {
        const auto resolve = [&replacements](ValueId value) {
            auto found = replacements.find(value);
            while (found != replacements.end()) {
                value = found->second;
                found = replacements.find(value);
            }
            return value;
        };

        for (BasicBlock& block : function.blocks) {
            for (Instruction& instruction : block.instructions) {
                for (ValueId& operand : instruction.operands)
                    operand = resolve(operand);
            }
            block.terminator.condition = resolve(block.terminator.condition);
            block.terminator.value = resolve(block.terminator.value);
        }

        for (BasicBlock& block : function.blocks) {
            const std::size_t originalSize = block.instructions.size();
            block.instructions.erase(
                std::remove_if(
                    block.instructions.begin(), block.instructions.end(),
                    [&replacements](const Instruction& instruction) {
                        return instruction.result != InvalidValue &&
                               replacements.find(instruction.result) != replacements.end();
                    }
                ),
                block.instructions.end()
            );
            statistics.instructionsRemoved += originalSize - block.instructions.size();
        }
    }
    return changed;
}

bool Optimizer::simplifyBooleanIdentities(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) return false;

    std::unordered_map<ValueId, bool> constants;
    std::unordered_map<ValueId, TypeKind> valueKinds;
    std::unordered_map<ValueId, ValueId> replacements;
    std::size_t instructionCount = 0;
    for (const BasicBlock& block : function.blocks)
        instructionCount += block.instructions.size();
    constants.reserve(instructionCount);
    valueKinds.reserve(instructionCount + function.parameters.size() +
                       function.captures.size());
    replacements.reserve(instructionCount / 4 + 1);
    for (const Parameter& parameter : function.parameters)
        if (parameter.value != InvalidValue)
            valueKinds.emplace(parameter.value, parameter.type.kind);
    for (const Parameter& capture : function.captures)
        if (capture.value != InvalidValue)
            valueKinds.emplace(capture.value, capture.type.kind);

    auto parseBoolean = [](const Instruction& instruction, bool& value) {
        if (instruction.opcode != Opcode::Constant ||
            instruction.type.kind != TypeKind::Bool) return false;
        if (instruction.text == "true" || instruction.text == "1") {
            value = true;
            return true;
        }
        if (instruction.text == "false" || instruction.text == "0") {
            value = false;
            return true;
        }
        return false;
    };
    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions) {
            if (instruction.result == InvalidValue) continue;
            valueKinds[instruction.result] = instruction.type.kind;
            bool value = false;
            if (parseBoolean(instruction, value))
                constants.emplace(instruction.result, value);
        }
    }

    bool changed = false;
    for (BasicBlock& block : function.blocks) {
        for (Instruction& instruction : block.instructions) {
            if (instruction.opcode != Opcode::Binary ||
                instruction.type.kind != TypeKind::Bool ||
                instruction.result == InvalidValue ||
                instruction.symbol != InvalidSymbol ||
                instruction.operands.size() != 2) continue;

            const ValueId lhs = instruction.operands[0];
            const ValueId rhs = instruction.operands[1];
            const auto leftKind = valueKinds.find(lhs);
            const auto rightKind = valueKinds.find(rhs);
            if (leftKind == valueKinds.end() || rightKind == valueKinds.end() ||
                leftKind->second != TypeKind::Bool ||
                rightKind->second != TypeKind::Bool) continue;
            ValueId replacement = InvalidValue;
            bool replaceWithConstant = false;
            bool constantValue = false;

            if (lhs == rhs && instruction.text == "==") {
                replaceWithConstant = true;
                constantValue = true;
            } else if (lhs == rhs && instruction.text == "!=") {
                replaceWithConstant = true;
                constantValue = false;
            } else {
                const auto left = constants.find(lhs);
                const auto right = constants.find(rhs);
                const bool hasLeft = left != constants.end();
                const bool hasRight = right != constants.end();
                const bool isAnd = instruction.text == "&&" ||
                                   instruction.text == "and";
                const bool isOr = instruction.text == "||" ||
                                  instruction.text == "or";

                if (isAnd) {
                    if (hasLeft && left->second) replacement = rhs;
                    else if (hasRight && right->second) replacement = lhs;
                    else if (hasLeft || hasRight) {
                        replaceWithConstant = true;
                        constantValue = false;
                    }
                } else if (isOr) {
                    if (hasLeft && !left->second) replacement = rhs;
                    else if (hasRight && !right->second) replacement = lhs;
                    else if (hasLeft || hasRight) {
                        replaceWithConstant = true;
                        constantValue = true;
                    }
                }
            }

            if (replaceWithConstant) {
                instruction.opcode = Opcode::Constant;
                instruction.operands.clear();
                instruction.text = constantValue ? "true" : "false";
                constants[instruction.result] = constantValue;
                ++statistics.booleanIdentitiesSimplified;
                changed = true;
            } else if (replacement != InvalidValue &&
                       replacement != instruction.result) {
                replacements.emplace(instruction.result, replacement);
                ++statistics.booleanIdentitiesSimplified;
                changed = true;
            }
        }
    }

    if (!replacements.empty()) {
        const auto resolve = [&replacements](ValueId value) {
            auto found = replacements.find(value);
            while (found != replacements.end()) {
                value = found->second;
                found = replacements.find(value);
            }
            return value;
        };
        for (BasicBlock& block : function.blocks) {
            for (Instruction& instruction : block.instructions)
                for (ValueId& operand : instruction.operands)
                    operand = resolve(operand);
            block.terminator.condition = resolve(block.terminator.condition);
            block.terminator.value = resolve(block.terminator.value);
        }
        for (BasicBlock& block : function.blocks) {
            const std::size_t originalSize = block.instructions.size();
            block.instructions.erase(
                std::remove_if(block.instructions.begin(), block.instructions.end(),
                    [&replacements](const Instruction& instruction) {
                        return instruction.result != InvalidValue &&
                               replacements.find(instruction.result) != replacements.end();
                    }),
                block.instructions.end());
            statistics.instructionsRemoved += originalSize - block.instructions.size();
        }
    }
    return changed;
}

bool Optimizer::foldConstantExpressions(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) return false;

    std::unordered_map<ValueId, std::int64_t> integerConstants;
    std::size_t instructionCount = 0;
    for (const BasicBlock& block : function.blocks)
        instructionCount += block.instructions.size();
    integerConstants.reserve(instructionCount);

    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions) {
            if (instruction.opcode != Opcode::Constant ||
                instruction.result == InvalidValue ||
                instruction.type.kind != TypeKind::Int) continue;
            std::int64_t value = 0;
            const char* begin = instruction.text.data();
            const char* end = begin + instruction.text.size();
            const auto parsed = std::from_chars(begin, end, value);
            if (parsed.ec == std::errc{} && parsed.ptr == end)
                integerConstants.emplace(instruction.result, value);
        }
    }

    bool changed = false;
    for (BasicBlock& block : function.blocks) {
        for (Instruction& instruction : block.instructions) {
            if (instruction.result == InvalidValue) continue;

            std::int64_t folded = 0;
            bool canFold = false;
            bool booleanResult = false;
            std::string foldedBoolean;

            if (instruction.opcode == Opcode::Binary &&
                instruction.symbol == InvalidSymbol &&
                instruction.type.kind == TypeKind::Bool &&
                instruction.operands.size() == 2) {
                const auto left = integerConstants.find(instruction.operands[0]);
                const auto right = integerConstants.find(instruction.operands[1]);
                if (left != integerConstants.end() &&
                    right != integerConstants.end()) {
                    const std::int64_t a = left->second;
                    const std::int64_t b = right->second;
                    bool value = false;
                    if (instruction.text == "==") { value = a == b; canFold = true; }
                    else if (instruction.text == "!=") { value = a != b; canFold = true; }
                    else if (instruction.text == "<") { value = a < b; canFold = true; }
                    else if (instruction.text == "<=") { value = a <= b; canFold = true; }
                    else if (instruction.text == ">") { value = a > b; canFold = true; }
                    else if (instruction.text == ">=") { value = a >= b; canFold = true; }
                    if (canFold) {
                        booleanResult = true;
                        foldedBoolean = value ? "true" : "false";
                    }
                }
            } else if (instruction.symbol == InvalidSymbol &&
                       instruction.type.kind == TypeKind::Int &&
                       instruction.opcode == Opcode::Unary &&
                       instruction.text == "-" && instruction.operands.size() == 1) {
                const auto operand = integerConstants.find(instruction.operands[0]);
                if (operand != integerConstants.end() &&
                    operand->second != std::numeric_limits<std::int64_t>::min()) {
                    folded = -operand->second;
                    canFold = true;
                }
            } else if (instruction.symbol == InvalidSymbol &&
                       instruction.type.kind == TypeKind::Int &&
                       instruction.opcode == Opcode::Binary &&
                       instruction.operands.size() == 2) {
                const auto left = integerConstants.find(instruction.operands[0]);
                const auto right = integerConstants.find(instruction.operands[1]);
                if (left == integerConstants.end() ||
                    right == integerConstants.end()) continue;

                const std::int64_t a = left->second;
                const std::int64_t b = right->second;
                if (instruction.text == "+") {
                    canFold = !__builtin_add_overflow(a, b, &folded);
                } else if (instruction.text == "-") {
                    canFold = !__builtin_sub_overflow(a, b, &folded);
                } else if (instruction.text == "*") {
                    canFold = !__builtin_mul_overflow(a, b, &folded);
                } else if (instruction.text == "/" &&
                           b != 0 &&
                           !(a == std::numeric_limits<std::int64_t>::min() && b == -1)) {
                    folded = a / b;
                    canFold = true;
                } else if (instruction.text == "%" &&
                           b != 0 &&
                           !(a == std::numeric_limits<std::int64_t>::min() && b == -1)) {
                    folded = a % b;
                    canFold = true;
                }
            }

            if (!canFold) continue;
            instruction.opcode = Opcode::Constant;
            instruction.operands.clear();
            if (booleanResult) {
                instruction.text = foldedBoolean;
            } else {
                instruction.text = std::to_string(folded);
                integerConstants[instruction.result] = folded;
            }
            ++statistics.constantExpressionsFolded;
            changed = true;
        }
    }
    return changed;
}

bool Optimizer::foldConstantBranches(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) return false;

    // Boolean constants are immutable SSA definitions, so their value is
    // independent of predecessor execution. Only exact Bool literals qualify.
    std::unordered_map<ValueId, bool> constants;
    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions) {
            if (instruction.opcode != Opcode::Constant ||
                instruction.result == InvalidValue ||
                instruction.type.kind != TypeKind::Bool) continue;
            if (instruction.text == "true") constants.emplace(instruction.result, true);
            else if (instruction.text == "false") constants.emplace(instruction.result, false);
        }
    }

    bool changed = false;
    for (BasicBlock& block : function.blocks) {
        Terminator& terminator = block.terminator;
        if (terminator.kind != Terminator::Kind::ConditionalBranch ||
            terminator.condition == InvalidValue) continue;
        const auto found = constants.find(terminator.condition);
        if (found == constants.end()) continue;

        terminator.kind = Terminator::Kind::Branch;
        terminator.first = found->second ? terminator.first : terminator.second;
        terminator.second = InvalidBlock;
        terminator.condition = InvalidValue;
        ++statistics.constantBranchesFolded;
        changed = true;
    }
    return changed;
}

bool Optimizer::eliminateUnreachableBlocks(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) {
        return false;
    }

    BlockId maximumBlock = 0;
    for (const BasicBlock& block : function.blocks) {
        maximumBlock = std::max(maximumBlock, block.id);
    }

    // IRGenerator emits compact block IDs. A flat pointer/visited table and
    // vector queue are cheaper than hash nodes and deque allocations. Keep the
    // associative fallback for externally-authored sparse IDs.
    const std::size_t denseLimit =
        function.blocks.size() > (static_cast<std::size_t>(-1) - 1024) / 8
            ? static_cast<std::size_t>(-1)
            : function.blocks.size() * 8 + 1024;
    const bool useDense =
        maximumBlock != InvalidBlock &&
        static_cast<std::size_t>(maximumBlock) <= denseLimit &&
        static_cast<std::size_t>(maximumBlock) <= 16U * 1024U * 1024U;

    std::vector<BlockId> worklist;
    worklist.reserve(function.blocks.size() * 2);
    worklist.push_back(function.blocks.front().id);

    if (useDense) {
        std::vector<const BasicBlock*> blocksById(
            static_cast<std::size_t>(maximumBlock) + 1, nullptr
        );
        std::vector<unsigned char> reachable(
            static_cast<std::size_t>(maximumBlock) + 1, 0
        );
        for (const BasicBlock& block : function.blocks) {
            if (blocksById[block.id] == nullptr) blocksById[block.id] = &block;
        }

        std::size_t cursor = 0;
        while (cursor < worklist.size()) {
            const BlockId current = worklist[cursor++];
            if (current == InvalidBlock || current > maximumBlock ||
                reachable[current]) {
                continue;
            }
            reachable[current] = 1;
            const BasicBlock* block = blocksById[current];
            if (block == nullptr) continue;

            const Terminator& terminator = block->terminator;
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
                [&reachable, maximumBlock](const BasicBlock& block) {
                    return block.id == InvalidBlock || block.id > maximumBlock ||
                           !reachable[block.id];
                }
            ),
            function.blocks.end()
        );
        const std::size_t removed = originalSize - function.blocks.size();
        statistics.blocksRemoved += removed;
        return removed != 0;
    }

    std::unordered_set<BlockId> reachable;
    std::unordered_map<BlockId, const BasicBlock*> blocksById;
    blocksById.reserve(function.blocks.size());
    reachable.reserve(function.blocks.size());
    for (const BasicBlock& block : function.blocks) {
        blocksById.emplace(block.id, &block);
    }

    std::size_t cursor = 0;
    while (cursor < worklist.size()) {
        const BlockId current = worklist[cursor++];
        if (!reachable.insert(current).second) continue;

        const auto found = blocksById.find(current);
        if (found == blocksById.end()) continue;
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
    // IRGenerator assigns dense, monotonically increasing ValueIds. Use one
    // contiguous table for the common compiler-generated case. This avoids
    // per-entry hash nodes, pointer chasing, and allocator traffic.
    struct ValueState {
        const Instruction* definition{nullptr};
        std::size_t uses{0};
        bool dead{false};
    };

    std::size_t instructionCount = 0;
    std::size_t operandCount = 0;
    ValueId maximumValue = 0;

    for (const BasicBlock& block : function.blocks) {
        instructionCount += block.instructions.size();

        for (const Instruction& instruction : block.instructions) {
            operandCount += instruction.operands.size();
            maximumValue = std::max(maximumValue, instruction.result);

            for (const ValueId operand : instruction.operands) {
                maximumValue = std::max(maximumValue, operand);
            }
        }

        maximumValue = std::max(maximumValue, block.terminator.condition);
        maximumValue = std::max(maximumValue, block.terminator.value);
    }

    if (instructionCount == 0) {
        return false;
    }

    // Do not size a dense table from adversarial/sparse externally-authored
    // IDs. The generated IR path is dense; sparse IR uses the conservative
    // associative fallback below.
    const std::size_t denseLimit =
        instructionCount > (static_cast<std::size_t>(-1) - 1024) / 8
            ? static_cast<std::size_t>(-1)
            : instructionCount * 8 + 1024;

    const bool useDenseTable =
        maximumValue != InvalidValue &&
        static_cast<std::size_t>(maximumValue) <= denseLimit &&
        static_cast<std::size_t>(maximumValue) <= 16U * 1024U * 1024U;

    std::vector<ValueId> worklist;
    worklist.reserve(instructionCount);

    if (useDenseTable) {
        std::vector<ValueState> values(
            static_cast<std::size_t>(maximumValue) + 1
        );

        for (const BasicBlock& block : function.blocks) {
            for (const Instruction& instruction : block.instructions) {
                if (instruction.result != InvalidValue) {
                    values[instruction.result].definition = &instruction;
                }

                for (const ValueId operand : instruction.operands) {
                    if (operand != InvalidValue) {
                        ++values[operand].uses;
                    }
                }
            }

            if (block.terminator.condition != InvalidValue) {
                ++values[block.terminator.condition].uses;
            }

            if (block.terminator.value != InvalidValue) {
                ++values[block.terminator.value].uses;
            }
        }

        for (const BasicBlock& block : function.blocks) {
            for (const Instruction& instruction : block.instructions) {
                if (!isPureRemovable(instruction)) {
                    continue;
                }

                if (values[instruction.result].uses == 0) {
                    worklist.push_back(instruction.result);
                }
            }
        }

        std::size_t cursor = 0;

        while (cursor < worklist.size()) {
            const ValueId value = worklist[cursor++];
            ValueState& state = values[value];

            if (state.dead) {
                continue;
            }

            state.dead = true;

            if (state.definition == nullptr) {
                continue;
            }

            for (const ValueId operand : state.definition->operands) {
                if (operand == InvalidValue) {
                    continue;
                }

                ValueState& producer = values[operand];

                if (producer.uses == 0) {
                    continue;
                }

                --producer.uses;

                if (producer.uses == 0 &&
                    producer.definition != nullptr &&
                    isPureRemovable(*producer.definition)) {
                    worklist.push_back(operand);
                }
            }
        }

        bool changed = false;

        for (BasicBlock& block : function.blocks) {
            const std::size_t originalSize = block.instructions.size();

            block.instructions.erase(
                std::remove_if(
                    block.instructions.begin(),
                    block.instructions.end(),
                    [&values](const Instruction& instruction) {
                        return instruction.result != InvalidValue &&
                               values[instruction.result].dead;
                    }
                ),
                block.instructions.end()
            );

            const std::size_t removed =
                originalSize - block.instructions.size();

            statistics.instructionsRemoved += removed;
            changed = changed || removed != 0;
        }

        return changed;
    }

    // Sparse-ID fallback for externally constructed IR. This is deliberately
    // isolated from the normal dense-ID compiler hotpath.
    std::unordered_map<ValueId, std::size_t> uses;
    std::unordered_map<ValueId, const Instruction*> definitions;
    std::unordered_set<ValueId> deadValues;

    uses.reserve(operandCount + function.blocks.size() * 2);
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

    std::size_t cursor = 0;

    while (cursor < worklist.size()) {
        const ValueId value = worklist[cursor++];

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

    bool changed = false;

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

        const std::size_t removed =
            originalSize - block.instructions.size();

        statistics.instructionsRemoved += removed;
        changed = changed || removed != 0;
    }

    return changed;
}

bool Optimizer::mergeLinearBlocks(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.size() < 2) return false;
    bool changed = false;
    bool merged = true;
    while (merged && function.blocks.size() > 1) {
        merged = false;
        std::unordered_map<BlockId, std::size_t> predecessors;
        predecessors.reserve(function.blocks.size());
        for (const BasicBlock& block : function.blocks) {
            if (block.terminator.kind == Terminator::Kind::Branch)
                ++predecessors[block.terminator.first];
            else if (block.terminator.kind == Terminator::Kind::ConditionalBranch) {
                ++predecessors[block.terminator.first];
                ++predecessors[block.terminator.second];
            }
        }

        const BlockId entry = function.blocks.front().id;
        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            BasicBlock& predecessor = function.blocks[index];
            if (predecessor.terminator.kind != Terminator::Kind::Branch)
                continue;
            const BlockId successorId = predecessor.terminator.first;
            if (successorId == InvalidBlock || successorId == predecessor.id ||
                successorId == entry || predecessors[successorId] != 1)
                continue;

            const auto successor = std::find_if(
                function.blocks.begin(), function.blocks.end(),
                [successorId](const BasicBlock& block) {
                    return block.id == successorId;
                });
            if (successor == function.blocks.end()) continue;

            for (Instruction& instruction : successor->instructions)
                predecessor.instructions.push_back(std::move(instruction));
            predecessor.terminator = std::move(successor->terminator);
            function.blocks.erase(successor);
            ++statistics.blocksMerged;
            changed = true;
            merged = true;
            break; // Recompute predecessor counts after every CFG rewrite.
        }
    }
    return changed;
}

bool Optimizer::eliminateCommonSubexpressions(
    Function& function,
    OptimizationStatistics& statistics
) {
    if (function.external || function.blocks.empty()) return false;

    bool changed = false;
    std::unordered_map<ValueId, ValueId> replacements;
    replacements.reserve(function.blocks.size() * 4);
    const auto resolve = [&](ValueId value) {
        std::size_t remaining = replacements.size() + 1;
        while (value != InvalidValue && remaining-- != 0) {
            const auto found = replacements.find(value);
            if (found == replacements.end() || found->second == value) break;
            value = found->second;
        }
        return value;
    };

    for (BasicBlock& block : function.blocks) {
        // CSE remains block-local: no dominance or loop analysis is assumed.
        std::unordered_map<std::string, ValueId> expressions;
        expressions.reserve(block.instructions.size());
        std::vector<Instruction> retained;
        retained.reserve(block.instructions.size());
        for (Instruction instruction : block.instructions) {
            for (ValueId& operand : instruction.operands)
                operand = resolve(operand);

            const bool eligible = instruction.result != InvalidValue &&
                (instruction.opcode == Opcode::Constant ||
                 instruction.opcode == Opcode::FunctionReference ||
                 instruction.opcode == Opcode::Unary ||
                 instruction.opcode == Opcode::Binary);
            if (!eligible) {
                retained.push_back(std::move(instruction));
                continue;
            }

            // SSA operands are immutable. Exact expression identity within a
            // block therefore proves equivalence without alias or memory facts.
            std::string key;
            key.reserve(instruction.text.size() + instruction.type.name.size() +
                        instruction.operands.size() * 12 + 64);
            key += std::to_string(static_cast<unsigned>(instruction.opcode));
            key.push_back('|');
            key += std::to_string(static_cast<unsigned>(instruction.type.kind));
            key.push_back('|');
            key += std::to_string(instruction.type.name.size());
            key.push_back(':');
            key += instruction.type.name;
            key.push_back('|');
            key += std::to_string(instruction.text.size());
            key.push_back(':');
            key += instruction.text;
            key.push_back('|');
            key += std::to_string(instruction.symbol);
            key.push_back('|');
            for (ValueId operand : instruction.operands) {
                key += std::to_string(operand);
                key.push_back(',');
            }
            key.push_back('|');
            for (const auto& argument : instruction.genericTypeArguments) {
                key += std::to_string(argument.first.size());
                key.push_back(':');
                key += argument.first;
                key += std::to_string(argument.second.size());
                key.push_back(':');
                key += argument.second;
                key.push_back(';');
            }

            const auto previous = expressions.find(key);
            if (previous != expressions.end()) {
                replacements.emplace(instruction.result, resolve(previous->second));
                ++statistics.commonExpressionsEliminated;
                ++statistics.instructionsRemoved;
                changed = true;
                continue;
            }
            expressions.emplace(std::move(key), instruction.result);
            retained.push_back(std::move(instruction));
        }
        if (retained.size() != block.instructions.size())
            block.instructions = std::move(retained);
    }

    // A redundant value can be used in a successor block. Rewrite every use
    // after discovering all block-local equivalences, not just local uses.
    if (changed) {
        for (BasicBlock& block : function.blocks) {
            for (Instruction& instruction : block.instructions)
                for (ValueId& operand : instruction.operands)
                    operand = resolve(operand);
            block.terminator.condition = resolve(block.terminator.condition);
            block.terminator.value = resolve(block.terminator.value);
        }
    }
    return changed;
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
        foldConstantExpressions(function, result.statistics);

        ++result.statistics.passesExecuted;
        simplifyIntegerIdentities(function, result.statistics);

        ++result.statistics.passesExecuted;
        simplifyBooleanIdentities(function, result.statistics);

        ++result.statistics.passesExecuted;
        foldConstantBranches(function, result.statistics);

        ++result.statistics.passesExecuted;
        eliminateUnreachableBlocks(function, result.statistics);

        if (level == OptimizationLevel::Aggressive) {
            ++result.statistics.passesExecuted;
            mergeLinearBlocks(function, result.statistics);
        }

        if (level == OptimizationLevel::Basic ||
            level == OptimizationLevel::Aggressive) {
            ++result.statistics.passesExecuted;
            eliminateCommonSubexpressions(function, result.statistics);
        }

        if (level == OptimizationLevel::Basic ||
            level == OptimizationLevel::Aggressive) {
            ++result.statistics.passesExecuted;
            eliminateDeadPureInstructions(function, result.statistics);
        }
    }

    result.diagnostics = verifier.verify(module);

    return result;
}

} // namespace argonc::ir
