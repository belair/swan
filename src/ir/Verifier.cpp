#include "basicc/ir/BasicIR.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace basicc::ir {

VerificationResult Verifier::verify(const Module& module) const {
    VerificationResult result;

    const auto report = [&result](const std::string& message, SourceLocation location) {
        result.diagnostics.push_back({message, location});
    };

    std::unordered_set<FunctionId> functionIds;
    std::unordered_set<std::string> functionNames;

    for (const auto& function : module.functions) {
        if (function.id == 0 || !functionIds.insert(function.id).second) {
            report("Function IDs must be nonzero and unique", function.location);
        }

        if (!functionNames.insert(function.name).second) {
            report("Duplicate function name '" + function.name + "'", function.location);
        }

        if (function.isExternal && !function.blocks.empty()) {
            report("External function '" + function.name + "' must not contain basic blocks", function.location);
        }

        if (function.isExternal) {
            continue;
        }

        if (function.blocks.empty()) {
            report("Function '" + function.name + "' has no entry block", function.location);
            continue;
        }

        std::unordered_set<BlockId> blockIds;
        std::unordered_map<ValueId, std::pair<BlockId, std::size_t>> definitions;

        for (const auto& parameter : function.parameters) {
            if (parameter.value == InvalidValue) {
                report("Function parameter has an invalid SSA value ID", function.location);
            } else if (!definitions.emplace(parameter.value, std::make_pair(InvalidBlock, 0)).second) {
                report("Duplicate SSA value definition", function.location);
            }
        }

        for (const auto& block : function.blocks) {
            if (block.id == InvalidBlock || !blockIds.insert(block.id).second) {
                report("Basic block IDs must be nonzero and unique", function.location);
            }

            if (block.instructions.empty()) {
                report("Basic block '" + block.name + "' is empty and has no terminator", function.location);
                continue;
            }

            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const auto& instruction = block.instructions[index];

                if (instruction.isTerminator() && index + 1 != block.instructions.size()) {
                    report("Instruction appears after a terminator in block '" + block.name + "'", instruction.location);
                }

                if (instruction.result != InvalidValue) {
                    if (!definitions.emplace(instruction.result, std::make_pair(block.id, index)).second) {
                        report("SSA value %" + std::to_string(instruction.result) + " is defined more than once", instruction.location);
                    }
                }

                const std::size_t operandCount = instruction.operands.size();
                switch (instruction.opcode) {
                    case Opcode::Load:
                        if (operandCount != 1) report("Load requires exactly one address operand", instruction.location);
                        break;
                    case Opcode::Store:
                        if (operandCount != 2) report("Store requires an address and a value", instruction.location);
                        break;
                    case Opcode::Add:
                    case Opcode::Subtract:
                    case Opcode::Multiply:
                    case Opcode::Divide:
                    case Opcode::Remainder:
                    case Opcode::Equal:
                    case Opcode::NotEqual:
                    case Opcode::LessThan:
                    case Opcode::LessEqual:
                    case Opcode::GreaterThan:
                    case Opcode::GreaterEqual:
                    case Opcode::LogicalAnd:
                    case Opcode::LogicalOr:
                        if (operandCount != 2) report("Binary instruction requires exactly two operands", instruction.location);
                        break;
                    case Opcode::Negate:
                    case Opcode::LogicalNot:
                    case Opcode::Cast:
                        if (operandCount != 1) report("Unary instruction requires exactly one operand", instruction.location);
                        break;
                    case Opcode::ConditionalBranch:
                        if (operandCount != 3) report("Conditional branch requires condition, true block, and false block", instruction.location);
                        break;
                    case Opcode::Branch:
                        if (operandCount != 1) report("Branch requires exactly one destination block", instruction.location);
                        break;
                    case Opcode::Return:
                        if (operandCount > 1) report("Return accepts at most one value", instruction.location);
                        if (function.returnType.isVoid() && operandCount != 0) {
                            report("Void function returns a value", instruction.location);
                        }
                        if (!function.returnType.isVoid() && operandCount != 1) {
                            report("Non-void function must return a value", instruction.location);
                        }
                        break;
                    default:
                        break;
                }
            }

            if (!block.terminated()) {
                report("Basic block '" + block.name + "' has no terminator", function.location);
            }
        }

        for (const auto& block : function.blocks) {
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const auto& instruction = block.instructions[index];

                for (const auto operand : instruction.operands) {
                    if (instruction.opcode == Opcode::Branch
                        || instruction.opcode == Opcode::ConditionalBranch) {
                        continue;
                    }

                    const auto definition = definitions.find(operand);
                    if (definition == definitions.end()) {
                        report("Instruction uses undefined SSA value %" + std::to_string(operand), instruction.location);
                        continue;
                    }

                    if (definition->second.first == block.id && definition->second.second >= index) {
                        report("SSA value is used before its definition in the same block", instruction.location);
                    }
                }

                if (instruction.opcode == Opcode::Branch && operandCount /* intentionally unavailable */) {
                    // CFG destination validation is handled below.
                }

                if (instruction.opcode == Opcode::Branch && instruction.operands.size() == 1) {
                    const BlockId target = instruction.operands.front();
                    if (blockIds.find(target) == blockIds.end()) {
                        report("Branch targets a block outside its function", instruction.location);
                    }
                }

                if (instruction.opcode == Opcode::ConditionalBranch && instruction.operands.size() == 3) {
                    const BlockId thenTarget = instruction.operands[1];
                    const BlockId elseTarget = instruction.operands[2];
                    if (blockIds.find(thenTarget) == blockIds.end()) {
                        report("Conditional branch true target is outside its function", instruction.location);
                    }
                    if (blockIds.find(elseTarget) == blockIds.end()) {
                        report("Conditional branch false target is outside its function", instruction.location);
                    }
                }
            }
        }
    }

    std::unordered_set<GlobalId> globalIds;
    std::unordered_set<std::string> globalNames;

    for (const auto& global : module.globals) {
        if (global.id == 0 || !globalIds.insert(global.id).second) {
            report("Global IDs must be nonzero and unique", global.location);
        }
        if (!globalNames.insert(global.name).second) {
            report("Duplicate global name '" + global.name + "'", global.location);
        }
    }

    return result;
}

} // namespace basicc::ir
