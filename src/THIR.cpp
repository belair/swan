#include "argonc/thir/THIR.hpp"
#include "argonc/pipeline/Stages.hpp"

#include <utility>

namespace argonc::thir {

const TypedNode* Module::get(hir::NodeId id) const noexcept {
    if (id == hir::InvalidNode || static_cast<std::size_t>(id) > nodes.size()) return nullptr;
    return &nodes[static_cast<std::size_t>(id) - 1];
}

namespace {
Type makeType(const std::string& spelling) {
    Type type;
    type.spelling = spelling;
    if (spelling == "void" || spelling == "Void") type.category = TypeCategory::Void;
    else if (spelling == "bool" || spelling == "Bool") type.category = TypeCategory::Boolean;
    else if (spelling == "int" || spelling == "Int" || spelling == "i32" ||
             spelling == "i64" || spelling == "u32" || spelling == "u64")
        type.category = TypeCategory::Integer;
    else if (spelling == "float" || spelling == "Float" || spelling == "f32" ||
             spelling == "f64" || spelling == "double")
        type.category = TypeCategory::Floating;
    else if (spelling == "string" || spelling == "String" || spelling == "str" ||
             spelling == "Str") type.category = TypeCategory::String;
    else if (spelling == "null") type.category = TypeCategory::Null;
    else if (spelling == "never") type.category = TypeCategory::Never;
    else if (spelling.find("Array<") == 0 || spelling.find("array<") == 0)
        type.category = TypeCategory::Array;
    else if (spelling.find("Task<") == 0 || spelling.find("Task") == 0)
        type.category = TypeCategory::Task;
    else if (spelling.find("Iterator<") == 0) type.category = TypeCategory::Iterator;
    else if (spelling.find("Tuple<") == 0 || (!spelling.empty() && spelling.front() == '('))
        type.category = TypeCategory::Tuple;
    else if (spelling.find("Function<") == 0 || spelling.find("->") != std::string::npos)
        type.category = TypeCategory::Function;
    else if (!spelling.empty() && spelling.back() == '*')
        type.category = TypeCategory::Pointer;
    else if (!spelling.empty())
        type.category = TypeCategory::Aggregate;
    return type;
}

class Annotator {
public:
    Annotator(Module& output, const semantic::SemanticModel& model)
        : output_(output), model_(model) {}

    void run(const ast::Program& program) {
        // HIR reserves node 1 for its Program root.
        output_.nodes.push_back(TypedNode{1});
        for (const auto& statement : program.statements) stmt(statement.get());
        if (next_ != output_.source.nodes.size() + 1)
            errors_.push_back({"AST and HIR node traversal diverged", {}});
    }

    std::vector<Diagnostic> errors_;

private:
    Module& output_;
    const semantic::SemanticModel& model_;
    hir::NodeId next_{2};

    TypedNode& append(SourceLocation location) {
        if (next_ > output_.source.nodes.size()) {
            errors_.push_back({"THIR traversal produced more nodes than its HIR source", location});
            static TypedNode invalid;
            return invalid;
        }
        const hir::Node* source = output_.source.get(next_);
        if (!source) {
            errors_.push_back({"THIR traversal reached an invalid HIR node", location});
            static TypedNode invalid;
            return invalid;
        }
        if (source->id != next_)
            errors_.push_back({"THIR source node ID is inconsistent", source->location});
        output_.nodes.push_back(TypedNode{next_});
        ++next_;
        return output_.nodes.back();
    }

    void expr(const ast::Expr* expression) {
        if (!expression) return;
        TypedNode& typed = append(expression->location);
        if (const std::string* spelling = model_.typeOf(*expression);
            spelling && !spelling->empty()) {
            typed.type = makeType(*spelling);
            typed.hasType = true;
        }
        if (const semantic::SymbolInfo* symbol = model_.resolve(*expression)) {
            typed.symbol = symbol->id;
            typed.hasSymbol = true;
        } else {
            const auto binding = model_.patternBindings.find(expression);
            if (binding != model_.patternBindings.end()) {
                typed.symbol = binding->second;
                typed.hasSymbol = true;
            } else {
                const auto overload = model_.operatorResolutions.find(expression);
                if (overload != model_.operatorResolutions.end()) {
                    typed.symbol = overload->second;
                    typed.hasSymbol = true;
                }
            }
        }
        const auto generic = model_.genericInstantiations.find(expression);
        if (generic != model_.genericInstantiations.end()) {
            typed.symbol = generic->second.genericFunction;
            typed.hasSymbol = true;
            typed.genericTypeArguments.reserve(generic->second.typeArguments.size());
            for (const auto& argument : generic->second.typeArguments)
                typed.genericTypeArguments.push_back(argument);
        }
        expr(expression->left.get());
        expr(expression->right.get());
        for (const auto& argument : expression->arguments) expr(argument.get());
        for (const auto& statement : expression->body) stmt(statement.get());
    }

