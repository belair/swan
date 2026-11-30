#include "basicc/semantic/SemanticAnalyzer.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace basicc::semantic {

namespace {
bool blockAlwaysReturns(const std::vector<std::unique_ptr<ast::Stmt>>& statements);
bool statementAlwaysReturns(const ast::Stmt& statement) {
    using K = ast::Stmt::Kind;
    if (statement.kind == K::Return) return true;
    if (statement.kind == K::Block) return blockAlwaysReturns(statement.body);
    if (statement.kind == K::If || statement.kind == K::Guard)
        return !statement.alternative.empty() &&
               blockAlwaysReturns(statement.body) &&
               blockAlwaysReturns(statement.alternative);
    return false;
}
bool blockAlwaysReturns(const std::vector<std::unique_ptr<ast::Stmt>>& statements) {
    for (const auto& statement : statements)
        if (statement && statementAlwaysReturns(*statement)) return true;
    return false;
}
} // namespace
struct SemanticAnalyzer::Symbol {
    enum class Kind { Variable, Function, Type, Module, Parameter, LoopVariable, Field, Variant };
    Kind kind{Kind::Variable};
    std::string name;
    std::size_t arity{0};
    std::string declaredType;
    bool mutableBinding{false};
    bool compileTimeConstant{false};
    std::vector<std::string> parameterTypes;
    std::string returnType;
    SymbolId id{0};
    SourceLocation location{};
};

struct SemanticAnalyzer::Scope {
    std::unordered_map<std::string, Symbol> symbols;
    std::size_t parent{static_cast<std::size_t>(-1)};
};

bool AnalysisResult::ok() const noexcept {
    return std::none_of(diagnostics.begin(), diagnostics.end(),
                        [](const Diagnostic& d) { return d.severity == Severity::Error; });
}

SemanticAnalyzer::SemanticAnalyzer(AnalysisOptions options)
    : options_(std::move(options)) {}

SemanticAnalyzer::~SemanticAnalyzer() = default;

void SemanticAnalyzer::report(const std::string& message, SourceLocation location) {
    diagnostics_.push_back({Severity::Error, message, location});
}

void SemanticAnalyzer::validateTypeName(const std::string& name, SourceLocation location) {
    if (name.empty()) return;
    const auto* symbol = lookup(name);
    const bool builtin = std::find(options_.builtinTypes.begin(), options_.builtinTypes.end(), name)
                         != options_.builtinTypes.end();
    if (!builtin && (!symbol || symbol->kind != Symbol::Kind::Type))
        report("Unknown type '" + name + "'", location);
}

void SemanticAnalyzer::enterScope() {
    Scope scope;
    scope.parent = currentScope_;
    scopes_.push_back(std::move(scope));
    currentScope_ = scopes_.size() - 1;
}

void SemanticAnalyzer::leaveScope() {
    if (currentScope_ < scopes_.size() && scopes_[currentScope_].parent != static_cast<std::size_t>(-1))
        currentScope_ = scopes_[currentScope_].parent;
}

bool SemanticAnalyzer::declare(const std::string& name, const std::string& kind,
                               SourceLocation location) {
    if (name.empty()) return false;
    auto& symbols = scopes_[currentScope_].symbols;
    auto found = symbols.find(name);
    if (found != symbols.end()) {
        std::ostringstream message;
        message << "Duplicate declaration of '" << name << "' (previously declared here)";
        report(message.str(), location);
        return false;
    }
    Symbol symbol;
    symbol.name = name;
    symbol.location = location;
    if (kind == "function") symbol.kind = Symbol::Kind::Function;
    else if (kind == "type") symbol.kind = Symbol::Kind::Type;
    else if (kind == "module") symbol.kind = Symbol::Kind::Module;
    else if (kind == "parameter") symbol.kind = Symbol::Kind::Parameter;
    else if (kind == "loop variable") symbol.kind = Symbol::Kind::LoopVariable;
    else if (kind == "field") symbol.kind = Symbol::Kind::Field;
    else if (kind == "variant") symbol.kind = Symbol::Kind::Variant;
    symbol.id = static_cast<SymbolId>(model_.symbols.size());
    SymbolInfo publicSymbol;
    publicSymbol.id = symbol.id;
    publicSymbol.name = symbol.name;
    publicSymbol.declaredType = symbol.declaredType;
    publicSymbol.declaration = location;
    if (kind == "function") publicSymbol.kind = SymbolKind::Function;
    else if (kind == "type") publicSymbol.kind = SymbolKind::Type;
    else if (kind == "module") publicSymbol.kind = SymbolKind::Module;
    else if (kind == "parameter") publicSymbol.kind = SymbolKind::Parameter;
    else if (kind == "loop variable") publicSymbol.kind = SymbolKind::LoopVariable;
    else if (kind == "field") publicSymbol.kind = SymbolKind::Field;
    else if (kind == "variant") publicSymbol.kind = SymbolKind::Variant;
    else publicSymbol.kind = SymbolKind::Variable;
    model_.symbols.push_back(std::move(publicSymbol));
    symbols.emplace(name, std::move(symbol));
    ++symbolsDeclared_;
    return true;
}

