#include "argonc/cmm/CMM.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace argonc::cmm {
namespace {

LocalFacts* findFacts(FunctionFacts& function, mir::LocalId id) {
    if (!id || static_cast<std::size_t>(id) > function.locals.size()) return nullptr;
    return &function.locals[static_cast<std::size_t>(id - 1)];
}

const semantic::SymbolInfo* symbolInfo(const mir::Module& module, ir::SymbolId id) {
    // Semantic symbol IDs are dense and normally index the symbol table
    // directly. Keep a defensive fallback for externally constructed modules.
    if (static_cast<std::size_t>(id) < module.symbols.size() &&
        module.symbols[static_cast<std::size_t>(id)].id == id)
        return &module.symbols[static_cast<std::size_t>(id)];
    auto found = std::find_if(module.symbols.begin(), module.symbols.end(),
        [&](const semantic::SymbolInfo& symbol) { return symbol.id == id; });
    return found == module.symbols.end() ? nullptr : &*found;
}

ir::Type namedType(const mir::Module& module, const std::string& name) {
    for (const auto& declaration : module.types) {
        if (declaration.name == name) {
            return {declaration.kind == "enum" ? ir::TypeKind::Enum
                                                : ir::TypeKind::Aggregate, name};
        }
    }
    if (name == "void" || name == "Void") return {ir::TypeKind::Void, name};
    if (name == "bool" || name == "Bool" || name == "Boolean")
        return {ir::TypeKind::Bool, name};
    if (name == "int" || name == "Int" || name == "Integer" ||
        name == "i8" || name == "i16" || name == "i32" || name == "i64")
        return {ir::TypeKind::Int, name};
    if (name == "float" || name == "Float" || name == "Double" ||
        name == "f32" || name == "f64")
        return {ir::TypeKind::Float, name};
    if (name == "String" || name == "string" || name == "str" || name == "Str")
        return {ir::TypeKind::String, name};
    if (name == "null" || name == "Null") return {ir::TypeKind::Null, name};
    if (name.rfind("Array<", 0) == 0) return {ir::TypeKind::Array, name};
    if (name.rfind("Task<", 0) == 0) return {ir::TypeKind::Task, name};
    if (name.rfind("Iterator<", 0) == 0) return {ir::TypeKind::Iterator, name};
    return {ir::TypeKind::Unknown, name};
}

ir::Type resolvedType(const mir::Module& module, const mir::LocalDecl& local) {
    if (local.storageAddress) {
        const auto* info = symbolInfo(module, local.symbol);
        if (info && !info->declaredType.empty()) return namedType(module, info->declaredType);
    }
    if (local.type.kind != ir::TypeKind::Unknown) return {local.type.kind, local.type.name};
    const auto* info = symbolInfo(module, local.symbol);
    if (info && !info->declaredType.empty()) return namedType(module, info->declaredType);
    return {ir::TypeKind::Unknown, local.type.name};
}

bool requiresDrop(const mir::Module& module, const ir::Type& type,
                  std::unordered_set<std::string>& active) {
    switch (type.kind) {
    case ir::TypeKind::String:
    case ir::TypeKind::Array:
    case ir::TypeKind::Task:
    case ir::TypeKind::Iterator:
        return true;
    case ir::TypeKind::Aggregate:
        return true;
    case ir::TypeKind::Enum: {
        if (!active.insert(type.name).second) return true;
        auto found = std::find_if(module.types.begin(), module.types.end(),
            [&](const ir::TypeDeclaration& declaration) { return declaration.name == type.name; });
        bool result = false;
        if (found != module.types.end()) {
            for (const auto& member : found->members) {
                // Payload enums are heap-backed runtime objects even when every
                // payload field is trivial, so the enum value itself needs release.
                result = result || !member.payloadTypes.empty();
                for (const auto& payload : member.payloadTypes)
                    result = result || requiresDrop(module, payload, active);
            }
        }
        active.erase(type.name);
        return result;
    }
    default:
        return false;
    }
}

OwnershipKind ownershipOf(const mir::Module& module, const mir::LocalDecl& local) {
    if (local.originOpcode == ir::Opcode::TaskConstruct)
        return OwnershipKind::Owned;
    const ir::Type type = resolvedType(module, local);
    if (local.originOpcode == ir::Opcode::FunctionReference)
        return OwnershipKind::Trivial;
    // Pointer and array parameters borrow caller-owned storage by default.
    // EscapeAnalysis rejects returning, heap-storing, or passing these borrows
    // to unknown callees; direct self-recursion preserves the same borrow.
    if (local.argument && type.kind == ir::TypeKind::Pointer)
        return OwnershipKind::Borrowed;
    if (!local.argument && local.originOpcode == ir::Opcode::Constant &&
        type.kind == ir::TypeKind::String)
        return OwnershipKind::Borrowed;
    if (local.storageAddress) return OwnershipKind::Owned;
    switch (type.kind) {
    case ir::TypeKind::Bool:
    case ir::TypeKind::Int:
    case ir::TypeKind::Float:
    case ir::TypeKind::Null:
        return OwnershipKind::Trivial;
    case ir::TypeKind::Enum: {
        std::unordered_set<std::string> active;
        return requiresDrop(module, type, active) ? OwnershipKind::Owned
                                                 : OwnershipKind::Trivial;
    }
    case ir::TypeKind::Aggregate:
    case ir::TypeKind::String:
    case ir::TypeKind::Array:
    case ir::TypeKind::Task:
    case ir::TypeKind::Iterator:
        return OwnershipKind::Owned;
    case ir::TypeKind::Pointer:
        if (local.originOpcode == ir::Opcode::Constant ||
            local.originOpcode == ir::Opcode::FunctionReference)
            return OwnershipKind::Trivial;
        return OwnershipKind::Owned;
    case ir::TypeKind::Void:
        return OwnershipKind::Trivial;
    case ir::TypeKind::Unknown:
        return OwnershipKind::Unknown;
    }
    return OwnershipKind::Unknown;
}

std::vector<mir::BlockId> successors(const mir::BasicBlock& block) {
    std::vector<mir::BlockId> result;
    auto append = [&](mir::BlockId target) {
        if (target && std::find(result.begin(), result.end(), target) == result.end())
            result.push_back(target);
    };
    switch (block.terminator.kind) {
    case mir::TerminatorKind::Goto:
        append(block.terminator.target);
        break;
    case mir::TerminatorKind::Switch:
        append(block.terminator.target);
        append(block.terminator.otherwise);
        for (const auto& target : block.terminator.targets) append(target.target);
        break;
    case mir::TerminatorKind::Call:
        append(block.terminator.target);
        break;
    default:
        break;
    }
    return result;
}

std::unordered_set<mir::BlockId> reachableBlocks(const mir::Function& function) {
    const auto flow = mir::DataflowAnalysis::run(function);
    if (!flow.ok()) return {};
    return {flow.reachableBlocks.begin(), flow.reachableBlocks.end()};
}

void addDiagnostic(AnalysisResult& result, std::string message,
                   const mir::Function& function, mir::BlockId block = mir::InvalidBlock,
                   mir::LocalId local = mir::InvalidLocal) {
    result.diagnostics.push_back({std::move(message), function.name, block, local});
}

void promoteEscape(LocalFacts& facts, EscapeKind escape) {
    if (static_cast<int>(escape) > static_cast<int>(facts.escape)) facts.escape = escape;
}

struct Layout {
    std::size_t size{8};
    std::size_t alignment{8};
    bool valid{true};
};

Layout layoutType(const ir::Type& type) {
    switch (type.kind) {
    case ir::TypeKind::Void: return {0, 1, true};
    case ir::TypeKind::Bool: return {1, 1, true};
    case ir::TypeKind::Int:
    case ir::TypeKind::Float: return {8, 8, true};
    case ir::TypeKind::String:
    case ir::TypeKind::Array:
    case ir::TypeKind::Pointer:
    case ir::TypeKind::Iterator:
    case ir::TypeKind::Task:
    case ir::TypeKind::Null: return {8, 8, true};
    case ir::TypeKind::Unknown: return {8, 8, false};
    case ir::TypeKind::Aggregate: return {8, 8, true};
    case ir::TypeKind::Enum: return {4, 4, true};
    }
    return {8, 8, false};
}

} // namespace

