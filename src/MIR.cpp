#include "argonc/mir/MIR.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <deque>
#include <limits>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace argonc::mir {

LocalDecl* Function::local(LocalId id) noexcept {
    if (id == InvalidLocal || static_cast<std::size_t>(id) > locals.size()) return nullptr;
    return &locals[static_cast<std::size_t>(id - 1)];
}
const LocalDecl* Function::local(LocalId id) const noexcept {
    if (id == InvalidLocal || static_cast<std::size_t>(id) > locals.size()) return nullptr;
    return &locals[static_cast<std::size_t>(id - 1)];
}
BasicBlock* Function::block(BlockId id) noexcept {
    auto it = std::find_if(blocks.begin(), blocks.end(), [id](const BasicBlock& b) { return b.id == id; });
    return it == blocks.end() ? nullptr : &*it;
}
const BasicBlock* Function::block(BlockId id) const noexcept {
    auto it = std::find_if(blocks.begin(), blocks.end(), [id](const BasicBlock& b) { return b.id == id; });
    return it == blocks.end() ? nullptr : &*it;
}

namespace {
Type lowerType(const ir::Type& type) { return {type.kind, type.name}; }

bool compatibleTypes(const Type& left, const Type& right) {
    if (left.kind == ir::TypeKind::Unknown || right.kind == ir::TypeKind::Unknown)
        return true;
    if (left.kind != right.kind) return false;
    switch (left.kind) {
    case ir::TypeKind::Pointer:
    case ir::TypeKind::Array:
    case ir::TypeKind::Iterator:
    case ir::TypeKind::Task:
    case ir::TypeKind::Aggregate:
    case ir::TypeKind::Enum:
        return left.name == right.name;
    default:
        // Primitive aliases (int/Int/i64, String/string, etc.) share a kind.
        return true;
    }
}
bool producesValue(const ir::Instruction& i) {
    switch (i.opcode) {
    case ir::Opcode::Constant: case ir::Opcode::ArrayConstruct: case ir::Opcode::EnumConstruct:
    case ir::Opcode::TaskConstruct: case ir::Opcode::FunctionReference: case ir::Opcode::Allocate:
    case ir::Opcode::Load: case ir::Opcode::Unary: case ir::Opcode::Binary: case ir::Opcode::GetMember:
    case ir::Opcode::GetIndex: case ir::Opcode::IteratorBegin: case ir::Opcode::IteratorHasNext:
    case ir::Opcode::IteratorNext: return true;
    case ir::Opcode::Call: case ir::Opcode::IndirectCall: case ir::Opcode::TaskGet:
        return i.type.kind != ir::TypeKind::Void;
    case ir::Opcode::Store: case ir::Opcode::SetMember: case ir::Opcode::SetIndex: return false;
    }
    return false;
}

bool hasSideEffects(ir::Opcode opcode) {
    switch (opcode) {
    case ir::Opcode::Store:
    case ir::Opcode::Call:
    case ir::Opcode::IndirectCall:
    case ir::Opcode::Allocate:
    case ir::Opcode::TaskConstruct:
    case ir::Opcode::IteratorNext:
    case ir::Opcode::SetMember:
    case ir::Opcode::SetIndex:
        return true;
    default:
        return false;
    }
}

bool mayTrap(ir::Opcode opcode, const std::string& operation) {
    return opcode == ir::Opcode::Call || opcode == ir::Opcode::IndirectCall ||
           opcode == ir::Opcode::Load || opcode == ir::Opcode::Allocate ||
           opcode == ir::Opcode::GetMember || opcode == ir::Opcode::GetIndex ||
           operation == "/" || operation == "%" || operation == "as!";
}

struct FunctionBuilder {
    Function output;
    std::unordered_map<ir::ValueId, LocalId> values;
    std::vector<Diagnostic> diagnostics;