const SemanticAnalyzer::Symbol* SemanticAnalyzer::lookup(const std::string& name) const {
    auto scope = currentScope_;
    while (scope != static_cast<std::size_t>(-1)) {
        const auto found = scopes_[scope].symbols.find(name);
        if (found != scopes_[scope].symbols.end()) return &found->second;
        scope = scopes_[scope].parent;
    }
    return nullptr;
}

void SemanticAnalyzer::predeclare(const ast::Stmt& statement) {
    using K = ast::Stmt::Kind;
    switch (statement.kind) {
    case K::Function:
        if (declare(statement.name, "function", statement.location)) {
            auto& symbol = scopes_[currentScope_].symbols.at(statement.name);
            symbol.arity = statement.parameters.size();
            for (const auto& parameter : statement.parameters) {
                const auto separator = parameter.find(':');
                symbol.parameterTypes.push_back(separator == std::string::npos ? std::string{} : parameter.substr(separator + 1));
                model_.symbols[symbol.id].parameterTypes = symbol.parameterTypes;
            }
            symbol.returnType = statement.annotation;
            model_.symbols[symbol.id].arity = symbol.arity;
            model_.symbols[symbol.id].isExtern = statement.isExtern;
            model_.symbols[symbol.id].returnType = statement.annotation;
            model_.declarations[&statement] = symbol.id;
        }
        break;
    case K::Struct:
    case K::Enum:
    case K::Type:
        if (declare(statement.name, "type", statement.location)) {
            auto& typeSymbol = scopes_[currentScope_].symbols.at(statement.name);
            const auto id = typeSymbol.id;
            if (statement.kind == K::Type && statement.expression &&
                statement.expression->kind == ast::Expr::Kind::Identifier) {
                typeSymbol.declaredType = statement.expression->value;
                model_.symbols[id].declaredType = typeSymbol.declaredType;
            }
            model_.declarations[&statement] = id;
            model_.typeSymbols[statement.name] = id;
        }
        break;
    case K::Import:
        if (declare(statement.name, "module", statement.location))
            model_.declarations[&statement] = scopes_[currentScope_].symbols.at(statement.name).id;
        break;
    case K::Field:
        if (declare(statement.name, "field", statement.location)) {
            auto& symbol = scopes_[currentScope_].symbols.at(statement.name);
            symbol.declaredType = statement.annotation;
            model_.symbols[symbol.id].declaredType = statement.annotation;
            model_.declarations[&statement] = symbol.id;
        }
        break;
    case K::Variant:
        if (declare(statement.name, "variant", statement.location))
            model_.declarations[&statement] = scopes_[currentScope_].symbols.at(statement.name).id;
        break;
    default:
        break;
    }
}

