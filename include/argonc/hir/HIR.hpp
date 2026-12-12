#pragma once

#include "argonc/parser/AST.hpp"
#include "argonc/pipeline/Stage.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace argonc::hir {
using NodeId = std::uint32_t;
constexpr NodeId InvalidNode = 0;

enum class NodeKind {
    Program, Variable, ExpressionStatement, If, Guard, While, Loop, Block,
    For, Function, Return, Import, Export, Type, Struct, Enum, Field, Variant,
    Match, MatchArm, Namespace, Trait, Impl, Try, Catch,
    Identifier, Integer, Float, String, Boolean, Null, Array, Tuple, Unary,
    Binary, Assignment, Call, Member, Index, Group, Lambda
};

struct GenericParameter {
    std::string name;
    std::vector<std::string> constraints;
};

struct Node {
    NodeId id{InvalidNode};
    NodeKind kind{NodeKind::Program};
    SourceLocation location{};
    std::string name;
    std::string value;
    std::string annotation;
    std::string operatorSymbol;
    std::string bindingKind;
    std::string visibility;
    std::vector<std::string> modifiers;
    std::vector<std::string> parameters;
    std::vector<std::string> typeArguments;
    std::vector<GenericParameter> genericParameters;

    // Owning edges. Every node is reachable through exactly one of these lists.
    std::vector<NodeId> children;
    std::vector<NodeId> alternative;

    // Typed, non-owning aliases into children/alternative. InvalidNode denotes
    // an absent optional component; parameterDefaults preserves parameter order.
    NodeId left{InvalidNode};
    NodeId right{InvalidNode};
    NodeId expression{InvalidNode};
    NodeId condition{InvalidNode};
    NodeId pattern{InvalidNode};
    std::vector<NodeId> arguments;
    std::vector<NodeId> body;
    std::vector<NodeId> parameterDefaults;

    bool flag{false};
    bool isExtern{false};
    bool isThread{false};
    bool isOperator{false};
};

struct Module {
    std::vector<Node> nodes;
    NodeId root{InvalidNode};
    const Node* get(NodeId id) const noexcept;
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
    static LoweringResult run(const ast::Program& program);
    static pipeline::StageResult run();
};

class Verifier {
public:
    static std::vector<Diagnostic> verify(const Module& module);
    static pipeline::StageResult run();
};

struct OptimizationStatistics {
    std::size_t passesExecuted{0};
    std::size_t groupExpressionsEliminated{0};
    std::size_t integerExpressionsFolded{0};
    std::size_t constantBranchesFolded{0};
    std::size_t constantLoopsEliminated{0};
    std::size_t booleanExpressionsFolded{0};
    std::size_t integerComparisonsFolded{0};
};

struct OptimizationResult {
    OptimizationStatistics statistics;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Optimizer {
public:
    static OptimizationResult run(Module& module, bool verifyInput = true);
};
} // namespace argonc::hir