void OwnershipAnalysis::run(const mir::Module& module, AnalysisResult& result) {
    result.functions.clear();
    result.functions.reserve(module.functions.size());
    for (const auto& function : module.functions) {
        FunctionFacts facts;
        facts.name = function.name;
        facts.locals.resize(function.locals.size());
        const auto reachable = reachableBlocks(function);
        for (const auto& local : function.locals) {
            auto& item = facts.locals[static_cast<std::size_t>(local.id - 1)];
            item.local = local.id;
            item.ownership = ownershipOf(module, local);
            std::unordered_set<std::string> active;
            item.needsDrop = local.originOpcode == ir::Opcode::TaskConstruct ||
                             requiresDrop(module, resolvedType(module, local), active);

            // A Load temporary used exclusively as the receiver of array
            // indexing is a borrow, not a new owner. Retaining it on every
            // GetIndex/SetIndex in a tight loop defeats LLVM's alias analysis
            // and adds a synchronized runtime call to every access.
            if (local.originOpcode == ir::Opcode::Load &&
                resolvedType(module, local).kind == ir::TypeKind::Array) {
                bool used = false;
                bool readOnlyBorrow = true;
                for (const auto& block : function.blocks) {
                    if (!reachable.count(block.id)) continue;
                    for (const auto& statement : block.statements) {
                        for (std::size_t operand = 0; operand < statement.operands.size(); ++operand) {
                            if (statement.operands[operand] != local.id) continue;
                            used = true;
                            const bool arrayReceiver =
                                operand == 0 &&
                                (statement.sourceOpcode == ir::Opcode::GetIndex ||
                                 statement.sourceOpcode == ir::Opcode::SetIndex);
                            if (!arrayReceiver) readOnlyBorrow = false;
                        }
                    }
                    if (block.terminator.returnValue == local.id ||
                        block.terminator.condition == local.id ||
                        std::find(block.terminator.callArguments.begin(),
                                  block.terminator.callArguments.end(), local.id) !=
                            block.terminator.callArguments.end())
                        readOnlyBorrow = false;
                }
                if (used && readOnlyBorrow) item.ownership = OwnershipKind::Borrowed;
            }
        }
        result.functions.push_back(std::move(facts));
    }
}