    LocalId addLocal(const std::string& name, const Type& type, bool argument,
                     ir::SymbolId symbol = ir::InvalidSymbol,
                     ir::ValueId sourceValue = ir::InvalidValue) {
        if (output.locals.size() >= static_cast<std::size_t>(std::numeric_limits<LocalId>::max() - 1))
            return InvalidLocal;
        LocalDecl local;
        local.id = static_cast<LocalId>(output.locals.size() + 1);
        local.name = name.empty() ? "tmp" + std::to_string(local.id) : name;
        local.type = type;
        local.argument = argument;
        local.mutableValue = true;
        local.symbol = symbol;
        local.sourceValue = sourceValue;
        output.locals.push_back(std::move(local));
        output.nextLocal = static_cast<LocalId>(output.locals.size() + 1);
        if (argument) output.arguments.push_back(output.locals.back().id);
        return output.locals.back().id;
    }
    LocalId value(ir::ValueId id) const {
        auto it = values.find(id);
        return it == values.end() ? InvalidLocal : it->second;
    }
    Type instructionType(const ir::Instruction& instruction) const {
        return lowerType(instruction.type);
    }
    void build(const ir::Function& source) {
        output.symbol = source.symbol;
        output.name = source.name;
        output.returnType = lowerType(source.returnType);
        output.external = source.external;
        output.isAsync = source.isAsync;
        for (const auto& parameter : source.parameters) {
            LocalId local = addLocal(parameter.name, lowerType(parameter.type), true, parameter.symbol, parameter.value);
            if (local) values.emplace(parameter.value, local);
        }
        for (const auto& capture : source.captures) {
            LocalId local = addLocal(capture.name, lowerType(capture.type), true, capture.symbol, capture.value);
            if (local) values.emplace(capture.value, local);
        }
        for (const auto& block : source.blocks) {
            BasicBlock target;
            target.id = block.id;
            target.name = block.name;
            output.blocks.push_back(std::move(target));
        }
        // Block layout is not a dominance order; predeclare all result locals first.
        for (const auto& block : source.blocks) {
            for (const auto& instruction : block.instructions) {
                if (!producesValue(instruction) || !instruction.result) continue;
                if (values.count(instruction.result)) {
                    diagnostics.push_back({"duplicate source value while constructing MIR", source.name, block.id});
                    continue;
                }
                LocalId destination = addLocal("v" + std::to_string(instruction.result),
                                                instructionType(instruction), false, instruction.symbol, instruction.result);
                if (!destination) {
                    diagnostics.push_back({"MIR local identifier space exhausted", source.name, block.id});
                    continue;
                }
                values.emplace(instruction.result, destination);
                if (auto* local = output.local(destination))
                    local->originOpcode = instruction.opcode;
                if (instruction.opcode == ir::Opcode::Allocate) {
                    if (auto* local = output.local(destination)) local->storageAddress = true;
                }
            }
        }
        for (std::size_t b = 0; b < source.blocks.size(); ++b) {
            const auto& from = source.blocks[b];
            auto& to = output.blocks[b];
            for (std::size_t instructionIndex = 0;
                 instructionIndex < from.instructions.size(); ++instructionIndex) {
                const auto& instruction = from.instructions[instructionIndex];
                Statement statement;
                statement.sourceIndex = instructionIndex;
                statement.sourceOpcode = instruction.opcode;
                statement.type = instructionType(instruction);
                statement.operation = instruction.text;
                statement.symbol = instruction.symbol;
                statement.location = instruction.location;
                statement.sideEffect = hasSideEffects(instruction.opcode);
                statement.mayTrap = mayTrap(instruction.opcode, instruction.text);
                for (ir::ValueId operand : instruction.operands) {
                    LocalId local = value(operand);
                    if (!local) {
                        diagnostics.push_back({"MIR operand references an unmapped IR value", source.name, from.id});
                        continue;
                    }
                    statement.operands.push_back(local);
                }
                if (statement.operands.size() != instruction.operands.size()) continue;
                if (instruction.result) {
                    statement.kind = StatementKind::Assign;
                    statement.destination = value(instruction.result);
                    if (!statement.destination) {
                        diagnostics.push_back({"MIR instruction result was not predeclared", source.name, from.id});
                        continue;
                    }
                } else {
                    statement.kind = StatementKind::Evaluate;
                }
                to.statements.push_back(std::move(statement));
            }
            const auto& terminator = from.terminator;
            switch (terminator.kind) {
            case ir::Terminator::Kind::Branch:
                to.terminator.kind = TerminatorKind::Goto;
                to.terminator.target = terminator.first;
                break;
            case ir::Terminator::Kind::ConditionalBranch:
                to.terminator.kind = TerminatorKind::Switch;
                to.terminator.condition = value(terminator.condition);
                to.terminator.target = terminator.first;
                to.terminator.otherwise = terminator.second;
                break;
            case ir::Terminator::Kind::Return:
                to.terminator.kind = TerminatorKind::Return;
                to.terminator.returnValue = value(terminator.value);
                break;
            case ir::Terminator::Kind::Unreachable:
                to.terminator.kind = TerminatorKind::Unreachable;
                break;
            case ir::Terminator::Kind::None:
                diagnostics.push_back({"IR basic block has no terminator", source.name, from.id});
                to.terminator.kind = TerminatorKind::Unreachable;
                break;
            }
        }
    }
};

struct ConstantValue {
    Type type;
    std::string literal;
};

bool parseInteger(const std::string& text, long long& value) {
    if (text.empty()) return false;
    char* end = nullptr;
    errno = 0;
    value = std::strtoll(text.c_str(), &end, 10);
    return errno != ERANGE && end == text.c_str() + text.size();
}

bool foldStatement(const Statement& statement,
                   const std::unordered_map<LocalId, ConstantValue>& constants,
                   std::string& literal) {
    if (statement.mayTrap || statement.kind != StatementKind::Assign ||
        !statement.destination) return false;

    if (statement.sourceOpcode == ir::Opcode::Unary && statement.operands.size() == 1) {
        auto found = constants.find(statement.operands[0]);
        if (found == constants.end() || found->second.type.kind != statement.type.kind)
            return false;
        if (statement.type.kind == ir::TypeKind::Int) {
            long long value = 0;
            if (!parseInteger(found->second.literal, value)) return false;
            if (statement.operation == "+") literal = std::to_string(value);
            else if (statement.operation == "-") {
                if (value == LLONG_MIN) return false;
                literal = std::to_string(-value);
            } else return false;
            return true;
        }
        if (statement.type.kind == ir::TypeKind::Bool && statement.operation == "!") {
            if (found->second.literal == "true" || found->second.literal == "1")
                literal = "false";
            else if (found->second.literal == "false" || found->second.literal == "0")
                literal = "true";
            else return false;
            return true;
        }
        return false;
    }

    if (statement.sourceOpcode != ir::Opcode::Binary || statement.operands.size() != 2)
        return false;
    auto left = constants.find(statement.operands[0]);
    auto right = constants.find(statement.operands[1]);
    if (left == constants.end() || right == constants.end() ||
        left->second.type.kind != right->second.type.kind) return false;

    const std::string& op = statement.operation;
    const bool comparison = op == "==" || op == "!=" || op == "<" ||
                            op == "<=" || op == ">" || op == ">=";
    if (left->second.type.kind == ir::TypeKind::Bool) {
        if (statement.type.kind != ir::TypeKind::Bool) return false;
        auto boolean = [](const std::string& value, bool& out) {
            if (value == "true" || value == "1") { out = true; return true; }
            if (value == "false" || value == "0") { out = false; return true; }
            return false;
        };
        bool a = false, b = false;
        if (!boolean(left->second.literal, a) || !boolean(right->second.literal, b))
            return false;
        if (op == "&&" || op == "and") literal = (a && b) ? "true" : "false";
        else if (op == "||" || op == "or") literal = (a || b) ? "true" : "false";
        else if (op == "^^") literal = (a != b) ? "true" : "false";
        else if (op == "==") literal = (a == b) ? "true" : "false";
        else if (op == "!=") literal = (a != b) ? "true" : "false";
        else return false;
        return true;
    }

    if (left->second.type.kind != ir::TypeKind::Int) return false;
    long long a = 0, b = 0, value = 0;
    if (!parseInteger(left->second.literal, a) ||
        !parseInteger(right->second.literal, b)) return false;

    if (comparison) {
        if (statement.type.kind != ir::TypeKind::Bool) return false;
        const bool result = op == "==" ? a == b : op == "!=" ? a != b :
                            op == "<" ? a < b : op == "<=" ? a <= b :
                            op == ">" ? a > b : a >= b;
        literal = result ? "true" : "false";
        return true;
    }
    if (statement.type.kind != ir::TypeKind::Int) return false;
    if (op == "+") { if (__builtin_add_overflow(a, b, &value)) return false; }
    else if (op == "-") { if (__builtin_sub_overflow(a, b, &value)) return false; }
    else if (op == "*") { if (__builtin_mul_overflow(a, b, &value)) return false; }
    else if (op == "/" || op == "%") {
        if (!b || (a == LLONG_MIN && b == -1)) return false;
        value = op == "/" ? a / b : a % b;
    } else return false;
    literal = std::to_string(value);
    return true;
}

std::vector<BlockId> successors(const BasicBlock& block) {
    std::vector<BlockId> result;
    auto append = [&](BlockId target) {
        if (target && std::find(result.begin(), result.end(), target) == result.end())
            result.push_back(target);
    };
    switch (block.terminator.kind) {
    case TerminatorKind::Goto:
        append(block.terminator.target);
        break;
    case TerminatorKind::Switch:
        append(block.terminator.target);
        append(block.terminator.otherwise);
        for (const auto& target : block.terminator.targets) append(target.target);
        break;
    case TerminatorKind::Call:
        append(block.terminator.target);
        break;
    default:
        break;
    }
    return result;
}
} // namespace

