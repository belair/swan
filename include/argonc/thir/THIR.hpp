#pragma once

#include "argonc/hir/HIR.hpp"
#include "argonc/semantic/SemanticModel.hpp"
#include "argonc/pipeline/Stage.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace argonc::thir {

enum class TypeCategory {
    Void, Boolean, Integer, Floating, String, Array, Tuple, Function,
    Aggregate, Enum, Pointer, Task, Iterator, Null, Never, Unknown
};

struct Type {
    std::string spelling;
    TypeCategory category{TypeCategory::Unknown};
};

struct TypedNode {
    hir::NodeId id{hir::InvalidNode};
    Type type;
    semantic::SymbolId symbol{0};
    bool hasType{false};
    bool hasSymbol{false};
    bool isMutable{false};
    bool isConstant{false};
    std::vector<semantic::SymbolId> parameters;
    std::vector<Type> parameterTypes;
    std::vector<std::pair<std::string, std::string>> genericTypeArguments;
    std::string constantValue;
    bool hasConstantValue{false};
    bool hasConstantBranch{false};
    bool constantBranchTaken{false};
    bool hasConstantLoopCondition{false};
    bool constantLoopCondition{false};
    bool hasIdentityReplacement{false};
    bool negateIdentityReplacement{false};
    hir::NodeId identityReplacement{hir::InvalidNode};
};

struct Module {
    hir::Module source;
    std::vector<TypedNode> nodes;
    hir::NodeId root{hir::InvalidNode};

    const TypedNode* get(hir::NodeId id) const noexcept;
};

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct LoweringResult {
    Module module;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Lowering {
public:
    static LoweringResult run(
        const ast::Program& program,
        const semantic::SemanticModel& semantics
    );
    static pipeline::StageResult run();
};

class Verifier {
public:
    static std::vector<Diagnostic> verify(
        const Module& module,
        const semantic::SemanticModel& semantics
    );
    static pipeline::StageResult run();
};

struct OptimizationStatistics {
    std::size_t nodesVisited{0};
    std::size_t integerConstantsDiscovered{0};
    std::size_t booleanConstantsDiscovered{0};
    std::size_t floatingConstantsDiscovered{0};
    std::size_t stringConstantsDiscovered{0};
    std::size_t stringBindingsPropagated{0};
    std::size_t immutableBindingsPropagated{0};
    std::size_t unaryExpressionsFolded{0};
    std::size_t binaryExpressionsFolded{0};
    std::size_t floatingExpressionsFolded{0};
    std::size_t stringExpressionsFolded{0};
    std::size_t stringComparisonsFolded{0};
    std::size_t constantBranchesIdentified{0};
    std::size_t constantLoopsEliminated{0};
    std::size_t identityRewrites{0};
    std::size_t passesExecuted{0};
};

struct OptimizationResult {
    OptimizationStatistics statistics;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Optimizer {
public:
    static OptimizationResult run(Module& module, bool verifyInput = true);
    // Apply typed constant/branch facts to the still-owned AST before IR
    // generation. The one-to-one HIR/THIR traversal order is validated first.
    static std::vector<Diagnostic> applyToAST(ast::Program& program,
                                              const Module& module);
};


struct GenericSpecialization {
    hir::NodeId callSite{hir::InvalidNode};
    semantic::SymbolId genericFunction{0};
    std::vector<std::pair<std::string, std::string>> typeArguments;
};

struct MonomorphizationPlan {
    std::vector<GenericSpecialization> callSites;
    std::size_t uniqueSpecializations{0};
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Monomorphizer {
public:
    // Collect and validate generic instantiations from typed call-site facts.
    // Body cloning remains in the legacy IR specializer until THIR owns
    // executable function bodies and symbol-table mutation.
    static MonomorphizationPlan collect(const Module& module);
};
} // namespace argonc::thir