void SemanticAnalyzer::analyzeExpression(const ast::Expr& expression) {
    using K = ast::Expr::Kind;
    switch (expression.kind) {
    case K::Identifier: {
        const auto* symbol = lookup(expression.value);
        if (symbol) {
            model_.resolvedReferences[&expression] = symbol->id;
        } else if (expression.value != "self" &&
                   std::find(options_.builtins.begin(), options_.builtins.end(), expression.value) == options_.builtins.end() &&
                   std::find(options_.builtinTypes.begin(), options_.builtinTypes.end(), expression.value) == options_.builtinTypes.end()) {
            report("Use of undeclared identifier '" + expression.value + "'", expression.location);
        }
        break;
    }
    case K::Call:
        analyzeCall(expression);
        for (const auto& argument : expression.arguments)
            if (argument) analyzeExpression(*argument);
        break;
    case K::Assignment:
        if (!expression.left ||
            (expression.left->kind != K::Identifier &&
             expression.left->kind != K::Member &&
             expression.left->kind != K::Index)) {
            report("Invalid assignment target", expression.location);
        } else {
            if (expression.left->kind == K::Identifier) {
                const auto* target = lookup(expression.left->value);
                if (target && target->kind == Symbol::Kind::Variable && !target->mutableBinding) {
                    report("Cannot assign to immutable binding '" + target->name + "'", expression.location);
                }
            }
            analyzeExpression(*expression.left);
        }
        if (expression.right) analyzeExpression(*expression.right);
        break;
    case K::Unary:
        if (expression.right) analyzeExpression(*expression.right);
        break;
    case K::Binary:
    case K::Member:
    case K::Index:
        if (expression.left) analyzeExpression(*expression.left);
        if (expression.right) analyzeExpression(*expression.right);
        break;
    case K::Group:
        if (expression.left) analyzeExpression(*expression.left);
        break;
    case K::Integer:
    case K::Float:
    case K::String:
    case K::Boolean:
    case K::Null:
        break;
    }
    inferExpressionType(expression);
}

std::string SemanticAnalyzer::canonicalType(const std::string& type) const {
    std::string current = type;
    std::unordered_set<std::string> visited;
    while (!current.empty() && visited.insert(current).second) {
        if (current == "Int" || current == "Integer") return "int";
        if (current == "Float" || current == "Double") return "float";
        if (current == "String") return "string";
        if (current == "Bool" || current == "Boolean") return "bool";
        if (current == "Void") return "void";
        const auto* symbol = lookup(current);
        if (!symbol || symbol->kind != Symbol::Kind::Type ||
            symbol->declaredType.empty()) return current;
        current = symbol->declaredType;
    }
    return current;
}

bool SemanticAnalyzer::typesCompatible(const std::string& expected, const std::string& actual) const {
    if (expected.empty() || actual.empty() || expected == "optional") return true;
    const auto lhs = canonicalType(expected);
    const auto rhs = canonicalType(actual);
    return lhs == rhs || (lhs == "float" && rhs == "int");
}