LoweringResult Construction::run(const ir::Module& source) {
    LoweringResult result;
    result.module.name = source.name;
    result.module.symbols = source.symbols;
    result.module.types = source.types;
    result.module.functions.reserve(source.functions.size());
    const auto sourceDiagnostics = ir::Verifier{}.verify(source);
    if (!sourceDiagnostics.empty()) {
        for (const auto& diagnostic : sourceDiagnostics)
            result.diagnostics.push_back({diagnostic.message, {}, InvalidBlock, InvalidLocal});
        return result;
    }
    for (const auto& function : source.functions) {
        FunctionBuilder builder;
        builder.build(function);
        result.diagnostics.insert(result.diagnostics.end(), builder.diagnostics.begin(), builder.diagnostics.end());
        result.module.functions.push_back(std::move(builder.output));
    }
    if (result.diagnostics.empty()) result.diagnostics = Verifier::verify(result.module);
    return result;
}

DataflowResult DataflowAnalysis::run(const Function& function) {
    DataflowResult result;
    if (function.blocks.empty()) {
        result.diagnostics.push_back({"function has no basic blocks", function.name});
        return result;
    }

    std::unordered_map<BlockId, std::size_t> index;
    std::unordered_map<BlockId, std::vector<BlockId>> predecessors;
    for (std::size_t i = 0; i < function.blocks.size(); ++i) {
        index.emplace(function.blocks[i].id, i);
    }
    for (const auto& block : function.blocks) {
        for (BlockId target : successors(block)) {
            if (index.count(target)) predecessors[target].push_back(block.id);
        }
    }

    std::unordered_set<BlockId> reachable;
    std::vector<BlockId> work{function.blocks.front().id};
    while (!work.empty()) {
        BlockId id = work.back();
        work.pop_back();
        if (!reachable.insert(id).second) continue;
        const BasicBlock* block = function.block(id);
        if (!block) continue;
        for (BlockId target : successors(*block)) if (index.count(target)) work.push_back(target);
    }
    result.reachableBlocks.assign(reachable.begin(), reachable.end());
    std::sort(result.reachableBlocks.begin(), result.reachableBlocks.end());

    using Set = std::unordered_set<LocalId>;
    std::unordered_map<BlockId, Set> use, def, liveIn, liveOut;
    for (const auto& block : function.blocks) {
        if (!reachable.count(block.id)) continue;
        for (const auto& statement : block.statements) {
            for (LocalId operand : statement.operands)
                if (operand && !def[block.id].count(operand)) use[block.id].insert(operand);
            if (statement.kind == StatementKind::Assign && statement.destination)
                def[block.id].insert(statement.destination);
        }
        if (block.terminator.condition && !def[block.id].count(block.terminator.condition))
            use[block.id].insert(block.terminator.condition);
        if (block.terminator.returnValue && !def[block.id].count(block.terminator.returnValue))
            use[block.id].insert(block.terminator.returnValue);
        if (block.terminator.callDestination) def[block.id].insert(block.terminator.callDestination);
        for (LocalId arg : block.terminator.callArguments)
            if (arg && !def[block.id].count(arg)) use[block.id].insert(arg);
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (auto it = function.blocks.rbegin(); it != function.blocks.rend(); ++it) {
            const auto& block = *it;
            if (!reachable.count(block.id)) continue;
            Set out;
            for (BlockId target : successors(block))
                for (LocalId value : liveIn[target]) out.insert(value);
            Set in = use[block.id];
            for (LocalId value : out) if (!def[block.id].count(value)) in.insert(value);
            if (out != liveOut[block.id] || in != liveIn[block.id]) {
                liveOut[block.id] = std::move(out);
                liveIn[block.id] = std::move(in);
                changed = true;
            }
        }
    }
    Set allIn, allOut;
    for (BlockId id : result.reachableBlocks) {
        BlockDataflow facts;
        facts.block = id;
        facts.liveIn.assign(liveIn[id].begin(), liveIn[id].end());
        facts.liveOut.assign(liveOut[id].begin(), liveOut[id].end());
        std::sort(facts.liveIn.begin(), facts.liveIn.end());
        std::sort(facts.liveOut.begin(), facts.liveOut.end());
        allIn.insert(liveIn[id].begin(), liveIn[id].end());
        allOut.insert(liveOut[id].begin(), liveOut[id].end());
        result.blocks.push_back(std::move(facts));
    }
    result.liveIn.assign(allIn.begin(), allIn.end());
    result.liveOut.assign(allOut.begin(), allOut.end());
    std::sort(result.liveIn.begin(), result.liveIn.end());
    std::sort(result.liveOut.begin(), result.liveOut.end());
    return result;
}

