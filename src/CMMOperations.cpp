#include "basicc/cmm/CMM.hpp"

#include <algorithm>
#include <limits>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace basicc::cmm {
namespace {

LocalFacts* localFacts(FunctionFacts& facts, mir::LocalId local) {
    if (!local || static_cast<std::size_t>(local) > facts.locals.size()) return nullptr;
    return &facts.locals[static_cast<std::size_t>(local - 1)];
}

void addOperation(Plan& plan, const mir::Function& function, mir::BlockId block,
                  std::size_t index, mir::LocalId local, InternalOperationKind kind,
                  std::size_t sourceIndex = static_cast<std::size_t>(-1)) {
    if (!local) return;
    plan.operations.push_back({function.name, block, index, local, kind, sourceIndex});
}

ir::Type typeByName(const mir::Module& module, const std::string& name) {
    auto declaration = std::find_if(module.types.begin(), module.types.end(),
        [&](const ir::TypeDeclaration& item) { return item.name == name; });
    if (declaration != module.types.end())
        return {declaration->kind == "enum" ? ir::TypeKind::Enum
                                            : ir::TypeKind::Aggregate, name};
    if (name == "String" || name == "string" || name == "str" || name == "Str")
        return {ir::TypeKind::String, name};
    if (name.rfind("Array<", 0) == 0) return {ir::TypeKind::Array, name};
    if (name.rfind("Task<", 0) == 0) return {ir::TypeKind::Task, name};
    if (name.rfind("Iterator<", 0) == 0) return {ir::TypeKind::Iterator, name};
    return {ir::TypeKind::Unknown, name};
}

ir::Type storageType(const mir::Module& module, const mir::LocalDecl& local) {
    if (local.storageAddress && local.symbol != ir::InvalidSymbol) {
        auto symbol = std::find_if(module.symbols.begin(), module.symbols.end(),
            [&](const semantic::SymbolInfo& item) { return item.id == local.symbol; });
        if (symbol != module.symbols.end() && !symbol->declaredType.empty())
            return typeByName(module, symbol->declaredType);
    }
    return {local.type.kind, local.type.name};
}

bool typeNeedsDrop(const mir::Module& module, const ir::Type& type,
                   std::unordered_set<std::string>& active) {
    switch (type.kind) {
    case ir::TypeKind::String:
    case ir::TypeKind::Array:
    case ir::TypeKind::Task:
    case ir::TypeKind::Iterator:
        return true;
    case ir::TypeKind::Aggregate:
    case ir::TypeKind::Enum: {
        if (!active.insert(type.name).second) return true;
        auto declaration = std::find_if(module.types.begin(), module.types.end(),
            [&](const ir::TypeDeclaration& item) { return item.name == type.name; });
        bool result = type.kind == ir::TypeKind::Aggregate;
        if (declaration != module.types.end()) {
            for (const auto& member : declaration->members) {
                result = result || typeNeedsDrop(module, member.type, active);
                for (const auto& payload : member.payloadTypes)
                    result = result || typeNeedsDrop(module, payload, active);
            }
        }
        active.erase(type.name);
        return result;
    }
    default:
        return false;
    }
}

std::size_t sourceBlockEnd(const mir::BasicBlock& block) {
    std::size_t end = 0;
    for (const auto& statement : block.statements)
        if (statement.sourceIndex != static_cast<std::size_t>(-1))
            end = std::max(end, statement.sourceIndex + 1);
    return end;
}

} // namespace

void InternalOperationGenerator::run(const mir::Module& module, Plan& plan) {
    (void)module;
    plan.operations.clear();
}

void InitializationPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (function.external || function.blocks.empty() ||
            f >= plan.analysis.functions.size()) continue;
        auto& facts = plan.analysis.functions[f];
        const mir::BlockId entry = function.blocks.empty()
            ? mir::InvalidBlock : function.blocks.front().id;

        for (auto argument : function.arguments) {
            auto* item = localFacts(facts, argument);
            if (item && item->ownership == OwnershipKind::Owned)
                addOperation(plan, function, entry, 0, argument, InternalOperationKind::Initialize, 0);
        }

        std::unordered_set<mir::LocalId> initializedStorage;
        for (const auto& block : function.blocks) {
            for (std::size_t i = 0; i < block.statements.size(); ++i) {
                const auto& statement = block.statements[i];
                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    const auto* declaration = function.local(statement.destination);
                    auto* item = localFacts(facts, statement.destination);
                    if (!declaration || !item || item->ownership != OwnershipKind::Owned) continue;
                    if (declaration->storageAddress) continue;
                    const bool copiesOwnedValue =
                        statement.sourceOpcode == ir::Opcode::Load ||
                        statement.sourceOpcode == ir::Opcode::GetMember ||
                        statement.sourceOpcode == ir::Opcode::GetIndex ||
                        statement.sourceOpcode == ir::Opcode::IteratorNext;
                    const auto kind = copiesOwnedValue
                        ? InternalOperationKind::Retain : InternalOperationKind::Initialize;
                    addOperation(plan, function, block.id, i + 1, statement.destination, kind, statement.sourceIndex + 1);
                }
                const bool writesStorage =
                    (statement.sourceOpcode == ir::Opcode::Store && statement.operands.size() >= 2) ||
                    ((statement.sourceOpcode == ir::Opcode::SetMember ||
                      statement.sourceOpcode == ir::Opcode::SetIndex) &&
                     !statement.operands.empty());
                if (writesStorage) {
                    const auto* destination = function.local(statement.operands[0]);
                    if (!destination || !destination->storageAddress ||
                        !initializedStorage.insert(destination->id).second) continue;
                    auto* item = localFacts(facts, destination->id);
                    if (item && item->ownership == OwnershipKind::Owned) {
                        addOperation(plan, function, block.id, i + 1, destination->id,
                                     InternalOperationKind::Initialize, statement.sourceIndex + 1);
                    }
                }
            }
        }
    }
}

void DestructionPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (f >= plan.analysis.functions.size() || function.external || function.blocks.empty()) continue;
        auto& facts = plan.analysis.functions[f];
        auto flow = mir::DataflowAnalysis::run(function);
        if (!flow.ok()) continue;
        std::unordered_map<mir::BlockId, std::unordered_set<mir::LocalId>> liveOut;
        for (const auto& blockFacts : flow.blocks)
            liveOut[blockFacts.block] = std::unordered_set<mir::LocalId>(
                blockFacts.liveOut.begin(), blockFacts.liveOut.end());

        for (const auto& block : function.blocks) {
            auto live = liveOut[block.id];
            if (block.terminator.condition) live.insert(block.terminator.condition);
            if (block.terminator.returnValue) live.insert(block.terminator.returnValue);
            for (auto argument : block.terminator.callArguments) live.insert(argument);
            const mir::LocalId transferred = block.terminator.kind == mir::TerminatorKind::Return
                ? block.terminator.returnValue : mir::InvalidLocal;

            for (std::size_t reverse = block.statements.size(); reverse > 0; --reverse) {
                const std::size_t index = reverse - 1;
                const auto& statement = block.statements[index];
                const auto liveAfter = live;

                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    live.erase(statement.destination);
                    auto* item = localFacts(facts, statement.destination);
                    const auto* declaration = function.local(statement.destination);
                    if (item && declaration && item->ownership == OwnershipKind::Owned &&
                        !declaration->storageAddress && !liveAfter.count(statement.destination) &&
                        statement.destination != transferred &&
                        std::find(function.arguments.begin(), function.arguments.end(),
                                  statement.destination) == function.arguments.end()) {
                        addOperation(plan, function, block.id, index + 1,
                                     statement.destination, InternalOperationKind::Release,
                                     statement.sourceIndex + 1);
                    }
                }

                for (auto operand : statement.operands) {
                    const bool wasLive = liveAfter.count(operand) != 0;
                    if (auto* item = localFacts(facts, operand)) {
                        const auto* declaration = function.local(operand);
                        if (item->ownership == OwnershipKind::Owned && declaration &&
                            !wasLive && operand != transferred) {
                            if (declaration->storageAddress) {
                                if (item->storage == StorageKind::Heap &&
                                    item->escape == EscapeKind::UnknownCall)
                                    addOperation(plan, function, block.id, index + 1,
                                                 operand, InternalOperationKind::Release,
                                                 statement.sourceIndex + 1);
                            } else if (std::find(function.arguments.begin(),
                                                function.arguments.end(), operand) ==
                                       function.arguments.end()) {
                                const bool movedIntoStorage =
                                    (statement.sourceOpcode == ir::Opcode::Store &&
                                     statement.operands.size() >= 2 &&
                                     statement.operands[1] == operand) ||
                                    statement.sourceOpcode == ir::Opcode::ArrayConstruct ||
                                    statement.sourceOpcode == ir::Opcode::EnumConstruct ||
                                    statement.sourceOpcode == ir::Opcode::TaskConstruct ||
                                    statement.sourceOpcode == ir::Opcode::SetMember ||
                                    statement.sourceOpcode == ir::Opcode::SetIndex;
                                if (!movedIntoStorage)
                                    addOperation(plan, function, block.id, index + 1,
                                                 operand, InternalOperationKind::Release,
                                                 statement.sourceIndex + 1);
                            }
                        }
                    }
                    live.insert(operand);
                }
            }

            if (block.terminator.kind == mir::TerminatorKind::Return) {
                for (auto argument : function.arguments) {
                    auto* item = localFacts(facts, argument);
                    if (item && item->ownership == OwnershipKind::Owned &&
                        argument != block.terminator.returnValue)
                        addOperation(plan, function, block.id, block.statements.size(),
                                     argument, InternalOperationKind::Release,
                                     sourceBlockEnd(block));
                }
            }
        }
    }
}

void LifetimeBoundaryPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (function.external || function.blocks.empty() ||
            f >= plan.analysis.functions.size()) continue;
        auto& facts = plan.analysis.functions[f];
        auto flow = mir::DataflowAnalysis::run(function);
        if (!flow.ok()) continue;
        std::unordered_map<mir::BlockId, std::unordered_set<mir::LocalId>> liveOut;
        for (const auto& blockFacts : flow.blocks)
            liveOut[blockFacts.block] = std::unordered_set<mir::LocalId>(
                blockFacts.liveOut.begin(), blockFacts.liveOut.end());

        for (auto argument : function.arguments) {
            auto* item = localFacts(facts, argument);
            if (item && (item->storage == StorageKind::Stack ||
                         item->storage == StorageKind::AsyncFrame))
                addOperation(plan, function, function.blocks.front().id, 0, argument,
                             InternalOperationKind::StorageLive, 0);
        }

        for (const auto& block : function.blocks) {
            std::unordered_set<mir::LocalId> seenDefinitions;
            for (std::size_t i = 0; i < block.statements.size(); ++i) {
                const auto& statement = block.statements[i];
                if (statement.kind != mir::StatementKind::Assign || !statement.destination ||
                    !seenDefinitions.insert(statement.destination).second) continue;
                auto* item = localFacts(facts, statement.destination);
                if (!item || (item->storage != StorageKind::Stack &&
                              item->storage != StorageKind::AsyncFrame)) continue;
                addOperation(plan, function, block.id, i, statement.destination,
                             InternalOperationKind::StorageLive, statement.sourceIndex);
            }

            auto live = liveOut[block.id];
            if (block.terminator.condition) live.insert(block.terminator.condition);
            if (block.terminator.returnValue) live.insert(block.terminator.returnValue);
            for (auto argument : block.terminator.callArguments) live.insert(argument);
            for (std::size_t reverse = block.statements.size(); reverse > 0; --reverse) {
                const std::size_t index = reverse - 1;
                const auto& statement = block.statements[index];
                const auto liveAfter = live;
                auto endStorage = [&](mir::LocalId local) {
                    auto* item = localFacts(facts, local);
                    if (!item || (item->storage != StorageKind::Stack &&
                                  item->storage != StorageKind::AsyncFrame)) return;
                    const auto* declaration = function.local(local);
                    if (declaration && declaration->storageAddress &&
                        item->needsDrop && item->storageInitialized &&
                        item->escape == EscapeKind::None)
                        addOperation(plan, function, block.id, index + 1, local,
                                     InternalOperationKind::Destroy, statement.sourceIndex + 1);
                    addOperation(plan, function, block.id, index + 1, local,
                                 InternalOperationKind::StorageDead, statement.sourceIndex + 1);
                };
                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    if (!liveAfter.count(statement.destination))
                        endStorage(statement.destination);
                    live.erase(statement.destination);
                }
                for (auto operand : statement.operands) {
                    if (!liveAfter.count(operand)) endStorage(operand);
                    live.insert(operand);
                }
            }
        }
    }
}

void StorageReleasePlanner::run(const mir::Module& module, Plan& plan) {
    std::unordered_map<std::string, std::unordered_map<mir::BlockId, std::size_t>> order;
    for (const auto& function : module.functions) {
        for (std::size_t i = 0; i < function.blocks.size(); ++i)
            order[function.name][function.blocks[i].id] = i;
    }
    auto priority = [](InternalOperationKind kind) {
        switch (kind) {
        case InternalOperationKind::StorageLive: return 0;
        case InternalOperationKind::Initialize: return 1;
        case InternalOperationKind::Retain: return 2;
        case InternalOperationKind::Release: return 3;
        case InternalOperationKind::Destroy: return 4;
        case InternalOperationKind::StorageDead: return 5;
        }
        return 6;
    };
    std::sort(plan.operations.begin(), plan.operations.end(),
        [&](const InternalOperation& left, const InternalOperation& right) {
            if (left.function != right.function) return left.function < right.function;
            const auto leftBlock = order[left.function][left.block];
            const auto rightBlock = order[right.function][right.block];
            if (leftBlock != rightBlock) return leftBlock < rightBlock;
            if (left.statementIndex != right.statementIndex)
                return left.statementIndex < right.statementIndex;
            if (priority(left.kind) != priority(right.kind))
                return priority(left.kind) < priority(right.kind);
            return left.local < right.local;
        });
    plan.operations.erase(std::unique(plan.operations.begin(), plan.operations.end(),
        [](const InternalOperation& left, const InternalOperation& right) {
            return left.function == right.function && left.block == right.block &&
                   left.statementIndex == right.statementIndex && left.local == right.local &&
                   left.kind == right.kind;
        }), plan.operations.end());
}