std::string SemanticAnalyzer::inferExpressionType(const ast::Expr& expression) {
    using K = ast::Expr::Kind;
    std::string result;
    switch (expression.kind) {
    case K::Integer: result = "int"; break;
    case K::Float: result = "float"; break;
    case K::String: result = "string"; break;
    case K::Boolean: result = "bool"; break;
    case K::Null: result = "null"; break;
    case K::Identifier: {
        const auto* symbol = lookup(expression.value);
        if (symbol) result = symbol->kind == Symbol::Kind::Function ? "function" : symbol->declaredType;
        break;
    }
    case K::Group:
        if (expression.left) result = inferExpressionType(*expression.left);
        break;
    case K::Unary:
        if (expression.right) {
            const auto operand = inferExpressionType(*expression.right);
            if (expression.value == "!" || expression.value == "not") result = "bool";
            else result = operand;
        }
        break;
    case K::Assignment:
        if (expression.left && expression.right) {
            const auto lhs = inferExpressionType(*expression.left);
            const auto rhs = inferExpressionType(*expression.right);
            if (!lhs.empty() && !rhs.empty() && !typesCompatible(lhs, rhs))
                report("Cannot assign " + rhs + " to " + lhs, expression.location);
            result = lhs;
        }
        break;
    case K::Binary: {
        const auto lhs = expression.left ? inferExpressionType(*expression.left) : std::string{};
        const auto rhs = expression.right ? inferExpressionType(*expression.right) : std::string{};
        const auto op = expression.value;
        if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=" || op == "&&" || op == "||" || op == "and" || op == "or") result = "bool";
        else if (op == "+" && canonicalType(lhs) == "string" && canonicalType(rhs) == "string") result = "string";
        else if ((!lhs.empty() && canonicalType(lhs) != "int" && canonicalType(lhs) != "float") || (!rhs.empty() && canonicalType(rhs) != "int" && canonicalType(rhs) != "float")) report("Arithmetic operators require numeric operands", expression.location);
        else if (!lhs.empty() && !rhs.empty() && canonicalType(lhs) != canonicalType(rhs)) result = "float";
        else result = lhs.empty() ? rhs : lhs;
        break;
    }
    case K::Call:
        if (expression.left && expression.left->kind == K::Identifier) {
            const auto* symbol = lookup(expression.left->value);
            if (symbol && symbol->kind == Symbol::Kind::Function) result = symbol->returnType;
            else if (std::find(options_.builtins.begin(), options_.builtins.end(), expression.left->value) != options_.builtins.end()) result = "void";
        }
        break;
    case K::Member:
    case K::Index:
        break;
    }
    model_.expressionTypes[&expression] = result;
    return result;
}
void SemanticAnalyzer::analyzeCall(const ast::Expr& expression) {
    if (!expression.left) return;
    if (expression.left->kind == ast::Expr::Kind::Identifier) {
        const auto& name = expression.left->value;
        const auto* symbol = lookup(name);
        if (symbol) model_.resolvedReferences[expression.left.get()] = symbol->id;
        const bool builtin = std::find(options_.builtins.begin(), options_.builtins.end(), name)
                             != options_.builtins.end();
        if (!symbol && !builtin) {
            report("Call to undeclared function '" + name + "'", expression.left->location);
        } else if (symbol && symbol->kind != Symbol::Kind::Function) {
            report("'" + name + "' is not callable", expression.left->location);
        } else if (symbol && symbol->kind == Symbol::Kind::Function &&
                   symbol->arity != static_cast<std::size_t>(-1) &&
                   symbol->arity != expression.arguments.size()) {
            std::ostringstream message;
            message << "Function '" << name << "' expects " << symbol->arity
                    << " argument(s), but " << expression.arguments.size() << " provided";
            report(message.str(), expression.location);
        } else if (symbol && symbol->kind == Symbol::Kind::Function) {
            const auto count = std::min(symbol->parameterTypes.size(), expression.arguments.size());
            for (std::size_t i = 0; i < count; ++i) {
                if (symbol->parameterTypes[i].empty() || !expression.arguments[i]) continue;
                const auto actual = inferExpressionType(*expression.arguments[i]);
                if (!actual.empty() && !typesCompatible(symbol->parameterTypes[i], actual))
                    report("Argument " + std::to_string(i + 1) + " of '" + name +
                           "' expects " + symbol->parameterTypes[i] + ", got " + actual,
                           expression.arguments[i]->location);
            }
        }
    } else {
        analyzeExpression(*expression.left);
    }
}

void SemanticAnalyzer::analyzeBlock(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    enterScope();
    analyzeStatements(body);
    leaveScope();
}

void SemanticAnalyzer::analyzeAggregate(const ast::Stmt& statement) {
    const auto declaration = model_.declarations.find(&statement);
    if (declaration == model_.declarations.end()) return;

    enterScope();
    for (const auto& member : statement.body) {
        if (member) predeclare(*member);
    }

    AggregateInfo info;
    info.symbol = declaration->second;
    info.isEnum = statement.kind == ast::Stmt::Kind::Enum;

    auto& memberIds = model_.aggregateMembers[&statement];
    for (const auto& member : statement.body) {
        if (!member) continue;
        const auto found = model_.declarations.find(member.get());
        if (found == model_.declarations.end()) continue;
        memberIds.push_back(found->second);
        info.members.emplace(member->name, found->second);
    }
    model_.aggregates[info.symbol] = std::move(info);

    for (const auto& member : statement.body) {
        if (member) analyzeStatement(*member);
    }
    leaveScope();
}

