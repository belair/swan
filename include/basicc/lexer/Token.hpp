#pragma once
#include <cstddef>
#include <string>
namespace basicc::lexer {
enum class TokenKind {
 EndOfFile, Newline, Indent, Dedent, Identifier, Integer, Float, String, Boolean,
 Let, Var, Fn, FnThread, If, Else, While, For, In, Return, Import, Export, Type, Struct, Enum, True, False, Null,
 Colon, Comma, Dot, LeftParen, RightParen, LeftBracket, RightBracket, LeftBrace, RightBrace,
 Plus, Minus, Star, Slash, Percent, Equal, EqualEqual, BangEqual, Less, LessEqual, Greater, GreaterEqual,
 And, Or, Not, Unknown
};
struct SourceLocation { std::size_t offset{0}, line{1}, column{1}; };
struct Token { TokenKind kind{TokenKind::Unknown}; std::string lexeme; SourceLocation location{}; };
} // namespace basicc::lexer