LoweringResult Lowering::apply(const mir::Module& mirModule, const Plan& plan,
                               ir::Module& irModule) {
    LoweringResult result;
    if (!plan.ok()) {
        result.diagnostics.push_back({"cannot lower an invalid CMM plan", {}});
        return result;
    }

    struct Insertion {
        std::size_t index;
        std::string runtimeName;
        ir::Instruction instruction;
    };
    struct HeapAllocation {
        std::string function;
        mir::BlockId block{mir::InvalidBlock};
        std::size_t sourceIndex{0};
        ir::ValueId result{ir::InvalidValue};
        std::size_t size{0};
        bool needsDrop{false};
        ir::Type type;
        ir::SymbolId storageSymbol{ir::InvalidSymbol};
    };
    std::unordered_map<std::string,
        std::unordered_map<mir::BlockId, std::vector<Insertion>>> insertions;
    std::vector<HeapAllocation> heapAllocations;
    std::unordered_set<std::string> requiredRuntimeFunctions;

    std::uint64_t nextValue = 1;
    auto observeValue = [&](ir::ValueId value) {
        if (value != ir::InvalidValue)
            nextValue = std::max(nextValue, static_cast<std::uint64_t>(value) + 1);
    };
    for (const auto& function : irModule.functions) {
        for (const auto& parameter : function.parameters) observeValue(parameter.value);
        for (const auto& capture : function.captures) observeValue(capture.value);
        for (const auto& block : function.blocks)
            for (const auto& instruction : block.instructions) observeValue(instruction.result);
    }
    auto appendRuntimeCall = [&](const std::string& functionName, mir::BlockId block,
                                 std::size_t index, const std::string& runtimeName,
                                 ir::ValueId value) {
        ir::Instruction call;
        call.opcode = ir::Opcode::Call;
        call.type = {ir::TypeKind::Void, "void"};
        call.operands = {value};
        call.text = runtimeName;
        insertions[functionName][block].push_back(
            {index, runtimeName, std::move(call)});
        requiredRuntimeFunctions.insert(runtimeName);
    };

    for (std::size_t functionIndex = 0;
         functionIndex < mirModule.functions.size(); ++functionIndex) {
        const auto& function = mirModule.functions[functionIndex];
        if (function.external || functionIndex >= plan.analysis.functions.size()) continue;
        const auto& facts = plan.analysis.functions[functionIndex];
        for (const auto& local : function.locals) {
            if (!local.storageAddress || !local.sourceValue ||
                static_cast<std::size_t>(local.id) > facts.locals.size()) continue;
            const auto& localFacts = facts.locals[static_cast<std::size_t>(local.id - 1)];
            if (localFacts.storage != StorageKind::Heap) continue;
            bool foundAllocation = false;
            for (const auto& block : function.blocks) {
                for (const auto& statement : block.statements) {
                    if (statement.kind != mir::StatementKind::Assign ||
                        statement.destination != local.id ||
                        statement.sourceOpcode != ir::Opcode::Allocate) continue;
                    if (statement.sourceIndex == static_cast<std::size_t>(-1)) {
                        result.diagnostics.push_back({
                            "heap allocation is missing its source IR position",
                            function.name, block.id, local.id
                        });
                        continue;
                    }
                    heapAllocations.push_back({
                        function.name, block.id, statement.sourceIndex,
                        local.sourceValue, localFacts.size, localFacts.needsDrop,
                        storageType(mirModule, local), local.symbol
                    });
                    foundAllocation = true;
                    requiredRuntimeFunctions.insert("__swan_allocate");
                    if (localFacts.needsDrop)
                        requiredRuntimeFunctions.insert("__swan_release");
                    break;
                }
                if (foundAllocation) break;
            }
            if (!foundAllocation && result.diagnostics.empty()) {
                result.diagnostics.push_back({
                    "heap-planned storage has no corresponding allocate instruction",
                    function.name, mir::InvalidBlock, local.id
                });
            }
        }
    }

    for (const auto& operation : plan.operations) {
        if (operation.kind == InternalOperationKind::Initialize ||
            operation.kind == InternalOperationKind::StorageLive ||
            operation.kind == InternalOperationKind::StorageDead) continue;

        auto function = std::find_if(mirModule.functions.begin(), mirModule.functions.end(),
            [&](const mir::Function& item) { return item.name == operation.function; });
        if (function == mirModule.functions.end()) {
            result.diagnostics.push_back({"CMM operation references an unknown MIR function",
                                          operation.function, operation.block, operation.local});
            continue;
        }
        const auto* local = function->local(operation.local);
        if (!local || local->sourceValue == ir::InvalidValue) {
            result.diagnostics.push_back({"CMM operation has no corresponding source IR value",
                                          operation.function, operation.block, operation.local});
            continue;
        }
        if (operation.sourceInstructionIndex == static_cast<std::size_t>(-1)) {
            result.diagnostics.push_back({"CMM operation is missing its original IR position",
                                          operation.function, operation.block, operation.local});
            continue;
        }

        if (operation.kind == InternalOperationKind::Retain ||
            operation.kind == InternalOperationKind::Release) {
            appendRuntimeCall(operation.function, operation.block,
                              operation.sourceInstructionIndex,
                              operation.kind == InternalOperationKind::Retain
                                  ? "__swan_retain" : "__swan_release",
                              local->sourceValue);
            continue;
        }

        const ir::Type type = storageType(mirModule, *local);
        std::unordered_set<std::string> dropStack;
        auto appendMemberDrop = [&](const ir::Type& aggregateType, ir::ValueId baseValue,
                                    auto&& self) -> void {
            if (!dropStack.insert(aggregateType.name).second) {
                result.diagnostics.push_back({
                    "recursive by-value aggregate destruction cannot be lowered",
                    operation.function, operation.block, operation.local
                });
                return;
            }
            auto declaration = std::find_if(mirModule.types.begin(), mirModule.types.end(),
                [&](const ir::TypeDeclaration& item) {
                    return item.name == aggregateType.name && item.kind == "struct";
                });
            if (declaration == mirModule.types.end()) {
                result.diagnostics.push_back({
                    "cannot generate destruction for an aggregate without a struct layout: " +
                        aggregateType.name,
                    operation.function, operation.block, operation.local
                });
                dropStack.erase(aggregateType.name);
                return;
            }
            for (const auto& member : declaration->members) {
                std::unordered_set<std::string> active;
                if (!typeNeedsDrop(mirModule, member.type, active)) continue;
                if (member.type.kind == ir::TypeKind::Enum) {
                    result.diagnostics.push_back({
                        "automatic destruction of enum payloads is not yet representable in IR",
                        operation.function, operation.block, operation.local
                    });
                    continue;
                }
                if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
                    result.diagnostics.push_back({"IR value identifier space exhausted during CMM destruction",
                                                  operation.function, operation.block, operation.local});
                    return;
                }
                const ir::ValueId memberValue = static_cast<ir::ValueId>(nextValue++);
                ir::Instruction getMember;
                getMember.opcode = ir::Opcode::GetMember;
                getMember.result = memberValue;
                getMember.type = member.type;
                getMember.operands = {baseValue};
                getMember.text = member.name;
                insertions[operation.function][operation.block].push_back(
                    {operation.sourceInstructionIndex, {}, std::move(getMember)});
                if (member.type.kind == ir::TypeKind::Aggregate) {
                    self(member.type, memberValue, self);
                    appendRuntimeCall(operation.function, operation.block,
                                      operation.sourceInstructionIndex,
                                      "__swan_release", memberValue);
                } else {
                    appendRuntimeCall(operation.function, operation.block,
                                      operation.sourceInstructionIndex,
                                      "__swan_release", memberValue);
                }
            }
            dropStack.erase(aggregateType.name);
        };

        ir::ValueId objectValue = local->sourceValue;
        // Allocate produces the address of a local slot. Other value-producing
        // instructions already produce the owned pointer/value and must not be
        // loaded a second time.
        if (local->storageAddress) {
            if (nextValue >= static_cast<std::uint64_t>(ir::InvalidValue)) {
                result.diagnostics.push_back({"IR value identifier space exhausted during CMM destruction",
                                              operation.function, operation.block, operation.local});
                continue;
            }
            objectValue = static_cast<ir::ValueId>(nextValue++);
            ir::Instruction load;
            load.opcode = ir::Opcode::Load;
            load.result = objectValue;
            load.type = type;
            load.operands = {local->sourceValue};
            load.text = local->name;
            load.symbol = local->symbol;
            insertions[operation.function][operation.block].push_back(
                {operation.sourceInstructionIndex, {}, std::move(load)});
        }

        if (type.kind == ir::TypeKind::String || type.kind == ir::TypeKind::Array ||
            type.kind == ir::TypeKind::Task || type.kind == ir::TypeKind::Iterator) {
            appendRuntimeCall(operation.function, operation.block,
                              operation.sourceInstructionIndex, "__swan_release", objectValue);
        } else if (type.kind == ir::TypeKind::Aggregate) {
            appendMemberDrop(type, objectValue, appendMemberDrop);
        } else if (type.kind == ir::TypeKind::Enum) {
            result.diagnostics.push_back({
                "automatic destruction of enum payloads is not yet representable in IR",
                operation.function, operation.block, operation.local
            });
        }
    }
    if (!result.diagnostics.empty()) return result;

    std::uint64_t nextSymbol = 1;
    auto observeSymbol = [&](ir::SymbolId symbol) {
        if (symbol != ir::InvalidSymbol)
            nextSymbol = std::max(nextSymbol, static_cast<std::uint64_t>(symbol) + 1);
    };
    for (const auto& symbol : irModule.symbols) observeSymbol(symbol.id);
    for (const auto& function : irModule.functions) observeSymbol(function.symbol);
    for (const auto& type : irModule.types) {
        observeSymbol(type.symbol);
        for (const auto& member : type.members) observeSymbol(member.symbol);
    }
    if (nextSymbol >= static_cast<std::uint64_t>(ir::InvalidSymbol)) {
        result.diagnostics.push_back({"semantic symbol identifier space exhausted while lowering CMM", {}});
        return result;
    }

    std::unordered_map<std::string, ir::SymbolId> runtimeSymbols;
    for (const auto& runtimeName : requiredRuntimeFunctions) {
        auto existing = std::find_if(irModule.functions.begin(), irModule.functions.end(),
            [&](const ir::Function& function) { return function.name == runtimeName; });
        const bool allocator = runtimeName == "__swan_allocate";
        const ir::Type expectedReturn = allocator
            ? ir::Type{ir::TypeKind::Pointer, "ptr"}
            : ir::Type{ir::TypeKind::Void, "void"};
        const ir::Type expectedParameter = allocator
            ? ir::Type{ir::TypeKind::Int, "i64"}
            : ir::Type{ir::TypeKind::Pointer, "ptr"};
        const std::size_t expectedParameterCount = allocator ? 2 : 1;
        if (existing != irModule.functions.end()) {
            if (!existing->external || !existing->blocks.empty() ||
                existing->returnType.kind != expectedReturn.kind ||
                existing->parameters.size() != expectedParameterCount ||
                existing->parameters.front().type.kind != expectedParameter.kind ||
                (allocator && existing->parameters[1].type.kind != ir::TypeKind::Pointer)) {
                result.diagnostics.push_back({"reserved CMM runtime symbol has an incompatible declaration: " +
                                              runtimeName, runtimeName});
                continue;
            }
            if (existing->symbol == ir::InvalidSymbol) {
                existing->symbol = static_cast<ir::SymbolId>(nextSymbol++);
            }
            runtimeSymbols.emplace(runtimeName, existing->symbol);
            continue;
        }
        if (nextSymbol >= static_cast<std::uint64_t>(ir::InvalidSymbol)) {
            result.diagnostics.push_back({"semantic symbol identifier space exhausted while declaring CMM runtime", {}});
            continue;
        }
        ir::Function runtime;
        runtime.symbol = static_cast<ir::SymbolId>(nextSymbol++);
        runtime.name = runtimeName;
        runtime.returnType = expectedReturn;
        runtime.external = true;
        runtime.parameters.push_back({
            1, ir::InvalidSymbol, allocator ? "size" : "object", expectedParameter
        });
        if (allocator) runtime.parameters.push_back(
            {2, ir::InvalidSymbol, "destroy", {ir::TypeKind::Pointer, "ptr"}}
        );
        runtimeSymbols.emplace(runtimeName, runtime.symbol);
        irModule.functions.push_back(std::move(runtime));
    }
    if (!result.diagnostics.empty()) return result;

    const auto allocatorSymbol = runtimeSymbols.find("__swan_allocate");
    if (!heapAllocations.empty() && allocatorSymbol == runtimeSymbols.end()) {
        result.diagnostics.push_back({"heap storage has no __swan_allocate runtime declaration", {}});
        return result;
    }
    std::unordered_map<std::string, ir::SymbolId> dropFunctionSymbols;
    auto createDropFunction = [&](const HeapAllocation& allocation) -> ir::SymbolId {
        const std::string key = allocation.type.name + ":" +
                                std::to_string(static_cast<int>(allocation.type.kind));
        auto cached = dropFunctionSymbols.find(key);
        if (cached != dropFunctionSymbols.end()) return cached->second;

        std::string suffix;
        for (unsigned char ch : allocation.type.name)
            suffix.push_back(std::isalnum(ch) ? static_cast<char>(ch) : '_');
        if (suffix.empty()) suffix = "opaque";
        const std::string name = "__swan_drop_" + suffix;
        auto existing = std::find_if(irModule.functions.begin(), irModule.functions.end(),
            [&](const ir::Function& item) { return item.name == name; });
        if (existing != irModule.functions.end()) {
            result.diagnostics.push_back({"reserved CMM drop symbol already exists: " + name,
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        if (nextSymbol >= static_cast<std::uint64_t>(ir::InvalidSymbol)) {
            result.diagnostics.push_back({"semantic symbol identifier space exhausted for CMM drop function",
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }

        ir::Function drop;
        drop.symbol = static_cast<ir::SymbolId>(nextSymbol++);
        drop.name = name;
        drop.returnType = {ir::TypeKind::Void, "void"};
        const ir::Type parameterType{ir::TypeKind::Pointer, "ptr"};
        drop.parameters.push_back({1, ir::InvalidSymbol, "storage", parameterType});
        ir::BasicBlock entry;
        entry.id = 1;
        entry.name = "entry";

        if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
            result.diagnostics.push_back({"IR value identifier space exhausted in CMM drop function",
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        const ir::ValueId storedValue = static_cast<ir::ValueId>(nextValue++);
        ir::Instruction loadStorage;
        loadStorage.opcode = ir::Opcode::Load;
        loadStorage.result = storedValue;
        loadStorage.type = allocation.type;
        loadStorage.operands = {1};
        loadStorage.text = "stored_value";
        entry.instructions.push_back(std::move(loadStorage));

        auto releaseSymbol = runtimeSymbols.find("__swan_release");
        if (releaseSymbol == runtimeSymbols.end()) {
            result.diagnostics.push_back({"CMM drop function requires __swan_release",
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        auto addRelease = [&](ir::ValueId value) {
            ir::Instruction call;
            call.opcode = ir::Opcode::Call;
            call.type = {ir::TypeKind::Void, "void"};
            call.operands = {value};
            call.text = "__swan_release";
            call.symbol = releaseSymbol->second;
            entry.instructions.push_back(std::move(call));
        };

        if (allocation.type.kind == ir::TypeKind::String ||
            allocation.type.kind == ir::TypeKind::Array ||
            allocation.type.kind == ir::TypeKind::Task ||
            allocation.type.kind == ir::TypeKind::Iterator) {
            if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
                result.diagnostics.push_back({"IR value identifier space exhausted in CMM drop function",
                                              allocation.function, allocation.block});
                return ir::InvalidSymbol;
            }
            addRelease(storedValue);
        } else if (allocation.type.kind == ir::TypeKind::Aggregate) {
            auto declaration = std::find_if(mirModule.types.begin(), mirModule.types.end(),
                [&](const ir::TypeDeclaration& item) {
                    return item.name == allocation.type.name && item.kind == "struct";
                });
            if (declaration == mirModule.types.end()) {
                result.diagnostics.push_back({
                    "cannot generate heap destructor without a struct layout: " +
                        allocation.type.name,
                    allocation.function, allocation.block
                });
                return ir::InvalidSymbol;
            }
            for (const auto& member : declaration->members) {
                std::unordered_set<std::string> active;
                if (!typeNeedsDrop(mirModule, member.type, active)) continue;
                if (member.type.kind == ir::TypeKind::Enum) {
                    result.diagnostics.push_back({
                        "automatic destruction of enum payloads is not yet representable in IR",
                        allocation.function, allocation.block
                    });
                    return ir::InvalidSymbol;
                }
                if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
                    result.diagnostics.push_back({"IR value identifier space exhausted in CMM drop function",
                                                  allocation.function, allocation.block});
                    return ir::InvalidSymbol;
                }
                const ir::ValueId value = static_cast<ir::ValueId>(nextValue++);
                ir::Instruction getMember;
                getMember.opcode = ir::Opcode::GetMember;
                getMember.result = value;
                getMember.type = member.type;
                getMember.operands = {storedValue};
                getMember.text = member.name;
                entry.instructions.push_back(std::move(getMember));
                addRelease(value);
            }
        } else {
            result.diagnostics.push_back({"unsupported CMM heap destructor type: " +
                                          allocation.type.name,
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        entry.terminator.kind = ir::Terminator::Kind::Return;
        drop.blocks.push_back(std::move(entry));
        const ir::SymbolId symbol = drop.symbol;
        irModule.functions.push_back(std::move(drop));
        dropFunctionSymbols.emplace(key, symbol);
        return symbol;
    };

    for (const auto& allocation : heapAllocations) {
        ir::SymbolId dropSymbol = ir::InvalidSymbol;
        if (allocation.needsDrop) {
            dropSymbol = createDropFunction(allocation);
            if (dropSymbol == ir::InvalidSymbol) continue;
        }
        auto function = std::find_if(irModule.functions.begin(), irModule.functions.end(),
            [&](const ir::Function& item) { return item.name == allocation.function; });
        if (function == irModule.functions.end()) {
            result.diagnostics.push_back({"heap allocation references an unknown IR function",
                                          allocation.function, allocation.block});
            continue;
        }
        auto block = std::find_if(function->blocks.begin(), function->blocks.end(),
            [&](const ir::BasicBlock& item) { return item.id == allocation.block; });
        if (block == function->blocks.end() ||
            allocation.sourceIndex >= block->instructions.size()) {
            result.diagnostics.push_back({"heap allocation source position is outside its IR block",
                                          allocation.function, allocation.block});
            continue;
        }
        auto& original = block->instructions[allocation.sourceIndex];
        if (original.opcode != ir::Opcode::Allocate || original.result != allocation.result) {
            result.diagnostics.push_back({"heap allocation no longer matches its source IR instruction",
                                          allocation.function, allocation.block});
            continue;
        }
        if (nextValue >= static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
            result.diagnostics.push_back({"IR value identifier space exhausted during heap allocation lowering",
                                          allocation.function, allocation.block});
            continue;
        }
        const ir::ValueId sizeValue = static_cast<ir::ValueId>(nextValue++);
        ir::Instruction sizeConstant;
        sizeConstant.opcode = ir::Opcode::Constant;
        sizeConstant.result = sizeValue;
        sizeConstant.type = {ir::TypeKind::Int, "i64"};
        sizeConstant.text = std::to_string(allocation.size);
        insertions[allocation.function][allocation.block].push_back(
            {allocation.sourceIndex, {}, std::move(sizeConstant)}
        );
        if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
            result.diagnostics.push_back({"IR value identifier space exhausted for CMM drop callback",
                                          allocation.function, allocation.block});
            continue;
        }
        const ir::ValueId dropValue = static_cast<ir::ValueId>(nextValue++);
        ir::Instruction dropReference;
        dropReference.result = dropValue;
        dropReference.type = {ir::TypeKind::Pointer, "ptr"};
        if (dropSymbol != ir::InvalidSymbol) {
            dropReference.opcode = ir::Opcode::FunctionReference;
            dropReference.symbol = dropSymbol;
            auto dropFunction = std::find_if(irModule.functions.begin(), irModule.functions.end(),
                [&](const ir::Function& item) { return item.symbol == dropSymbol; });
            if (dropFunction != irModule.functions.end()) dropReference.text = dropFunction->name;
        } else {
            dropReference.opcode = ir::Opcode::Constant;
            dropReference.type = {ir::TypeKind::Null, "null"};
            dropReference.text = "null";
        }
        insertions[allocation.function][allocation.block].push_back(
            {allocation.sourceIndex, {}, std::move(dropReference)}
        );
        original.opcode = ir::Opcode::Call;
        original.type = {ir::TypeKind::Pointer, "ptr"};
        original.operands = {sizeValue, dropValue};
        original.text = "__swan_allocate";
        original.symbol = allocatorSymbol->second;
        original.storageSymbol = allocation.storageSymbol;
    }
    if (!result.diagnostics.empty()) return result;

    for (auto& function : irModule.functions) {
        auto functionInsertions = insertions.find(function.name);
        if (functionInsertions == insertions.end()) continue;
        for (auto& block : function.blocks) {
            auto blockInsertions = functionInsertions->second.find(block.id);
            if (blockInsertions == functionInsertions->second.end()) continue;
            auto& pending = blockInsertions->second;
            std::stable_sort(pending.begin(), pending.end(),
                [](const Insertion& left, const Insertion& right) {
                    return left.index < right.index;
                });
            for (auto& insertion : pending) {
                if (insertion.index > block.instructions.size()) {
                    result.diagnostics.push_back({
                        "CMM runtime operation lies outside its source IR block",
                        function.name, block.id
                    });
                    continue;
                }
                if (insertion.runtimeName.empty()) continue;
                const auto symbol = runtimeSymbols.find(insertion.runtimeName);
                if (symbol == runtimeSymbols.end()) {
                    result.diagnostics.push_back({
                        "CMM runtime operation has no declared runtime symbol: " +
                            insertion.runtimeName,
                        function.name, block.id
                    });
                    continue;
                }
                insertion.instruction.symbol = symbol->second;
            }
            if (!result.diagnostics.empty()) continue;

            std::vector<ir::Instruction> lowered;
            lowered.reserve(block.instructions.size() + pending.size());
            std::size_t next = 0;
            for (std::size_t index = 0; index <= block.instructions.size(); ++index) {
                while (next < pending.size() && pending[next].index == index) {
                    lowered.push_back(std::move(pending[next].instruction));
                    ++next;
                }
                if (index < block.instructions.size())
                    lowered.push_back(std::move(block.instructions[index]));
            }
            block.instructions = std::move(lowered);
        }
    }
    if (!result.diagnostics.empty()) return result;

    const auto irErrors = ir::Verifier{}.verify(irModule);
    for (const auto& error : irErrors)
        result.diagnostics.push_back({error.message, {}, mir::InvalidBlock, mir::InvalidLocal});
    return result;
}

} // namespace basicc::cmm