void SemanticAnalyzer::analyzeFunction(const ast::Stmt& statement) {
    const auto enclosingLoopDepth = loopDepth_;
    const auto enclosingReturnType = currentReturnType_;
    loopDepth_ = 0;
    currentReturnType_ = statement.annotation;
    ++functionDepth_;
    validateTypeName(statement.annotation, statement.location);
    enterScope();
    for (const auto& parameter : statement.parameters) {
        const auto separator = parameter.find(':');
        const auto name = parameter.substr(0, separator);
        if (declare(name, "parameter", statement.location)) {
            auto& parameterSymbol = scopes_[currentScope_].symbols.at(name);
            const auto typeSeparator = parameter.find(':');
            if (typeSeparator != std::string::npos) {
                parameterSymbol.declaredType = parameter.substr(typeSeparator + 1);
                model_.symbols[parameterSymbol.id].declaredType = parameterSymbol.declaredType;
                validateTypeName(parameterSymbol.declaredType, statement.location);
            }
            model_.functionParameters[&statement].push_back(parameterSymbol.id);
        }
    }
    analyzeStatements(statement.body);
    if (!statement.isExtern && !statement.annotation.empty() &&
        canonicalType(statement.annotation) != "void" &&
        !blockAlwaysReturns(statement.body)) {
        report("Not all control-flow paths return a value of type " +
               statement.annotation, statement.location);
    }
    leaveScope();
    --functionDepth_;
    loopDepth_ = enclosingLoopDepth;
    currentReturnType_ = enclosingReturnType;
}

void SemanticAnalyzer::analyzeStatement(const ast::Stmt& statement) {
    using K = ast::Stmt::Kind;
    switch (statement.kind) {
    case K::Variable:
        if (declare(statement.name, "variable", statement.location)) {
            auto& symbol = scopes_[currentScope_].symbols.at(statement.name);
            symbol.declaredType = statement.annotation;
            symbol.mutableBinding = statement.bindingKind == ast::Stmt::BindingKind::Var;
            model_.symbols[symbol.id].declaredType = statement.annotation;
            model_.declarations[&statement] = symbol.id;
        }
        validateTypeName(statement.annotation, statement.location);
        if (statement.expression) {
            analyzeExpression(*statement.expression);
            const auto inferred = inferExpressionType(*statement.expression);
            if (!statement.annotation.empty() && !inferred.empty() &&
                !typesCompatible(statement.annotation, inferred))
                report("Initializer for '" + statement.name + "' has type " + inferred +
                       ", expected " + statement.annotation, statement.expression->location);
            const auto found = scopes_[currentScope_].symbols.find(statement.name);
            if (found != scopes_[currentScope_].symbols.end() &&
                found->second.declaredType.empty()) {
                found->second.declaredType = inferred;
                model_.symbols[found->second.id].declaredType = inferred;
            }
        }
        break;
    case K::Function:
        analyzeFunction(statement);
        break;
    case K::If:
    case K::Guard:
        if (statement.condition) {
            analyzeExpression(*statement.condition);
            const auto type = inferExpressionType(*statement.condition);
            if (!type.empty() && canonicalType(type) != "bool")
                report("Condition must be bool, got " + type, statement.condition->location);
        }
        analyzeBlock(statement.body);
        if (!statement.alternative.empty()) analyzeBlock(statement.alternative);
        break;
    case K::While:
        if (statement.condition) {
            analyzeExpression(*statement.condition);
            const auto type = inferExpressionType(*statement.condition);
            if (!type.empty() && canonicalType(type) != "bool")
                report("While condition must be bool, got " + type, statement.condition->location);
        }
        ++loopDepth_;
        analyzeBlock(statement.body);
        --loopDepth_;
        break;
    case K::Loop:
        ++loopDepth_;
        analyzeBlock(statement.body);
        --loopDepth_;
        break;
    case K::For:
        if (statement.expression) analyzeExpression(*statement.expression);
        if (statement.condition) analyzeExpression(*statement.condition);
        ++loopDepth_;
        enterScope();
        if (declare(statement.name, "loop variable", statement.location))
            model_.declarations[&statement] = scopes_[currentScope_].symbols.at(statement.name).id;
        analyzeStatements(statement.body);
        leaveScope();
        --loopDepth_;
        break;
    case K::Block:
        analyzeBlock(statement.body);
        break;
    case K::Return:
        if (functionDepth_ == 0)
            report("'return' is only valid inside a function", statement.location);
        if (statement.expression) analyzeExpression(*statement.expression);
        if (functionDepth_ > 0) {
            if (statement.expression) {
                const auto actual = inferExpressionType(*statement.expression);
                if (currentReturnType_.empty())
                    report("Returning a value requires an explicit function return type", statement.location);
                else if (!actual.empty() && !typesCompatible(currentReturnType_, actual))
                    report("Return type mismatch: expected " + currentReturnType_ +
                           ", got " + actual, statement.location);
            } else if (!currentReturnType_.empty() &&
                       canonicalType(currentReturnType_) != "void") {
                report("Function must return a value of type " + currentReturnType_, statement.location);
            }
        }
        break;
    case K::Match:
        if (statement.expression) analyzeExpression(*statement.expression);
        for (const auto& arm : statement.body) {
            if (!arm) continue;
            enterScope();
            if (arm->pattern) analyzeExpression(*arm->pattern);
            analyzeStatements(arm->body);
            leaveScope();
        }
        break;
    case K::MatchArm:
        analyzeStatements(statement.body);
        break;
    case K::Expression:
        if (statement.expression) {
            if (statement.expression->kind == ast::Expr::Kind::Identifier &&
                (statement.expression->value == "break" || statement.expression->value == "continue")) {
                if (loopDepth_ == 0)
                    report("'" + statement.expression->value + "' is only valid inside a loop", statement.location);
            } else {
                analyzeExpression(*statement.expression);
            }
        }
        break;
    case K::Struct:
    case K::Enum:
        analyzeAggregate(statement);
        break;
    case K::Field:
        validateTypeName(statement.annotation, statement.location);
        if (statement.expression) analyzeExpression(*statement.expression);
        break;
    case K::Variant:
    case K::Import:
    case K::Export:
    case K::Type:
        if (statement.expression) analyzeExpression(*statement.expression);
        break;
    }
}

