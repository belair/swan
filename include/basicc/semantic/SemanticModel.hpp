#pragma once

#include "basicc/Token.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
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

struct SymbolInfo {
    SymbolId id{0};
    SymbolKind kind{SymbolKind::Variable};
    std::string name;
    std::string declaredType;
    std::string returnType;
    std::size_t arity{0};
    SourceLocation declaration{};
    bool isExtern{false};
};

// Immutable-by-convention semantic facts consumed by later compiler phases.
// AST pointers are non-owning and are valid while the corresponding Program
// remains alive. The model owns no AST nodes.
struct SemanticModel {
    std::vector<SymbolInfo> symbols;
    std::unordered_map<const ast::Expr*, SymbolId> resolvedReferences;
    std::unordered_map<const ast::Stmt*, SymbolId> declarations;
    std::unordered_map<const ast::Stmt*, std::vector<SymbolId>> functionParameters;
    std::unordered_map<const ast::Stmt*, std::vector<SymbolId>> aggregateMembers;

    const SymbolInfo* find(SymbolId id) const noexcept {
        return id < symbols.size() && symbols[id].id == id ? &symbols[id] : nullptr;
    }
};

} // namespace basicc::semantic