void LifetimeAnalysis::run(const mir::Module& module, AnalysisResult& result) {
    for (std::size_t f = 0; f < module.functions.size() && f < result.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = result.functions[f];
        if (function.external || function.blocks.empty()) continue;
        auto flow = mir::DataflowAnalysis::run(function);
        if (!flow.ok()) {
            for (const auto& diagnostic : flow.diagnostics)
                result.diagnostics.push_back({diagnostic.message, function.name,
                                              diagnostic.block, diagnostic.local});
            continue;
        }
        const std::unordered_set<mir::BlockId> reachable(
            flow.reachableBlocks.begin(), flow.reachableBlocks.end());
        // Dataflow results are emitted once per block. Index them once rather
        // than linearly rescanning the result vector for every CFG block.
        std::unordered_map<mir::BlockId, const mir::BlockDataflow*> factsByBlock;
        factsByBlock.reserve(flow.blocks.size());
        for (const auto& item : flow.blocks) factsByBlock.emplace(item.block, &item);

        for (const auto& block : function.blocks) {
            if (!reachable.count(block.id)) continue;
            std::unordered_set<mir::LocalId> live;
            const auto foundBlockFacts = factsByBlock.find(block.id);
            const mir::BlockDataflow* blockFacts =
                foundBlockFacts == factsByBlock.end() ? nullptr : foundBlockFacts->second;
            if (blockFacts) {
                live.insert(blockFacts->liveOut.begin(), blockFacts->liveOut.end());
                live.insert(blockFacts->liveIn.begin(), blockFacts->liveIn.end());
            }
            if (block.terminator.condition) live.insert(block.terminator.condition);
            if (block.terminator.returnValue) live.insert(block.terminator.returnValue);
            for (auto value : block.terminator.callArguments) live.insert(value);
            for (const auto& statement : block.statements) {
                if (statement.destination) live.insert(statement.destination);
                live.insert(statement.operands.begin(), statement.operands.end());
            }
            for (auto local : live) {
                if (auto* item = findFacts(facts, local)) item->liveBlocks.push_back(block.id);
            }

            if (!function.isAsync) continue;
            std::unordered_set<mir::LocalId> liveAfter;
            if (blockFacts)
                liveAfter.insert(blockFacts->liveOut.begin(), blockFacts->liveOut.end());
            for (auto it = block.statements.rbegin(); it != block.statements.rend(); ++it) {
                if (it->sourceOpcode == ir::Opcode::TaskGet) {
                    for (auto local : liveAfter) {
                        if (auto* item = findFacts(facts, local)) item->liveAcrossSuspend = true;
                    }
                }
                if (it->kind == mir::StatementKind::Assign && it->destination)
                    liveAfter.erase(it->destination);
                liveAfter.insert(it->operands.begin(), it->operands.end());
            }
        }
        for (auto& local : facts.locals) {
            std::sort(local.liveBlocks.begin(), local.liveBlocks.end());
            local.liveBlocks.erase(std::unique(local.liveBlocks.begin(), local.liveBlocks.end()),
                                   local.liveBlocks.end());
        }

    }
}