std::vector<Diagnostic> Verifier::verify(const Module& module) {
    std::vector<Diagnostic> errors;
    auto error = [&](const std::string& message, const Function& function,
                     BlockId block = InvalidBlock, LocalId local = InvalidLocal) {
        errors.push_back({message, function.name, block, local});
    };
    std::unordered_set<std::string> names;
    for (const auto& function : module.functions) {
        if (function.name.empty() || !names.insert(function.name).second)
            error("function name is empty or duplicated", function);
        if (function.external) {
            if (!function.blocks.empty()) error("external function must not contain basic blocks", function);
            continue;
        }
        if (function.blocks.empty()) {
            error("defined function has no entry block", function);
            continue;
        }
        std::unordered_set<LocalId> locals;
        for (std::size_t i = 0; i < function.locals.size(); ++i) {
            const auto& local = function.locals[i];
            if (!local.id || local.id != i + 1 || !locals.insert(local.id).second)
                error("local IDs must be unique, nonzero, and densely allocated", function, 0, local.id);
        }
        std::unordered_set<LocalId> argumentIds;
        for (LocalId argument : function.arguments) {
            const auto* local = function.local(argument);
            if (!local || !local->argument)
                error("function argument list references a non-argument local", function, 0, argument);
            if (!argumentIds.insert(argument).second)
                error("function argument list contains a duplicate local", function, 0, argument);
        }
        for (const auto& local : function.locals) {
            if (local.argument && !argumentIds.count(local.id))
                error("argument local is missing from the function argument list", function, 0, local.id);
        }
        if (function.nextLocal != function.locals.size() + 1)
            error("nextLocal must be the next unused dense local identifier", function);
        std::unordered_set<BlockId> blockIds;
        for (const auto& block : function.blocks) {
            if (!block.id || !blockIds.insert(block.id).second)
                error("block IDs must be unique and nonzero", function, block.id);
        }
        std::unordered_map<BlockId, std::unordered_set<BlockId>> preds;
        for (const auto& block : function.blocks) {
            for (BlockId target : successors(block)) {
                if (!target || !blockIds.count(target))
                    error("terminator targets an unknown basic block", function, block.id);
                else preds[target].insert(block.id);
            }
        }
        for (const auto& block : function.blocks) {
            auto checkLocal = [&](LocalId id) {
                if (id && !function.local(id))
                    error("statement or terminator references an unknown local", function, block.id, id);
            };
            for (const auto& statement : block.statements) {
                if (statement.kind == StatementKind::Assign) {
                    checkLocal(statement.destination);
                    if (!statement.destination)
                        error("assignment has no destination local", function, block.id);
                    const auto* destination = function.local(statement.destination);
                    if (destination && !compatibleTypes(destination->type, statement.type))
                        error("assignment type does not match destination local", function,
                              block.id, statement.destination);
                } else if (statement.destination) {
                    error("non-assignment statement defines a destination local", function,
                          block.id, statement.destination);
                }
                for (LocalId operand : statement.operands) checkLocal(operand);

                std::size_t expected = std::numeric_limits<std::size_t>::max();
                switch (statement.sourceOpcode) {
                case ir::Opcode::Constant:
                case ir::Opcode::Allocate:
                case ir::Opcode::FunctionReference:
                    expected = 0; break;
                case ir::Opcode::Load:
                case ir::Opcode::Unary:
                case ir::Opcode::GetMember:
                case ir::Opcode::IteratorBegin:
                case ir::Opcode::IteratorHasNext:
                case ir::Opcode::IteratorNext:
                case ir::Opcode::TaskGet:
                    expected = 1; break;
                case ir::Opcode::Store:
                case ir::Opcode::Binary:
                case ir::Opcode::GetIndex:
                case ir::Opcode::SetMember:
                    expected = 2; break;
                case ir::Opcode::SetIndex:
                    expected = 3; break;
                case ir::Opcode::ArrayConstruct:
                case ir::Opcode::EnumConstruct:
                case ir::Opcode::Call:
                    break;
                case ir::Opcode::TaskConstruct:
                    if (statement.operands.size() > 1)
                        error("task construction has too many operands", function, block.id,
                              statement.destination);
                    break;
                case ir::Opcode::IndirectCall:
                    if (statement.operands.empty())
                        error("indirect call has no callee operand", function, block.id,
                              statement.destination);
                    break;
                }
                if (expected != std::numeric_limits<std::size_t>::max() &&
                    statement.operands.size() != expected)
                    error("instruction operand count is invalid for its opcode", function,
                          block.id, statement.destination);
            }
            checkLocal(block.terminator.condition);
            checkLocal(block.terminator.returnValue);
            checkLocal(block.terminator.callDestination);
            for (LocalId arg : block.terminator.callArguments) checkLocal(arg);
            switch (block.terminator.kind) {
            case TerminatorKind::Goto:
                if (!block.terminator.target)
                    error("goto terminator has no target block", function, block.id);
                break;
            case TerminatorKind::Switch:
                if (!block.terminator.target || !block.terminator.otherwise)
                    error("conditional terminator must have both successor blocks", function, block.id);
                break;
            case TerminatorKind::Call:
                if (!block.terminator.target)
                    error("call terminator has no continuation block", function, block.id);
                if (block.terminator.callee.empty())
                    error("call terminator has no callee", function, block.id);
                break;
            case TerminatorKind::Return:
            case TerminatorKind::Unreachable:
                break;
            }
            if (block.terminator.kind != TerminatorKind::Switch && block.terminator.condition)
                error("only a conditional terminator may use a condition local", function,
                      block.id, block.terminator.condition);
            if (block.terminator.kind != TerminatorKind::Return && block.terminator.returnValue)
                error("only a return terminator may use a return value", function,
                      block.id, block.terminator.returnValue);
            if (block.terminator.kind != TerminatorKind::Call &&
                (block.terminator.callDestination || !block.terminator.callArguments.empty()))
                error("only a call terminator may define a call destination or arguments",
                      function, block.id, block.terminator.callDestination);
            if (block.terminator.kind == TerminatorKind::Switch) {
                if (!block.terminator.condition)
                    error("switch terminator has no condition local", function, block.id);
                else {
                    const auto* condition = function.local(block.terminator.condition);
                    if (condition && condition->type.kind != ir::TypeKind::Bool)
                        error("switch condition local is not boolean", function, block.id,
                              block.terminator.condition);
                }
            }
            if (block.terminator.kind == TerminatorKind::Return &&
                function.returnType.kind != ir::TypeKind::Void &&
                function.returnType.kind != ir::TypeKind::Unknown &&
                !block.terminator.returnValue)
                error("non-void function returns without a value", function, block.id);
            if (block.terminator.kind == TerminatorKind::Return &&
                function.returnType.kind == ir::TypeKind::Void &&
                !function.isAsync && block.terminator.returnValue)
                error("void function returns a value", function, block.id, block.terminator.returnValue);
            if (block.terminator.kind == TerminatorKind::Return &&
                function.returnType.kind == ir::TypeKind::Void &&
                function.isAsync && !block.terminator.returnValue)
                error("async void function must return its task value", function, block.id);
            if (block.terminator.kind == TerminatorKind::Return && block.terminator.returnValue) {
                const auto* returned = function.local(block.terminator.returnValue);
                if (returned && !compatibleTypes(returned->type, function.returnType))
                    error("return local type does not match function return type", function,
                          block.id, block.terminator.returnValue);
            }
        }
    }
    return errors;
}

