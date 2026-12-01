#pragma once

#include "basicc/Token.hpp"

#include <memory>
#include <string>
#include <vector>

namespace basicc::ast {

struct Stmt;

struct Expr {
    enum class Kind {
        Identifier,
        Integer,
        Float,
        String,
        Boolean,
        Null,
        Array,
        Tuple,
        Unary,
        Binary,
        Assignment,
        Call,
        Member,
        Index,
        Group,
        Lambda
    };

    Kind kind{Kind::Null};
    SourceLocation location{};
    std::string value;
    bool isOptionalAccess{false};

    std::unique_ptr<Expr> left;
    std::unique_ptr<Expr> right;
    std::vector<std::unique_ptr<Expr>> arguments;
    std::vector<std::unique_ptr<Stmt>> body;
    // Explicit generic arguments on a call, in source order.
    std::vector<std::string> typeArguments;
    std::vector<std::string> parameters;
};

struct Stmt {
    struct GenericParameter {
        std::string name;
        std::vector<std::string> constraints;
    };

    enum class Visibility {
        Default,
        Public,
        Internal,
        Protected,
        Private
    };

    enum class BindingKind {
        Let,
        Var,
        Const
    };

    enum class Kind {
        Variable,
        Expression,
        If,
        Guard,
        While,
        Loop,
        Block,
        For,
        Function,
        Return,
        Import,
        Export,
        Type,
        Struct,
        Enum,
        Field,
        Variant,
        Match,
        MatchArm,
        Namespace,
        Trait,
        Impl,
        Try,
        Catch
    };

    Kind kind{Kind::Expression};
    SourceLocation location{};
    std::string name;
    std::string annotation;
    std::string operatorSymbol;
    std::vector<std::string> modifiers;

    bool isExtern{false};
    bool isAsync{false};
    bool isThread{false};
    bool isOperator{false};

    BindingKind bindingKind{BindingKind::Let};
    Visibility visibility{Visibility::Default};

    std::unique_ptr<Expr> expression;
    std::unique_ptr<Expr> condition;
    std::unique_ptr<Expr> pattern;

    std::vector<std::unique_ptr<Stmt>> body;
    std::vector<std::unique_ptr<Stmt>> alternative;
    std::vector<GenericParameter> genericParameters;
    std::vector<std::string> parameters;
    // Aligned with parameters; null entries mean no default was declared.
    std::vector<std::unique_ptr<Expr>> parameterDefaults;
};

struct Program {
    std::vector<std::unique_ptr<Stmt>> statements;
};

} // namespace basicc::ast
