#pragma once

#include "basicc/parser/AST.hpp"
#include "basicc/pipeline/Stage.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace basicc::hir {
using NodeId = std::uint32_t;
constexpr NodeId InvalidNode = 0;

enum class NodeKind {
    Program, Variable, ExpressionStatement, If, Guard, While, Loop, Block,
    For, Function, Return, Import, Export, Type, Struct, Enum, Field, Variant,
    Match, MatchArm, Namespace, Trait, Impl, Try, Catch,
    Identifier, Integer, Float, String, Boolean, Null, Array, Tuple, Unary,
    Binary, Assignment, Call, Member, Index, Group, Lambda
};

struct Node {
    NodeId id{InvalidNode};
    NodeKind kind{NodeKind::Program};
    SourceLocation location{};
    std::string name;
    std::string value;
    std::string annotation;
    std::string operatorSymbol;
    std::vector<std::string> modifiers;
    std::vector<std::string> parameters;
    std::vector<NodeId> children;
    std::vector<NodeId> alternative;
    bool flag{false};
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
} // namespace basicc::hir
