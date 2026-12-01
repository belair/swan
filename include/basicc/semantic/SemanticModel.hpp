#pragma once

#include "basicc/Token.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace basicc::ast {
struct Expr;
struct Stmt;
}

namespace basicc::semantic {

// Stable IDs are assigned in declaration order and remain valid for the
// lifetime of the AnalysisResult. Basic IR lowering should use these IDs
// rather than re-resolving source-level names.
using SymbolId = std::uint32_t;

enum class SemanticVisibility { Default, Public, Internal, Protected, Private };

enum class SymbolKind {
    Variable,
    Function,
    Type,
    Module,
    Parameter,
    LoopVariable,
    Builtin,
    Field,
    Variant
};

struct GenericParameterInfo {
    std::string name;
    std::vector<std::string> constraints;
};

struct SymbolInfo {
    SymbolId id{0};
    SymbolKind kind{SymbolKind::Variable};
    std::string name;
    std::string declaredType;
    std::string returnType;
    std::size_t arity{0};
    std::size_t minArity{0};
    SourceLocation declaration{};
    bool isExtern{false};
    bool isAsync{false};
    bool isThread{false};
    bool isMutable{false};
    bool isConstant{false};
    SemanticVisibility visibility{SemanticVisibility::Default};
    std::vector<std::string> parameterTypes;
    std::vector<std::string> genericParameters;
    std::vector<GenericParameterInfo> genericParameterDetails;
};

struct GenericInstantiationInfo {
    SymbolId genericFunction{0};
    std::unordered_map<std::string, std::string> typeArguments;
};

struct AggregateInfo {
    SymbolId symbol{0};
    bool isEnum{false};
    bool hasPayload{false};
    // Preserves source declaration order for positional value construction.
    std::vector<SymbolId> membersInDeclarationOrder;
    std::unordered_map<std::string, SymbolId> members;
};

// Immutable-by-convention semantic facts consumed by later compiler phases.
// AST pointers are non-owning and are valid while the corresponding Program
// remains alive. The model owns no AST nodes.
struct TraitMethodInfo {
    std::string name;
    std::size_t arity{0};
    std::vector<std::string> parameterTypes;
    std::string returnType;
};

struct TraitDeclarationInfo {
    std::string name;
    std::vector<TraitMethodInfo> methods;
};

struct TraitImplementationInfo {
    std::string traitName;
    std::string typeName;
    std::vector<TraitMethodInfo> methods;
};

struct SemanticModel {
    std::vector<SymbolInfo> symbols;
    std::unordered_map<const ast::Expr*, SymbolId> resolvedReferences;
    std::unordered_map<const ast::Expr*, std::string> expressionTypes;
    std::unordered_map<const ast::Stmt*, SymbolId> declarations;
    // Identifier leaves in destructuring patterns resolve to individual symbols.
    std::unordered_map<const ast::Expr*, SymbolId> patternBindings;
    std::unordered_map<const ast::Expr*, SymbolId> operatorResolutions;
    std::unordered_map<std::string, std::vector<SymbolId>> operatorOverloads;
    std::unordered_map<const ast::Stmt*, std::vector<SymbolId>> functionParameters;
    std::unordered_map<const ast::Stmt*, std::vector<SymbolId>> aggregateMembers;
    std::unordered_map<SymbolId, AggregateInfo> aggregates;
    std::unordered_map<std::string, TraitDeclarationInfo> traits;
    std::vector<TraitImplementationInfo> traitImplementations;
    // Per-call substitutions consumed by the monomorphization stage.
    std::unordered_map<const ast::Expr*, GenericInstantiationInfo> genericInstantiations;
    std::unordered_map<std::string, SymbolId> typeSymbols;
    std::unordered_map<SymbolId, SymbolId> functionValues;
    std::vector<SymbolId> exports;
    std::unordered_set<const ast::Stmt*> exhaustiveMatches;

    const std::string* typeOf(const ast::Expr& expression) const noexcept {
        const auto found = expressionTypes.find(&expression);
        return found == expressionTypes.end() ? nullptr : &found->second;
    }

    const SymbolInfo* find(SymbolId id) const noexcept {
        return id < symbols.size() && symbols[id].id == id ? &symbols[id] : nullptr;
    }

    const SymbolInfo* resolve(const ast::Expr& expression) const noexcept {
        const auto found = resolvedReferences.find(&expression);
        return found == resolvedReferences.end() ? nullptr : find(found->second);
    }

    const SymbolInfo* declaredBy(const ast::Stmt& statement) const noexcept {
        const auto found = declarations.find(&statement);
        return found == declarations.end() ? nullptr : find(found->second);
    }

    const std::vector<SymbolId>* parametersOf(const ast::Stmt& function) const noexcept {
        const auto found = functionParameters.find(&function);
        return found == functionParameters.end() ? nullptr : &found->second;
    }

    const std::vector<SymbolId>* membersOf(const ast::Stmt& aggregate) const noexcept {
        const auto found = aggregateMembers.find(&aggregate);
        return found == aggregateMembers.end() ? nullptr : &found->second;
    }
};

} // namespace basicc::semantic