void BorrowAnalysis::run(const mir::Module& module, AnalysisResult& result) {
    for (std::size_t f = 0; f < result.functions.size() && f < module.functions.size(); ++f) {
        const auto& sourceFunction = module.functions[f];
        const auto reachable = reachableBlocks(sourceFunction);
        std::unordered_set<ir::SymbolId> borrowedArrayParameterSymbols;
        for (auto argument : sourceFunction.arguments) {
            const auto* declaration = sourceFunction.local(argument);
            auto* facts = findFacts(result.functions[f], argument);
            if (declaration && facts &&
                resolvedType(module, *declaration).kind == ir::TypeKind::Array &&
                facts->escape == EscapeKind::None) {
                facts->ownership = OwnershipKind::Borrowed;
                if (declaration->symbol != ir::InvalidSymbol)
                    borrowedArrayParameterSymbols.insert(declaration->symbol);
            }
        }
        for (auto& local : result.functions[f].locals) {
            const auto* declaration = sourceFunction.local(local.local);
            if (declaration && declaration->storageAddress &&
                resolvedType(module, *declaration).kind == ir::TypeKind::Array &&
                declaration->symbol != ir::InvalidSymbol &&
                borrowedArrayParameterSymbols.count(declaration->symbol)) {
                // The parameter's local storage slot contains a borrowed pointer.
                // Do not run the array destructor when that stack slot goes dead.
                local.ownership = OwnershipKind::Borrowed;
                local.needsDrop = false;
            }
            if (declaration && declaration->originOpcode == ir::Opcode::Load &&
                resolvedType(module, *declaration).kind == ir::TypeKind::Array &&
                declaration->symbol != ir::InvalidSymbol &&
                borrowedArrayParameterSymbols.count(declaration->symbol))
                local.ownership = OwnershipKind::Borrowed;
            const bool staticStringLiteral = declaration &&
                declaration->originOpcode == ir::Opcode::Constant &&
                declaration->type.kind == ir::TypeKind::String;
            local.borrowedEscape = local.ownership == OwnershipKind::Borrowed &&
                                   local.escape != EscapeKind::None &&
                                   !staticStringLiteral;
            if (declaration && declaration->argument &&
                resolvedType(module, *declaration).kind == ir::TypeKind::Array &&
                local.escape == EscapeKind::None) {
                // Only proven nonescaping array parameters become borrows.
                // Escaping parameters remain owned and receive normal lifetime ops.
                local.ownership = OwnershipKind::Borrowed;
            }
            if (declaration && declaration->argument &&
                resolvedType(module, *declaration).kind == ir::TypeKind::Pointer) {
                // Independently classify pointer-parameter escape sites here.
                // This keeps borrow safety fail-closed even when an upstream
                // MIR producer omits a dataflow fact for a newly introduced
                // memory opcode.
                EscapeKind pointerEscape = local.escape;
                auto promotePointerEscape = [&](EscapeKind candidate) {
                    if (pointerEscape == EscapeKind::None ||
                        (pointerEscape == EscapeKind::UnknownCall &&
                         candidate != EscapeKind::UnknownCall))
                        pointerEscape = candidate;
                };
                for (const auto& block : sourceFunction.blocks) {
                    if (!reachable.count(block.id)) continue;
                    if (block.terminator.kind == mir::TerminatorKind::Return &&
                        block.terminator.returnValue == local.local)
                        promotePointerEscape(EscapeKind::Return);
                    for (const auto& statement : block.statements) {
                        const auto containsArgument = [&](std::size_t operand) {
                            return operand < statement.operands.size() &&
                                   statement.operands[operand] == local.local;
                        };
                        switch (statement.sourceOpcode) {
                        case ir::Opcode::Store:
                            if (statement.operands.size() >= 2 &&
                                containsArgument(1)) {
                                const auto* destination =
                                    sourceFunction.local(statement.operands[0]);
                                if (!destination || !destination->storageAddress)
                                    promotePointerEscape(EscapeKind::HeapStore);
                            }
                            break;
                        case ir::Opcode::SetMember:
                        case ir::Opcode::SetIndex:
                            if (!statement.operands.empty() &&
                                containsArgument(statement.operands.size() - 1))
                                promotePointerEscape(EscapeKind::HeapStore);
                            break;
                        case ir::Opcode::ArrayConstruct:
                        case ir::Opcode::EnumConstruct:
                            if (std::find(statement.operands.begin(),
                                          statement.operands.end(), local.local) !=
                                statement.operands.end())
                                promotePointerEscape(EscapeKind::HeapStore);
                            break;
                        case ir::Opcode::TaskConstruct:
                            if (std::find(statement.operands.begin(),
                                          statement.operands.end(), local.local) !=
                                statement.operands.end())
                                promotePointerEscape(EscapeKind::UnknownCall);
                            break;
                        case ir::Opcode::Call:
                        case ir::Opcode::IndirectCall: {
                            const std::size_t first =
                                statement.sourceOpcode == ir::Opcode::IndirectCall ? 1 : 0;
                            for (std::size_t operand = first;
                                 operand < statement.operands.size(); ++operand) {
                                if (!containsArgument(operand)) continue;
                                bool knownNonEscaping = false;
                                if (statement.sourceOpcode == ir::Opcode::Call) {
                                    knownNonEscaping = std::any_of(
                                        module.functions.begin(), module.functions.end(),
                                        [&](const mir::Function& callee) {
                                            return !callee.external && !callee.isAsync &&
                                                (callee.name == statement.operation ||
                                                 (statement.symbol != ir::InvalidSymbol &&
                                                  callee.symbol == statement.symbol));
                                        });
                                }
                                if (!knownNonEscaping)
                                    promotePointerEscape(EscapeKind::UnknownCall);
                            }
                            break;
                        }
                        default:
                            break;
                        }
                    }
                    if (block.terminator.kind == mir::TerminatorKind::Call &&
                        std::find(block.terminator.callArguments.begin(),
                                  block.terminator.callArguments.end(), local.local) !=
                            block.terminator.callArguments.end())
                        promotePointerEscape(EscapeKind::UnknownCall);
                }
                if (pointerEscape != EscapeKind::None) {
                    local.escape = pointerEscape;
                    local.borrowedEscape = true;
                    std::string reason;
                    switch (pointerEscape) {
                    case EscapeKind::Return: reason = "returned"; break;
                    case EscapeKind::HeapStore: reason = "stored into escaping storage"; break;
                    case EscapeKind::UnknownCall: reason = "passed to an unknown callee"; break;
                    case EscapeKind::None: break;
                    }
                    addDiagnostic(result,
                        "borrowed value escapes its proven lifetime (" + reason + ")",
                        sourceFunction, mir::InvalidBlock, local.local);
                }
            }
        }
    }
}