OptimizationResult Optimizer::run(Module& module, bool verifyInput) {
    OptimizationResult result;
    if (verifyInput) {
        auto errors = Verifier::verify(module);
        if (!errors.empty()) {
            result.diagnostics = std::move(errors);
            return result;
        }
    }

    for (auto& function : module.functions) {
        if (function.external || function.blocks.empty()) continue;
        bool changed = true;
        while (changed) {
            changed = false;
            ++result.statistics.passesExecuted;

            // Forward constant propagation across the CFG. The lattice is
            // Unknown (not yet reached), Constant(value), or Overdefined.
            // Joins retain a constant only when every reachable predecessor
            // agrees; writes and call destinations kill stale facts.
            const auto controlFlow = DataflowAnalysis::run(function);
            if (!controlFlow.ok()) {
                result.diagnostics.insert(result.diagnostics.end(),
                    controlFlow.diagnostics.begin(), controlFlow.diagnostics.end());
                break;
            }
            struct ConstantFact {
                unsigned char state{0}; // 0 = Unknown, 1 = Constant, 2 = Overdefined
                ConstantValue value{};
            };
            const std::size_t localCount = function.locals.size();
            const std::size_t blockCount = function.blocks.size();
            std::unordered_map<BlockId, std::size_t> blockIndices;
            blockIndices.reserve(blockCount);
            for (std::size_t index = 0; index < blockCount; ++index)
                blockIndices.emplace(function.blocks[index].id, index);
            std::unordered_set<BlockId> constantReachable(
                controlFlow.reachableBlocks.begin(), controlFlow.reachableBlocks.end());
            std::vector<std::vector<std::size_t>> predecessors(blockCount);
            for (std::size_t index = 0; index < blockCount; ++index) {
                const auto& block = function.blocks[index];
                for (BlockId target : successors(block)) {
                    const auto found = blockIndices.find(target);
                    if (found != blockIndices.end() && constantReachable.count(target))
                        predecessors[found->second].push_back(index);
                }
            }

            std::vector<std::vector<ConstantFact>> incoming(
                blockCount, std::vector<ConstantFact>(localCount + 1));
            std::vector<std::vector<ConstantFact>> outgoing(
                blockCount, std::vector<ConstantFact>(localCount + 1));
            const auto sameConstant = [](const ConstantValue& left,
                                         const ConstantValue& right) {
                if (left.type.kind != right.type.kind ||
                    left.literal != right.literal) return false;
                switch (left.type.kind) {
                case ir::TypeKind::Pointer:
                case ir::TypeKind::Array:
                case ir::TypeKind::Iterator:
                case ir::TypeKind::Task:
                case ir::TypeKind::Aggregate:
                case ir::TypeKind::Enum:
                    return left.type.name == right.type.name;
                default:
                    return true;
                }
            };
            const auto sameFact = [&](const ConstantFact& left, const ConstantFact& right) {
                if (left.state != right.state) return false;
                if (left.state != 1) return true;
                return sameConstant(left.value, right.value);
            };
            const auto joinFact = [&](const ConstantFact& left, const ConstantFact& right) {
                if (left.state == 0) return right;
                if (right.state == 0) return left;
                if (left.state == 1 && right.state == 1 &&
                    sameConstant(left.value, right.value)) return left;
                ConstantFact overdefined;
                overdefined.state = 2;
                return overdefined;
            };
            const std::size_t entryIndex = blockIndices.at(function.blocks.front().id);
            for (std::size_t local = 1; local <= localCount; ++local)
                incoming[entryIndex][local].state = 2;

            auto transferConstants = [&](const BasicBlock& block,
                                         std::vector<ConstantFact> state) {
                std::unordered_map<LocalId, ConstantValue> constants;
                for (std::size_t local = 1; local <= localCount; ++local)
                    if (state[local].state == 1)
                        constants.emplace(static_cast<LocalId>(local), state[local].value);
                for (const auto& statement : block.statements) {
                    if (statement.kind == StatementKind::Assign && statement.destination) {
                        std::string folded;
                        if (statement.sourceOpcode == ir::Opcode::Constant) {
                            state[statement.destination] = {1, {statement.type, statement.operation}};
                            constants[statement.destination] = {statement.type, statement.operation};
                        } else if (foldStatement(statement, constants, folded)) {
                            state[statement.destination] = {1, {statement.type, folded}};
                            constants[statement.destination] = {statement.type, std::move(folded)};
                        } else {
                            state[statement.destination].state = 2;
                            constants.erase(statement.destination);
                        }
                    } else if ((statement.kind == StatementKind::StorageLive ||
                                statement.kind == StatementKind::StorageDead ||
                                statement.kind == StatementKind::Deinit) &&
                               statement.destination) {
                        state[statement.destination].state = 2;
                        constants.erase(statement.destination);
                    }
                }
                if (block.terminator.callDestination) {
                    state[block.terminator.callDestination].state = 2;
                }
                return state;
            };

            bool factsChanged = true;
            while (factsChanged) {
                factsChanged = false;
                for (std::size_t index = 0; index < blockCount; ++index) {
                    const auto& block = function.blocks[index];
                    if (!constantReachable.count(block.id)) continue;
                    std::vector<ConstantFact> nextIn(localCount + 1);
                    if (index == entryIndex) {
                        for (std::size_t local = 1; local <= localCount; ++local)
                            nextIn[local].state = 2;
                    } else if (!predecessors[index].empty()) {
                        nextIn = outgoing[predecessors[index].front()];
                        for (std::size_t pred = 1; pred < predecessors[index].size(); ++pred) {
                            const auto& predecessorState =
                                outgoing[predecessors[index][pred]];
                            for (std::size_t local = 1; local <= localCount; ++local)
                                nextIn[local] = joinFact(nextIn[local], predecessorState[local]);
                        }
                    }
                    auto nextOut = transferConstants(block, nextIn);
                    bool blockChanged = false;
                    for (std::size_t local = 1; local <= localCount; ++local) {
                        if (!sameFact(nextIn[local], incoming[index][local]) ||
                            !sameFact(nextOut[local], outgoing[index][local])) {
                            blockChanged = true;
                            break;
                        }
                    }
                    if (blockChanged) {
                        incoming[index] = std::move(nextIn);
                        outgoing[index] = std::move(nextOut);
                        factsChanged = true;
                    }
                }
            }

            for (std::size_t index = 0; index < blockCount; ++index) {
                auto& block = function.blocks[index];
                if (!constantReachable.count(block.id)) continue;
                std::unordered_map<LocalId, ConstantValue> constants;
                std::unordered_set<LocalId> incomingConstants;
                for (std::size_t local = 1; local <= localCount; ++local) {
                    if (incoming[index][local].state != 1) continue;
                    const auto id = static_cast<LocalId>(local);
                    constants.emplace(id, incoming[index][local].value);
                    incomingConstants.insert(id);
                }
                for (auto& statement : block.statements) {
                    std::string folded;
                    if (foldStatement(statement, constants, folded)) {
                        const bool usesIncomingConstant = std::any_of(
                            statement.operands.begin(), statement.operands.end(),
                            [&](LocalId operand) { return incomingConstants.count(operand) != 0; });
                        statement.sourceOpcode = ir::Opcode::Constant;
                        statement.operation = std::move(folded);
                        statement.operands.clear();
                        statement.sideEffect = false;
                        statement.mayTrap = false;
                        ++result.statistics.constantsFolded;
                        if (usesIncomingConstant)
                            ++result.statistics.crossBlockConstantsFolded;
                        changed = true;
                    }
                    if ((statement.kind == StatementKind::StorageLive ||
                         statement.kind == StatementKind::StorageDead ||
                         statement.kind == StatementKind::Deinit) && statement.destination) {
                        constants.erase(statement.destination);
                        continue;
                    }
                    if (statement.kind != StatementKind::Assign || !statement.destination)
                        continue;
                    if (statement.sourceOpcode == ir::Opcode::Constant) {
                        constants[statement.destination] = {statement.type, statement.operation};
                    } else {
                        constants.erase(statement.destination);
                    }
                }
                if (block.terminator.callDestination)
                    constants.erase(block.terminator.callDestination);

                if (block.terminator.kind == TerminatorKind::Switch &&
                    block.terminator.condition) {
                    auto condition = constants.find(block.terminator.condition);
                    if (condition != constants.end() &&
                        condition->second.type.kind == ir::TypeKind::Bool) {
                        const auto& literal = condition->second.literal;
                        if (literal == "true" || literal == "false" ||
                            literal == "1" || literal == "0") {
                            const bool takeFirst = literal == "true" || literal == "1";
                            block.terminator.kind = TerminatorKind::Goto;
                            block.terminator.target = takeFirst
                                ? block.terminator.target : block.terminator.otherwise;
                            block.terminator.otherwise = InvalidBlock;
                            block.terminator.condition = InvalidLocal;
                            ++result.statistics.branchesFolded;
                            changed = true;
                        }
                    }
                }
            }

            const auto analysis = DataflowAnalysis::run(function);
            if (!analysis.ok()) {
                result.diagnostics.insert(result.diagnostics.end(),
                                          analysis.diagnostics.begin(), analysis.diagnostics.end());
                break;
            }
            std::unordered_set<BlockId> reachable(analysis.reachableBlocks.begin(),
                                                   analysis.reachableBlocks.end());
            const auto oldBlocks = function.blocks.size();
            function.blocks.erase(std::remove_if(function.blocks.begin(), function.blocks.end(),
                [&](const BasicBlock& block) { return !reachable.count(block.id); }),
                function.blocks.end());
            const auto removedBlocks = oldBlocks - function.blocks.size();
            result.statistics.blocksRemoved += removedBlocks;
            if (removedBlocks) changed = true;

            for (auto& block : function.blocks) {
                std::unordered_set<LocalId> needed;
                auto facts = std::find_if(analysis.blocks.begin(), analysis.blocks.end(),
                    [&](const BlockDataflow& item) { return item.block == block.id; });
                if (facts != analysis.blocks.end())
                    needed.insert(facts->liveOut.begin(), facts->liveOut.end());
                if (block.terminator.condition) needed.insert(block.terminator.condition);
                if (block.terminator.returnValue) needed.insert(block.terminator.returnValue);
                for (LocalId arg : block.terminator.callArguments) needed.insert(arg);

                for (auto it = block.statements.rbegin(); it != block.statements.rend(); ++it) {
                    const bool defines = it->kind == StatementKind::Assign && it->destination;
                    const bool observable = it->sideEffect || it->mayTrap ||
                                            it->kind == StatementKind::Evaluate;
                    const bool keep = observable || !defines || needed.count(it->destination);
                    if (!keep) {
                        it->kind = StatementKind::Nop;
                        it->operands.clear();
                        ++result.statistics.statementsRemoved;
                        changed = true;
                    } else {
                        if (defines) needed.erase(it->destination);
                        needed.insert(it->operands.begin(), it->operands.end());
                    }
                }
                block.statements.erase(std::remove_if(block.statements.begin(), block.statements.end(),
                    [](const Statement& statement) { return statement.kind == StatementKind::Nop; }),
                    block.statements.end());
            }
        }
    }

    if (result.diagnostics.empty())
        result.diagnostics = Verifier::verify(module);
    return result;
}

} // namespace argonc::mir
