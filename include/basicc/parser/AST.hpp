#pragma once
#include "basicc/Token.hpp"
#include <memory>
#include <string>
#include <vector>
namespace basicc::ast {
struct Expr {
 enum class Kind { Identifier, Integer, Float, String, Boolean, Null, Unary, Binary, Assignment, Call, Member, Index, Group };
 Kind kind{Kind::Null}; SourceLocation location{}; std::string value;
 std::unique_ptr<Expr> left, right; std::vector<std::unique_ptr<Expr>> arguments;
};
struct Stmt {
 enum class Kind { Variable, Expression, If, While, Loop, Block, For, Function, Return, Import, Export, Type, Struct, Enum };
 Kind kind{Kind::Expression}; SourceLocation location{}; std::string name, annotation;
 bool isExtern{false};
 std::unique_ptr<Expr> expression, condition;
 std::vector<std::unique_ptr<Stmt>> body, alternative;
 std::vector<std::string> parameters;
};
struct Program { std::vector<std::unique_ptr<Stmt>> statements; };
}