void SemanticAnalyzer::analyzeStatements(
    const std::vector<std::unique_ptr<ast::Stmt>>& statements) {
    // Hoist declarations within this lexical scope before resolving bodies.
    for (const auto& statement : statements)
        if (statement) predeclare(*statement);
    for (const auto& statement : statements)
        if (statement) analyzeStatement(*statement);
}


AnalysisResult SemanticAnalyzer::analyze(const parser::ParseResult& parsed) {
    if (!parsed.ok()) {
        AnalysisResult result;
        result.diagnostics.reserve(parsed.diagnostics.size());
        for (const auto& diagnostic : parsed.diagnostics)
            result.diagnostics.push_back(
                {Severity::Error, diagnostic.message, diagnostic.location});
        return result;
    }
    return analyze(parsed.program);
}

AnalysisResult SemanticAnalyzer::analyze(const ast::Program& program) {
    diagnostics_.clear();
    model_ = SemanticModel{};
    scopes_.clear();
    currentScope_ = 0;
    loopDepth_ = 0;
    functionDepth_ = 0;
    currentReturnType_.clear();
    symbolsDeclared_ = 0;
    scopes_.push_back(Scope{});
    for (const auto& builtin : options_.builtins) {
        Symbol symbol;
        symbol.kind = Symbol::Kind::Function;
        symbol.name = builtin;
        symbol.arity = static_cast<std::size_t>(-1); // Runtime intrinsic: variadic.
        symbol.id = static_cast<SymbolId>(model_.symbols.size());
        SymbolInfo builtinInfo;
        builtinInfo.id = symbol.id;
        builtinInfo.kind = SymbolKind::Builtin;
        builtinInfo.name = builtin;
        builtinInfo.arity = symbol.arity;
        model_.symbols.push_back(std::move(builtinInfo));
        scopes_[0].symbols.emplace(builtin, std::move(symbol));
    }
    analyzeStatements(program.statements);
    return {diagnostics_, symbolsDeclared_, scopes_.size(), std::move(model_)};
}

} // namespace basicc::semantic
