#include "basicc/hir/HIR.hpp"
#include "basicc/pipeline/Stages.hpp"

#include <algorithm>
#include <limits>
#include <unordered_set>
#include <utility>

namespace basicc::hir {
const Node* Module::get(NodeId id) const noexcept {
    if (id == InvalidNode || static_cast<std::size_t>(id) > nodes.size()) return nullptr;
    return &nodes[static_cast<std::size_t>(id) - 1];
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
const char* bindingName(ast::Stmt::BindingKind kind) {
    switch (kind) {
    case ast::Stmt::BindingKind::Let: return "let";
    case ast::Stmt::BindingKind::Var: return "var";
    case ast::Stmt::BindingKind::Const: return "const";
    }
    return "let";
}
const char* visibilityName(ast::Stmt::Visibility visibility) {
    switch (visibility) {
    case ast::Stmt::Visibility::Public: return "public";
    case ast::Stmt::Visibility::Internal: return "internal";
    case ast::Stmt::Visibility::Protected: return "protected";
    case ast::Stmt::Visibility::Private: return "private";
    case ast::Stmt::Visibility::Default: return "default";
    }
    return "default";
}

class Builder {
public:
    LoweringResult result;

    NodeId add(Node node) {
        if (result.module.nodes.size() >=
            static_cast<std::size_t>(std::numeric_limits<NodeId>::max() - 1)) {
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
        node.typeArguments = source->typeArguments;
        const NodeId id = add(std::move(node));
        if (!id) return InvalidNode;

        const NodeId left = expr(source->left.get());
        const NodeId right = expr(source->right.get());
        std::vector<NodeId> arguments;
        std::vector<NodeId> body;
        for (const auto& argument : source->arguments)
            arguments.push_back(expr(argument.get()));
        for (const auto& statement : source->body)
            body.push_back(stmt(statement.get()));

        Node& target = result.module.nodes[static_cast<std::size_t>(id) - 1];
        target.left = left;
        target.right = right;
        target.arguments = std::move(arguments);
        target.body = std::move(body);
        if (left) target.children.push_back(left);
        if (right) target.children.push_back(right);
        for (NodeId child : target.arguments) if (child) target.children.push_back(child);
        for (NodeId child : target.body) if (child) target.children.push_back(child);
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
        node.genericParameters.reserve(source->genericParameters.size());
        for (const auto& parameter : source->genericParameters)
            node.genericParameters.push_back({parameter.name, parameter.constraints});
        node.flag = source->isAsync;
        node.isExtern = source->isExtern;
        node.isThread = source->isThread;
        node.isOperator = source->isOperator;
        node.bindingKind = bindingName(source->bindingKind);
        node.visibility = visibilityName(source->visibility);
        const NodeId id = add(std::move(node));
        if (!id) return InvalidNode;

        const NodeId expression = expr(source->expression.get());
        const NodeId condition = expr(source->condition.get());
        const NodeId pattern = expr(source->pattern.get());
        std::vector<NodeId> body;
        std::vector<NodeId> alternative;
        std::vector<NodeId> defaults;
        for (const auto& child : source->body) body.push_back(stmt(child.get()));
        for (const auto& child : source->alternative) alternative.push_back(stmt(child.get()));
        for (const auto& value : source->parameterDefaults) defaults.push_back(expr(value.get()));

        Node& target = result.module.nodes[static_cast<std::size_t>(id) - 1];
        target.expression = expression;
        target.condition = condition;
        target.pattern = pattern;
        target.body = body;
        target.parameterDefaults = std::move(defaults);
        if (expression) target.children.push_back(expression);
        if (condition) target.children.push_back(condition);
        if (pattern) target.children.push_back(pattern);
        for (NodeId child : body) if (child) target.children.push_back(child);
        for (NodeId child : target.parameterDefaults)
            if (child) target.children.push_back(child);
        target.alternative = std::move(alternative);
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
    const Node* root = module.get(module.root);
    if (root->kind != NodeKind::Program)
        errors.push_back({"HIR root must be a Program node", root->location});

    std::unordered_set<NodeId> reachable;
    std::vector<NodeId> work{module.root};
    while (!work.empty()) {
        const NodeId id = work.back();
        work.pop_back();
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

        auto validateAlias = [&](NodeId alias, const char* label) {
            if (alias == InvalidNode) return;
            if (!module.get(alias)) {
                errors.push_back({std::string("HIR ") + label + " references an invalid node", node->location});
                return;
            }
            if (std::find(node->children.begin(), node->children.end(), alias) == node->children.end() &&
                std::find(node->alternative.begin(), node->alternative.end(), alias) == node->alternative.end())
                errors.push_back({std::string("HIR ") + label + " is not an owning child", node->location});
        };
        validateAlias(node->left, "left operand");
        validateAlias(node->right, "right operand");
        validateAlias(node->expression, "expression");
        validateAlias(node->condition, "condition");
        validateAlias(node->pattern, "pattern");
        for (NodeId child : node->arguments) validateAlias(child, "argument");
        for (NodeId child : node->body) validateAlias(child, "body");
        for (NodeId child : node->parameterDefaults) validateAlias(child, "parameter default");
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