void EscapeAnalysis::run(const mir::Module& module, AnalysisResult& result) {
    for (std::size_t f = 0; f < module.functions.size() && f < result.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = result.functions[f];
        const auto reachable = reachableBlocks(function);
        std::unordered_set<mir::LocalId> arrayArgumentIds;
        std::unordered_set<ir::SymbolId> arrayArgumentSymbols;
        for (auto argument : function.arguments) {
            const auto* declaration = function.local(argument);
            if (!declaration || resolvedType(module, *declaration).kind != ir::TypeKind::Array)
                continue;
            arrayArgumentIds.insert(argument);
            if (declaration->symbol != ir::InvalidSymbol)
                arrayArgumentSymbols.insert(declaration->symbol);
        }
        auto isBorrowedArrayArgument = [&](mir::LocalId value) {
            if (arrayArgumentIds.count(value)) return true;
            const auto* declaration = function.local(value);
            return declaration && resolvedType(module, *declaration).kind == ir::TypeKind::Array &&
                   declaration->symbol != ir::InvalidSymbol &&
                   arrayArgumentSymbols.count(declaration->symbol) != 0;
        };
        for (const auto& block : function.blocks) {
            if (!reachable.count(block.id)) continue;
            if (block.terminator.kind == mir::TerminatorKind::Return &&
                block.terminator.returnValue) {
                if (auto* item = findFacts(facts, block.terminator.returnValue))
                    promoteEscape(*item, EscapeKind::Return);
            }
            for (const auto& statement : block.statements) {
                auto escapeValue = [&](std::size_t index, EscapeKind escape) {
                    if (index < statement.operands.size()) {
                        if (auto* item = findFacts(facts, statement.operands[index]))
                            promoteEscape(*item, escape);
                    }
                };
                switch (statement.sourceOpcode) {
                case ir::Opcode::Store: {
                    if (statement.operands.size() >= 2) {
                        const auto* destination = function.local(statement.operands[0]);
                        if (!destination || !destination->storageAddress)
                            escapeValue(1, EscapeKind::HeapStore);
                    }
                    break;
                }
                case ir::Opcode::SetMember:
                case ir::Opcode::SetIndex:
                    if (!statement.operands.empty())
                        escapeValue(statement.operands.size() - 1, EscapeKind::HeapStore);
                    break;
                case ir::Opcode::ArrayConstruct:
                case ir::Opcode::EnumConstruct:
                    for (std::size_t i = 0; i < statement.operands.size(); ++i)
                        escapeValue(i, EscapeKind::HeapStore);
                    break;
                case ir::Opcode::TaskConstruct:
                    for (std::size_t i = 0; i < statement.operands.size(); ++i)
                        escapeValue(i, EscapeKind::UnknownCall);
                    break;
                case ir::Opcode::Call:
                case ir::Opcode::IndirectCall: {
                    bool selfRecursive = !function.isAsync &&
                        statement.operation == function.name;
                    if (!selfRecursive && !function.isAsync &&
                        statement.sourceOpcode == ir::Opcode::IndirectCall &&
                        !statement.operands.empty()) {
                        const auto* callee = function.local(statement.operands.front());
                        selfRecursive = callee &&
                            callee->originOpcode == ir::Opcode::FunctionReference &&
                            callee->symbol == function.symbol;
                    }
                    const std::size_t firstArgument =
                        statement.sourceOpcode == ir::Opcode::IndirectCall ? 1 : 0;
                    const mir::Function* directCallee = nullptr;
                    if (statement.sourceOpcode == ir::Opcode::Call &&
                        statement.symbol != ir::InvalidSymbol) {
                        for (const auto& candidate : module.functions) {
                            if (candidate.symbol != statement.symbol) continue;
                            if (directCallee) {
                                directCallee = nullptr;
                                break;
                            }
                            directCallee = &candidate;
                        }
                    } else if (statement.sourceOpcode == ir::Opcode::Call &&
                               !statement.operation.empty()) {
                        for (const auto& candidate : module.functions) {
                            if (candidate.name != statement.operation) continue;
                            if (directCallee) {
                                directCallee = nullptr;
                                break;
                            }
                            directCallee = &candidate;
                        }
                    } else if (statement.sourceOpcode == ir::Opcode::IndirectCall &&
                               !statement.operands.empty()) {
                        const auto* calleeLocal = function.local(statement.operands.front());
                        if (calleeLocal &&
                            calleeLocal->originOpcode == ir::Opcode::FunctionReference &&
                            calleeLocal->symbol != ir::InvalidSymbol) {
                            for (const auto& candidate : module.functions) {
                                if (candidate.symbol != calleeLocal->symbol) continue;
                                if (directCallee) {
                                    directCallee = nullptr;
                                    break;
                                }
                                directCallee = &candidate;
                            }
                        }
                    }
                    for (std::size_t i = firstArgument; i < statement.operands.size(); ++i) {
                        const std::size_t argumentIndex = i - firstArgument;
                        const auto* calleeParameter =
                            directCallee && argumentIndex < directCallee->arguments.size()
                                ? directCallee->local(directCallee->arguments[argumentIndex])
                                : nullptr;
                        const auto* argumentDeclaration = function.local(statement.operands[i]);
                        const bool nonEscapingArrayBuiltin =
                            statement.operation == "len" && argumentDeclaration &&
                            resolvedType(module, *argumentDeclaration).kind == ir::TypeKind::Array;
                        const ir::TypeKind parameterKind = calleeParameter
                            ? resolvedType(module, *calleeParameter).kind
                            : ir::TypeKind::Unknown;
                        const bool knownBorrowedParameter =
                            directCallee && !directCallee->external && !directCallee->isAsync &&
                            calleeParameter &&
                            (parameterKind == ir::TypeKind::Array ||
                             parameterKind == ir::TypeKind::Pointer);
                        const bool borrowedArrayArgument =
                            isBorrowedArrayArgument(statement.operands[i]);
                        const bool stableArrayStorage =
                            argumentDeclaration &&
                            (argumentDeclaration->argument ||
                             argumentDeclaration->symbol != ir::InvalidSymbol);
                        if ((knownBorrowedParameter && stableArrayStorage) ||
                            nonEscapingArrayBuiltin ||
                            (selfRecursive && borrowedArrayArgument))
                            continue;
                        escapeValue(i, EscapeKind::UnknownCall);
                    }
                    break;
                }
                default:
                    break;
                }
            }
            if (block.terminator.kind == mir::TerminatorKind::Call) {
                const bool selfRecursive = !function.isAsync &&
                    block.terminator.callee == function.name;
                const mir::Function* directCallee = nullptr;
                for (const auto& candidate : module.functions) {
                    if (candidate.name != block.terminator.callee) continue;
                    if (directCallee) {
                        directCallee = nullptr;
                        break;
                    }
                    directCallee = &candidate;
                }
                for (std::size_t i = 0; i < block.terminator.callArguments.size(); ++i) {
                    const auto argument = block.terminator.callArguments[i];
                    const auto* calleeParameter =
                        directCallee && i < directCallee->arguments.size()
                            ? directCallee->local(directCallee->arguments[i])
                            : nullptr;
                    const ir::TypeKind parameterKind = calleeParameter
                        ? resolvedType(module, *calleeParameter).kind
                        : ir::TypeKind::Unknown;
                    const bool knownBorrowedParameter =
                        directCallee && !directCallee->external && !directCallee->isAsync &&
                        calleeParameter &&
                        (parameterKind == ir::TypeKind::Array ||
                         parameterKind == ir::TypeKind::Pointer);
                    const auto* argumentDeclaration = function.local(argument);
                    const bool borrowedArrayArgument = isBorrowedArrayArgument(argument);
                    const bool stableArrayStorage =
                        argumentDeclaration &&
                        (argumentDeclaration->argument ||
                         argumentDeclaration->symbol != ir::InvalidSymbol);
                    if ((knownBorrowedParameter && stableArrayStorage) ||
                        (selfRecursive && borrowedArrayArgument)) continue;
                    if (auto* item = findFacts(facts, argument))
                        promoteEscape(*item, EscapeKind::UnknownCall);
                }
            }
        }
        bool propagated = true;
        while (propagated) {
            propagated = false;
            for (const auto& block : function.blocks) {
                if (!reachable.count(block.id)) continue;
                for (const auto& statement : block.statements) {
                    if (statement.sourceOpcode == ir::Opcode::Store &&
                        statement.operands.size() >= 2) {
                        const auto* destination = function.local(statement.operands[0]);
                        if (destination && destination->storageAddress) {
                            auto* destinationFacts = findFacts(facts, destination->id);
                            auto* valueFacts = findFacts(facts, statement.operands[1]);
                            if (destinationFacts && valueFacts &&
                                destinationFacts->escape != EscapeKind::None) {
                                const auto previous = valueFacts->escape;
                                promoteEscape(*valueFacts, destinationFacts->escape);
                                propagated = propagated || previous != valueFacts->escape;
                            }
                        }
                    }
                    if (statement.sourceOpcode == ir::Opcode::Load &&
                        statement.destination && !statement.operands.empty()) {
                        auto* loadedFacts = findFacts(facts, statement.destination);
                        if (!loadedFacts || loadedFacts->escape == EscapeKind::None) continue;
                        const mir::LocalId sourceStorage = statement.operands.front();
                        for (const auto& ownerBlock : function.blocks) {
                            if (!reachable.count(ownerBlock.id)) continue;
                            for (const auto& store : ownerBlock.statements) {
                                if (store.sourceOpcode != ir::Opcode::Store ||
                                    store.operands.size() < 2 ||
                                    store.operands.front() != sourceStorage) continue;
                                auto* storedFacts = findFacts(facts, store.operands[1]);
                                if (!storedFacts) continue;
                                const auto previous = storedFacts->escape;
                                promoteEscape(*storedFacts, loadedFacts->escape);
                                propagated = propagated || previous != storedFacts->escape;
                            }
                        }
                    }
                }
            }
        }
    }

    // Propagate array and pointer parameter escapes across known direct and
    // function-reference calls. If a callee lets a borrowed parameter escape,
    // promote the caller argument and iterate to a call-graph fixed point.
    bool callEscapeChanged = true;
    while (callEscapeChanged) {
        callEscapeChanged = false;
        for (std::size_t callerIndex = 0;
             callerIndex < module.functions.size() && callerIndex < result.functions.size();
             ++callerIndex) {
            const auto& caller = module.functions[callerIndex];
            auto& callerFacts = result.functions[callerIndex];
            const auto callerReachable = reachableBlocks(caller);
            auto propagateArrayArgument = [&](const mir::Function* callee,
                                              const std::vector<mir::LocalId>& arguments) {
                if (!callee || callee->external || callee->isAsync) return;
                std::size_t calleeIndex = module.functions.size();
                for (std::size_t candidateIndex = 0;
                     candidateIndex < module.functions.size(); ++candidateIndex) {
                    if (&module.functions[candidateIndex] == callee) {
                        calleeIndex = candidateIndex;
                        break;
                    }
                }
                if (calleeIndex >= result.functions.size()) return;
                const std::size_t count = std::min(arguments.size(), callee->arguments.size());
                for (std::size_t i = 0; i < count; ++i) {
                    const auto* parameter = callee->local(callee->arguments[i]);
                    if (!parameter) continue;
                    const ir::TypeKind parameterKind =
                        resolvedType(module, *parameter).kind;
                    if (parameterKind != ir::TypeKind::Array &&
                        parameterKind != ir::TypeKind::Pointer) continue;
                    const auto* parameterFacts =
                        findFacts(result.functions[calleeIndex], callee->arguments[i]);
                    if (!parameterFacts ||
                        parameterFacts->escape == EscapeKind::None) continue;
                    const auto argument = arguments[i];
                    auto promoteCaller = [&](mir::LocalId local) {
                        auto* item = findFacts(callerFacts, local);
                        if (!item) return;
                        const auto previous = item->escape;
                        promoteEscape(*item, parameterFacts->escape);
                        callEscapeChanged = callEscapeChanged || previous != item->escape;
                    };
                    promoteCaller(argument);
                    const auto* declaration = caller.local(argument);
                    if (declaration && declaration->symbol != ir::InvalidSymbol) {
                        for (const auto& callerLocalFacts : callerFacts.locals) {
                            const auto* callerLocal = caller.local(callerLocalFacts.local);
                            if (callerLocal && callerLocal->symbol == declaration->symbol)
                                promoteCaller(callerLocalFacts.local);
                        }
                    }
                }
            };
            auto findUniqueCalleeByName = [&](const std::string& name) -> const mir::Function* {
                const mir::Function* callee = nullptr;
                for (const auto& candidate : module.functions) {
                    if (candidate.name != name) continue;
                    if (callee) return nullptr;
                    callee = &candidate;
                }
                return callee;
            };
            auto findUniqueCalleeBySymbol = [&](ir::SymbolId symbol) -> const mir::Function* {
                if (symbol == ir::InvalidSymbol) return nullptr;
                const mir::Function* callee = nullptr;
                for (const auto& candidate : module.functions) {
                    if (candidate.symbol != symbol) continue;
                    if (callee) return nullptr;
                    callee = &candidate;
                }
                return callee;
            };
            auto findCalleeBySymbol = [&](ir::SymbolId symbol) -> const mir::Function* {
                if (symbol == ir::InvalidSymbol) return nullptr;
                const mir::Function* callee = nullptr;
                for (const auto& candidate : module.functions) {
                    if (candidate.symbol != symbol) continue;
                    if (callee) return nullptr;
                    callee = &candidate;
                }
                return callee;
            };
            for (const auto& block : caller.blocks) {
                if (!callerReachable.count(block.id)) continue;
                for (const auto& statement : block.statements) {
                    if (statement.sourceOpcode == ir::Opcode::Call) {
                        const auto* callee = statement.symbol != ir::InvalidSymbol
                            ? findUniqueCalleeBySymbol(statement.symbol)
                            : findUniqueCalleeByName(statement.operation);
                        propagateArrayArgument(callee, statement.operands);
                    } else if (statement.sourceOpcode == ir::Opcode::IndirectCall &&
                               !statement.operands.empty()) {
                        const auto* calleeLocal = caller.local(statement.operands.front());
                        const auto* callee = calleeLocal &&
                            calleeLocal->originOpcode == ir::Opcode::FunctionReference
                                ? findCalleeBySymbol(calleeLocal->symbol) : nullptr;
                        std::vector<mir::LocalId> arguments(
                            statement.operands.begin() + 1, statement.operands.end());
                        propagateArrayArgument(callee, arguments);
                    }
                }
                if (block.terminator.kind == mir::TerminatorKind::Call)
                    propagateArrayArgument(findUniqueCalleeByName(block.terminator.callee),
                                           block.terminator.callArguments);
            }
        }
    }
}

