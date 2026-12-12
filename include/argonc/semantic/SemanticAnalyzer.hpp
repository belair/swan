#pragma once

#include "argonc/parser/AST.hpp"
#include "argonc/parser/Parser.hpp"
#include "argonc/semantic/SemanticModel.hpp"
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace argonc::semantic {

enum class Severity { Warning, Error };

struct Diagnostic {
    Severity severity{Severity::Error};
    std::string message;
    SourceLocation location{};
};

struct AnalysisOptions {
    // Names provided by the Basic-C runtime and therefore available without
    // an import or user declaration.
    std::vector<std::string> builtins{"log", "print", "len", "abort"};
    std::vector<std::string> builtinTypes{
        "Int", "int", "Float", "float", "String", "string",
        "Bool", "bool", "Void", "void", "Str", "str", "Function", "Error"
    };
};

struct AnalysisResult {
    std::vector<Diagnostic> diagnostics;
    std::size_t symbolsDeclared{0};
    std::size_t scopesCreated{0};
    SemanticModel model;
    bool ok() const noexcept;
};

class SemanticAnalyzer {
public:
    explicit SemanticAnalyzer(AnalysisOptions options = {});
    ~SemanticAnalyzer();
    // Preferred entry point: propagates parser diagnostics and only analyzes
    // a syntactically valid AST.
    AnalysisResult analyze(const parser::ParseResult& parsed);
    // Lower-level entry point for callers that already own a valid AST.
    AnalysisResult analyze(const ast::Program& program);

private:
    struct Symbol;
    struct Scope;
    AnalysisOptions options_;
    std::vector<Diagnostic> diagnostics_;
    std::vector<Scope> scopes_;
    std::unordered_map<const ast::Stmt*, std::size_t> aggregateScopeIndices_;
    std::unordered_map<SymbolId, std::size_t> namespaceScopeIndices_;
    std::size_t currentScope_{0};
    std::size_t loopDepth_{0};
    std::size_t functionDepth_{0};
    std::size_t asyncDepth_{0};
    std::size_t tryDepth_{0};
    std::size_t catchDepth_{0};
    std::string currentReturnType_;
    std::string currentAggregateType_;
    std::size_t symbolsDeclared_{0};
    bool hasTraitDeclarations_{false};
    SemanticModel model_;

    void predeclare(const ast::Stmt&);
    void analyzeStatements(const std::vector<std::unique_ptr<ast::Stmt>>&);
    void analyzeStatement(const ast::Stmt&);
    void analyzeExpression(const ast::Expr&);
    std::string inferExpressionType(const ast::Expr&);
    bool typesCompatible(const std::string&, const std::string&) const;
    std::string canonicalType(const std::string&) const;
    void enterScope();
    void leaveScope();
    bool declare(const std::string&, const std::string&, SourceLocation);
    const Symbol* lookup(const std::string&) const;
    bool canAccess(const Symbol&) const;
    void report(const std::string&, SourceLocation);
    void validateTypeName(const std::string&, SourceLocation);
    void analyzeFunction(const ast::Stmt&);
    void analyzeLambda(const ast::Expr&);
    void analyzeBlock(const std::vector<std::unique_ptr<ast::Stmt>>&);
    void analyzeAggregate(const ast::Stmt&);
    void analyzeCall(const ast::Expr&);
    void bindPattern(const ast::Expr&, const std::string&, bool, bool = false);
};

} // namespace argonc::semantic