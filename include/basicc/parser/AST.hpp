#pragma once
#include "basicc/lexer/Token.hpp"
#include <memory>
#include <string>
#include <vector>
namespace basicc::ast {
struct Expr {
 enum class Kind { Identifier, Integer, Float, String, Boolean, Null, Unary, Binary, Call, Member, Index, Group };
 Kind kind{Kind::Null}; lexer::SourceLocation location{}; std::string value;
 std::unique_ptr<Expr> left, right; std::vector<std::unique_ptr<Expr>> arguments;
};
struct Stmt {
 enum class Kind { Variable, Expression, If, While, For, Function, Return, Import, Export, Type, Struct, Enum };
 Kind kind{Kind::Expression}; lexer::SourceLocation location{}; std::string name, annotation;
 std::unique_ptr<Expr> expression, condition;
 std::vector<std::unique_ptr<Stmt>> body, alternative;
 std::vector<std::string> parameters;
};
struct Program { std::vector<std::unique_ptr<Stmt>> statements; };
}