    void stmt(const ast::Stmt* statement) {
        if (!statement) return;
        TypedNode& typed = append(statement->location);
        if (const semantic::SymbolInfo* symbol = model_.declaredBy(*statement)) {
            typed.symbol = symbol->id;
            typed.hasSymbol = true;
            typed.isMutable = symbol->isMutable;
            typed.isConstant = symbol->isConstant;
            if (!symbol->declaredType.empty()) {
                typed.type = makeType(symbol->declaredType);
                typed.hasType = true;
            } else if (!symbol->returnType.empty()) {
                typed.type = makeType(symbol->returnType);
                typed.hasType = true;
            }
        }
        if (const auto* parameters = model_.parametersOf(*statement)) {
            typed.parameters = *parameters;
            typed.parameterTypes.reserve(parameters->size());
            for (semantic::SymbolId parameter : *parameters) {
                const semantic::SymbolInfo* parameterSymbol = model_.find(parameter);
                if (!parameterSymbol || parameterSymbol->declaredType.empty()) {
                    typed.parameterTypes.emplace_back();
                } else {
                    typed.parameterTypes.push_back(makeType(parameterSymbol->declaredType));
                }
            }
        }

        expr(statement->expression.get());
        expr(statement->condition.get());
        expr(statement->pattern.get());
        for (const auto& child : statement->body) stmt(child.get());
        for (const auto& child : statement->alternative) stmt(child.get());
        for (const auto& value : statement->parameterDefaults) expr(value.get());
    }
};
} // namespace

LoweringResult Lowering::run(
    const ast::Program& program,
    const semantic::SemanticModel& semantics
) {
    LoweringResult result;
    hir::LoweringResult source = hir::Lowering::run(program);
    if (!source.ok()) {
        for (const auto& diagnostic : source.diagnostics)
            result.diagnostics.push_back({diagnostic.message, diagnostic.location});
        return result;
    }
    result.module.source = std::move(source.module);
    result.module.root = result.module.source.root;

    Annotator annotator(result.module, semantics);
    annotator.run(program);
    result.diagnostics = std::move(annotator.errors_);
    if (result.diagnostics.empty()) {
        auto errors = Verifier::verify(result.module, semantics);
        result.diagnostics.insert(result.diagnostics.end(), errors.begin(), errors.end());
    }
    return result;
}

std::vector<Diagnostic> Verifier::verify(
    const Module& module,
    const semantic::SemanticModel& semantics
) {
    std::vector<Diagnostic> errors;
    if (module.root == hir::InvalidNode || module.root != module.source.root)
        errors.push_back({"THIR root does not match its source HIR root", {}});
    const auto hirErrors = hir::Verifier::verify(module.source);
    for (const auto& error : hirErrors) errors.push_back({error.message, error.location});
    if (module.nodes.size() != module.source.nodes.size()) {
        errors.push_back({"THIR node count does not match source HIR", {}});
        return errors;
    }
    for (std::size_t index = 0; index < module.nodes.size(); ++index) {
        const TypedNode& node = module.nodes[index];
        const hir::Node& source = module.source.nodes[index];
        const hir::NodeId expected = static_cast<hir::NodeId>(index + 1);
        if (node.id != expected || source.id != expected)
            errors.push_back({"THIR node ID does not match source HIR position", source.location});
        if (node.hasSymbol && !semantics.find(node.symbol))
            errors.push_back({"THIR node references an unknown semantic symbol", source.location});
        if (node.parameterTypes.size() != node.parameters.size())
            errors.push_back({"THIR function parameter types do not match parameter symbol count",
                              source.location});
        for (std::size_t parameterIndex = 0;
             parameterIndex < node.parameters.size(); ++parameterIndex) {
            const semantic::SymbolInfo* parameter = semantics.find(node.parameters[parameterIndex]);
            if (!parameter) {
                errors.push_back({"THIR function parameter references an unknown semantic symbol",
                                  source.location});
                continue;
            }
            if (parameterIndex < node.parameterTypes.size() &&
                !node.parameterTypes[parameterIndex].spelling.empty() &&
                node.parameterTypes[parameterIndex].spelling != parameter->declaredType)
                errors.push_back({"THIR parameter type disagrees with semantic symbol facts",
                                  source.location});
        }
        if (node.hasType && node.type.spelling.empty())
            errors.push_back({"THIR typed node has an empty type spelling", source.location});
    }
    return errors;
}

pipeline::StageResult Lowering::run() {
    return pipeline::scaffolded("THIR lowering requires AST and semantic model inputs");
}
pipeline::StageResult Verifier::run() {
    return pipeline::scaffolded("THIR verifier requires a typed module and semantic model");
}

} // namespace argonc::thir