void InitializationAnalysis::run(const mir::Module& module, AnalysisResult& result) {
    for (std::size_t f = 0; f < module.functions.size() && f < result.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = result.functions[f];
        if (function.external || function.blocks.empty()) continue;
        auto flow = mir::DataflowAnalysis::run(function);
        if (!flow.ok()) continue;
        std::unordered_set<mir::BlockId> reachable(flow.reachableBlocks.begin(),
                                                   flow.reachableBlocks.end());
        std::unordered_map<mir::BlockId, std::vector<mir::BlockId>> predecessors;
        for (const auto& block : function.blocks) {
            if (!reachable.count(block.id)) continue;
            for (auto target : successors(block))
                if (reachable.count(target)) predecessors[target].push_back(block.id);
        }

        using Set = std::unordered_set<mir::LocalId>;
        Set allLocals;
        for (const auto& local : function.locals) allLocals.insert(local.id);
        Set arguments(function.arguments.begin(), function.arguments.end());
        std::unordered_map<mir::BlockId, Set> initializedIn, initializedOut;
        for (auto block : reachable) {
            initializedIn[block] = block == function.blocks.front().id ? arguments : allLocals;
            initializedOut[block] = allLocals;
        }

        auto transfer = [&](const mir::BasicBlock& block, Set state) {
            for (const auto& statement : block.statements) {
                if (statement.kind == mir::StatementKind::Assign && statement.destination)
                    state.insert(statement.destination);
                else if ((statement.kind == mir::StatementKind::StorageLive ||
                          statement.kind == mir::StatementKind::StorageDead ||
                          statement.kind == mir::StatementKind::Deinit) && statement.destination)
                    state.erase(statement.destination);
            }
            if (block.terminator.kind == mir::TerminatorKind::Call &&
                block.terminator.callDestination)
                state.insert(block.terminator.callDestination);
            return state;
        };

        bool changed = true;
        while (changed) {
            changed = false;
            for (const auto& block : function.blocks) {
                if (!reachable.count(block.id)) continue;
                Set nextIn;
                if (block.id == function.blocks.front().id) {
                    nextIn = arguments;
                } else {
                    auto pred = predecessors.find(block.id);
                    if (pred != predecessors.end() && !pred->second.empty()) {
                        nextIn = initializedOut[pred->second.front()];
                        for (std::size_t i = 1; i < pred->second.size(); ++i) {
                            const auto& incoming = initializedOut[pred->second[i]];
                            for (auto it = nextIn.begin(); it != nextIn.end();) {
                                if (!incoming.count(*it)) it = nextIn.erase(it);
                                else ++it;
                            }
                        }
                    }
                }
                Set nextOut = transfer(block, nextIn);
                if (nextIn != initializedIn[block.id] || nextOut != initializedOut[block.id]) {
                    initializedIn[block.id] = std::move(nextIn);
                    initializedOut[block.id] = std::move(nextOut);
                    changed = true;
                }
            }
        }

        for (auto& local : facts.locals) local.definitelyInitialized = true;
        auto checkUse = [&](mir::LocalId local, const Set& state, mir::BlockId block) {
            if (!local || state.count(local)) return;
            if (auto* item = findFacts(facts, local)) item->definitelyInitialized = false;
            addDiagnostic(result, "local may be used before initialization", function, block, local);
        };
        for (const auto& block : function.blocks) {
            if (!reachable.count(block.id)) continue;
            Set state = initializedIn[block.id];
            for (const auto& statement : block.statements) {
                for (auto operand : statement.operands) checkUse(operand, state, block.id);
                if (statement.kind == mir::StatementKind::Assign && statement.destination)
                    state.insert(statement.destination);
                else if ((statement.kind == mir::StatementKind::StorageLive ||
                          statement.kind == mir::StatementKind::StorageDead ||
                          statement.kind == mir::StatementKind::Deinit) && statement.destination)
                    state.erase(statement.destination);
            }
            checkUse(block.terminator.condition, state, block.id);
            checkUse(block.terminator.returnValue, state, block.id);
            for (auto argument : block.terminator.callArguments)
                checkUse(argument, state, block.id);
        }

        Set storageLocals;
        for (const auto& local : function.locals)
            if (local.storageAddress) storageLocals.insert(local.id);
        std::unordered_map<mir::BlockId, Set> storageIn, storageOut;
        for (auto block : reachable) {
            storageIn[block] = block == function.blocks.front().id ? Set{} : storageLocals;
            storageOut[block] = storageLocals;
        }
        auto storageTransfer = [&](const mir::BasicBlock& block, Set state) {
            for (const auto& statement : block.statements) {
                if (statement.sourceOpcode == ir::Opcode::Store &&
                    !statement.operands.empty() && storageLocals.count(statement.operands[0]))
                    state.insert(statement.operands[0]);
                if ((statement.kind == mir::StatementKind::StorageLive ||
                     statement.kind == mir::StatementKind::StorageDead ||
                     statement.kind == mir::StatementKind::Deinit) &&
                    statement.destination && storageLocals.count(statement.destination))
                    state.erase(statement.destination);
            }
            return state;
        };
        changed = true;
        while (changed) {
            changed = false;
            for (const auto& block : function.blocks) {
                if (!reachable.count(block.id)) continue;
                Set nextIn;
                if (block.id != function.blocks.front().id) {
                    auto pred = predecessors.find(block.id);
                    if (pred != predecessors.end() && !pred->second.empty()) {
                        nextIn = storageOut[pred->second.front()];
                        for (std::size_t i = 1; i < pred->second.size(); ++i) {
                            const auto& incoming = storageOut[pred->second[i]];
                            for (auto it = nextIn.begin(); it != nextIn.end();) {
                                if (!incoming.count(*it)) it = nextIn.erase(it);
                                else ++it;
                            }
                        }
                    }
                }
                Set nextOut = storageTransfer(block, nextIn);
                if (nextIn != storageIn[block.id] || nextOut != storageOut[block.id]) {
                    storageIn[block.id] = std::move(nextIn);
                    storageOut[block.id] = std::move(nextOut);
                    changed = true;
                }
            }
        }

        for (auto& local : facts.locals) {
            if (local.local) local.storageInitialized = false;
        }
        bool hasReturn = false;
        for (const auto& block : function.blocks) {
            if (!reachable.count(block.id) ||
                block.terminator.kind != mir::TerminatorKind::Return) continue;
            hasReturn = true;
            for (auto local : storageLocals) {
                if (storageOut[block.id].count(local)) {
                    if (auto* item = findFacts(facts, local)) item->storageInitialized = true;
                }
            }
        }
        if (hasReturn) {
            for (auto local : storageLocals) {
                auto* item = findFacts(facts, local);
                if (!item) continue;
                bool initializedOnEveryReturn = true;
                for (const auto& block : function.blocks) {
                    if (reachable.count(block.id) &&
                        block.terminator.kind == mir::TerminatorKind::Return &&
                        !storageOut[block.id].count(local))
                        initializedOnEveryReturn = false;
                }
                item->storageInitialized = initializedOnEveryReturn;
            }
        }

        for (const auto& block : function.blocks) {
            if (!reachable.count(block.id)) continue;
            Set state = storageIn[block.id];
            for (const auto& statement : block.statements) {
                if (statement.sourceOpcode == ir::Opcode::Load &&
                    !statement.operands.empty() &&
                    storageLocals.count(statement.operands[0]) &&
                    !state.count(statement.operands[0]))
                    addDiagnostic(result, "read of allocated storage before initialization",
                                  function, block.id, statement.operands[0]);
                if (statement.sourceOpcode == ir::Opcode::Store &&
                    !statement.operands.empty() && storageLocals.count(statement.operands[0]))
                    state.insert(statement.operands[0]);
                if ((statement.kind == mir::StatementKind::StorageLive ||
                     statement.kind == mir::StatementKind::StorageDead ||
                     statement.kind == mir::StatementKind::Deinit) &&
                    statement.destination && storageLocals.count(statement.destination))
                    state.erase(statement.destination);
            }
        }
    }
}

void AggregateLayout::run(const mir::Module& module, AnalysisResult& result) {
    for (std::size_t f = 0; f < module.functions.size() && f < result.functions.size(); ++f) {
        const auto& function = module.functions[f];
        auto& facts = result.functions[f];
        for (const auto& local : function.locals) {
            auto* item = findFacts(facts, local.id);
            if (!item) continue;
            const ir::Type type = local.originOpcode == ir::Opcode::TaskConstruct
                ? ir::Type{ir::TypeKind::Task, "Task<" + local.type.name + ">"}
                : resolvedType(module, local);
            const Layout layout = layoutType(type);
            item->size = layout.size;
            item->alignment = std::max<std::size_t>(1, layout.alignment);
            if (!layout.valid && type.kind == ir::TypeKind::Aggregate)
                addDiagnostic(result, "aggregate has an invalid or recursively-sized by-value layout",
                              function, mir::InvalidBlock, local.id);
        }
    }
}

} // namespace argonc::cmm
