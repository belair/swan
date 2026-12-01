#include "basicc/hir/HIR.hpp"
#include "basicc/pipeline/Stages.hpp"

#include <unordered_set>

namespace basicc::hir {
const Node* Module::get(NodeId id) const noexcept {
    if (id == InvalidNode || id > nodes.size()) return nullptr;
    return &nodes[id - 1];
}

namespace {
NodeKind expressionKind(ast::Expr::Kind kind) {
    switch (kind) {
    case ast::Expr::Kind::Identifier: return NodeKind::Identifier;
    case ast::Expr::Kind::Integer: return NodeKind::Integer;
    case ast::Expr::Kind::Float: return NodeKind::Float;
    case ast::Expr::Kind::String: return NodeKind::String;
    case ast::Expr::Kind::Boolean: return NodeKind::Boolean;
    case ast::Expr::Kind::Null: return NodeKind::Null;
    case ast::Expr::Kind::Array: return NodeKind::Array;
    case ast::Expr::Kind::Tuple: return NodeKind::Tuple;
    case ast::Expr::Kind::Unary: return NodeKind::Unary;
    case ast::Expr::Kind::Binary: return NodeKind::Binary;
    case ast::Expr::Kind::Assignment: return NodeKind::Assignment;
    case ast::Expr::Kind::Call: return NodeKind::Call;
    case ast::Expr::Kind::Member: return NodeKind::Member;
    case ast::Expr::Kind::Index: return NodeKind::Index;
    case ast::Expr::Kind::Group: return NodeKind::Group;
    case ast::Expr::Kind::Lambda: return NodeKind::Lambda;
    }
    return NodeKind::Null;
}
NodeKind statementKind(ast::Stmt::Kind kind) {
    switch (kind) {
    case ast::Stmt::Kind::Variable: return NodeKind::Variable;
    case ast::Stmt::Kind::Expression: return NodeKind::ExpressionStatement;
    case ast::Stmt::Kind::If: return NodeKind::If;
    case ast::Stmt::Kind::Guard: return NodeKind::Guard;
    case ast::Stmt::Kind::While: return NodeKind::While;
    case ast::Stmt::Kind::Loop: return NodeKind::Loop;
    case ast::Stmt::Kind::Block: return NodeKind::Block;
    case ast::Stmt::Kind::For: return NodeKind::For;
    case ast::Stmt::Kind::Function: return NodeKind::Function;
    case ast::Stmt::Kind::Return: return NodeKind::Return;
    case ast::Stmt::Kind::Import: return NodeKind::Import;
    case ast::Stmt::Kind::Export: return NodeKind::Export;
    case ast::Stmt::Kind::Type: return NodeKind::Type;
    case ast::Stmt::Kind::Struct: return NodeKind::Struct;
    case ast::Stmt::Kind::Enum: return NodeKind::Enum;
    case ast::Stmt::Kind::Field: return NodeKind::Field;
    case ast::Stmt::Kind::Variant: return NodeKind::Variant;
    case ast::Stmt::Kind::Match: return NodeKind::Match;
    case ast::Stmt::Kind::MatchArm: return NodeKind::MatchArm;
    case ast::Stmt::Kind::Namespace: return NodeKind::Namespace;
    case ast::Stmt::Kind::Trait: return NodeKind::Trait;
    case ast::Stmt::Kind::Impl: return NodeKind::Impl;
    case ast::Stmt::Kind::Try: return NodeKind::Try;
    case ast::Stmt::Kind::Catch: return NodeKind::Catch;
    }
    return NodeKind::Block;
}

class Builder {
public:
    LoweringResult result;
    NodeId add(Node node) {
        if (result.module.nodes.size() >= UINT32_MAX - 1) {
            result.diagnostics.push_back({"HIR node limit exceeded", node.location});
            return InvalidNode;
        }
        node.id = static_cast<NodeId>(result.module.nodes.size() + 1);
        result.module.nodes.push_back(std::move(node));
        return result.module.nodes.back().id;
    }
    NodeId expr(const ast::Expr* source) {
        if (!source) return InvalidNode;
        Node node;
        node.kind = expressionKind(source->kind);
        node.location = source->location;
        node.value = source->value;
        node.flag = source->isOptionalAccess;
        node.parameters = source->parameters;
        const NodeId id = add(std::move(node));
        std::vector<NodeId> children;
        if (source->left) children.push_back(expr(source->left.get()));
        if (source->right) children.push_back(expr(source->right.get()));
        for (const auto& arg : source->arguments) children.push_back(expr(arg.get()));
        result.module.nodes[id - 1].children = std::move(children);
        return id;
    }
    NodeId stmt(const ast::Stmt* source) {
        if (!source) return InvalidNode;
        Node node;
        node.kind = statementKind(source->kind);
        node.location = source->location;
        node.name = source->name;
        node.annotation = source->annotation;
        node.operatorSymbol = source->operatorSymbol;
        node.modifiers = source->modifiers;
        node.parameters = source->parameters;
        node.flag = source->isAsync;
        const NodeId id = add(std::move(node));
        std::vector<NodeId> children;
        std::vector<NodeId> alternative;
        if (source->expression) children.push_back(expr(source->expression.get()));
        if (source->condition) children.push_back(expr(source->condition.get()));
        if (source->pattern) children.push_back(expr(source->pattern.get()));
        for (const auto& child : source->body) children.push_back(stmt(child.get()));
        for (const auto& child : source->alternative) alternative.push_back(stmt(child.get()));
        result.module.nodes[id - 1].children = std::move(children);
        result.module.nodes[id - 1].alternative = std::move(alternative);
        return id;
    }
};
} // namespace

LoweringResult Lowering::run(const ast::Program& program) {
    Builder builder;
    Node root;
    root.kind = NodeKind::Program;
    builder.result.module.root = builder.add(std::move(root));
    for (const auto& statement : program.statements) {
        const NodeId child = builder.stmt(statement.get());
        if (child) builder.result.module.nodes[0].children.push_back(child);
    }
    if (builder.result.diagnostics.empty()) {
        auto errors = Verifier::verify(builder.result.module);
        builder.result.diagnostics.insert(builder.result.diagnostics.end(), errors.begin(), errors.end());
    }
    return std::move(builder.result);
}

std::vector<Diagnostic> Verifier::verify(const Module& module) {
    std::vector<Diagnostic> errors;
    if (module.root == InvalidNode || !module.get(module.root)) {
        errors.push_back({"HIR module has no valid root node", {}});
        return errors;
    }
    if (module.get(module.root)->kind != NodeKind::Program)
        errors.push_back({"HIR root must be a Program node", module.get(module.root)->location});
    std::unordered_set<NodeId> reachable;
    std::vector<NodeId> work{module.root};
    while (!work.empty()) {
        const NodeId id = work.back(); work.pop_back();
        const Node* node = module.get(id);
        if (!node) {
            errors.push_back({"HIR contains an invalid child node reference", {}});
            continue;
        }
        if (!reachable.insert(id).second) {
            errors.push_back({"HIR node is referenced more than once or contains a cycle", node->location});
            continue;
        }
        if (node->id != id)
            errors.push_back({"HIR node ID does not match its arena position", node->location});
        for (NodeId child : node->children) work.push_back(child);
        for (NodeId child : node->alternative) work.push_back(child);
    }
    if (reachable.size() != module.nodes.size())
        errors.push_back({"HIR contains unreachable nodes", {}});
    return errors;
}
} // namespace basicc::hir

namespace basicc::hir {
pipeline::StageResult Lowering::run() { return pipeline::scaffolded("HIR lowering requires an AST input"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("HIR verifier requires a HIR module input"); }
}
