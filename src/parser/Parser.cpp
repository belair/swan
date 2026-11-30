#include "basicc/parser/Parser.hpp"

#include <utility>

namespace basicc::parser {
using K = TokenKind;
using T = Token;
using E = ast::Expr;
using S = ast::Stmt;

namespace {
bool isTypeToken(K kind) {
    return kind == K::Identifier || kind == K::KwReserved;
}
}

Parser::Parser(std::vector<T> tokens)
    : tokens_(std::move(tokens)) {
    if (tokens_.empty() || tokens_.back().kind != K::EndOfFile) {
        T eof;
        eof.kind = K::EndOfFile;
        if (!tokens_.empty()) {
            eof.location = tokens_.back().location;
        }
        tokens_.push_back(std::move(eof));
    }
}

const T& Parser::peek(std::size_t lookahead) const {
    const auto index = current_ + lookahead;
    return tokens_[index < tokens_.size() ? index : tokens_.size() - 1];
}

const T& Parser::previous() const {
    return tokens_[current_ == 0 ? 0 : current_ - 1];
}

bool Parser::atEnd() const {
    return check(K::EndOfFile);
}

bool Parser::check(K kind) const {
    return peek().kind == kind;
}

bool Parser::match(K kind) {
    if (!check(kind)) {
        return false;
    }
    advance();
    return true;
}

const T& Parser::advance() {
    if (!atEnd()) {
        ++current_;
    }
    return previous();
}

const T& Parser::consume(K kind, const std::string& message) {
    if (check(kind)) {
        return advance();
    }
    report(message);
    return peek();
}

void Parser::report(const std::string& message) {
    diagnostics_.push_back({message, peek().location});
}

void Parser::skipSeparators() {
    while (match(K::Newline) || match(K::Semicolon)) {
    }
}

void Parser::synchronize() {
    while (!atEnd() && !check(K::Dedent)) {
        if (current_ > 0 && previous().kind == K::Newline) {
            return;
        }
        switch (peek().kind) {
            case K::KwLet:
            case K::KwVar:
            case K::KwConst:
            case K::KwFn:
            case K::KwIf:
            case K::KwWhile:
            case K::KwFor:
            case K::KwReturn:
            case K::KwStruct:
            case K::KwEnum:
                return;
            default:
                advance();
                break;
        }
    }
}

ParseResult Parser::parse() {
    ast::Program program;
    skipSeparators();

    while (!atEnd()) {
        const auto start = current_;
        auto node = declaration();
        if (node) {
            program.statements.push_back(std::move(node));
        }
        if (current_ == start) {
            report("Parser made no progress");
            advance();
        }
        if (!diagnostics_.empty() && !check(K::Newline) &&
            !check(K::Dedent) && !atEnd()) {
            synchronize();
        }
        skipSeparators();
    }

    return {std::move(program), std::move(diagnostics_)};
}

std::unique_ptr<S> Parser::declaration() {
    if (match(K::KwExtern)) {
        if (!match(K::KwFn)) {
            report("'extern' must be followed by 'fn'");
            synchronize();
            return nullptr;
        }
        return functionDeclaration(true);
    }

    if (check(K::KwReserved) && peek().lexeme == "async") {
        advance();
        if (!match(K::KwFn)) {
            report("'async' must be followed by 'fn'");
            synchronize();
            return nullptr;
        }
        auto function = functionDeclaration(false);
        if (function) function->isAsync = true;
        return function;
    }

    if (match(K::KwLet)) return variableDeclaration(S::BindingKind::Let);
    if (match(K::KwVar)) return variableDeclaration(S::BindingKind::Var);
    if (match(K::KwConst)) return variableDeclaration(S::BindingKind::Const);
    if (match(K::KwFn) || match(K::KwFnThread)) {
        const bool isThread = previous().kind == K::KwFnThread;
        auto function = functionDeclaration();
        if (function) function->isThread = isThread;
        return function;
    }
    if (match(K::KwImport)) {
        return simpleDeclaration(S::Kind::Import);
    }
    if (match(K::KwExport)) {
        return simpleDeclaration(S::Kind::Export);
    }
    if (match(K::KwType)) {
        return simpleDeclaration(S::Kind::Type);
    }
    if (match(K::KwStruct)) {
        return simpleDeclaration(S::Kind::Struct);
    }
    if (check(K::KwReserved) && (peek().lexeme == "class" || peek().lexeme == "union")) {
        advance();
        return simpleDeclaration(S::Kind::Struct);
    }
    if (match(K::KwEnum)) {
        return simpleDeclaration(S::Kind::Enum);
    }
    return statement();
}

std::string Parser::typeAnnotation() {
    if (!isTypeToken(peek().kind)) {
        report("Expected type name");
        return {};
    }
    std::string name = advance().lexeme;
    if (!match(K::Less)) return name;

    std::vector<std::string> arguments;
    if (!check(K::Greater)) {
        do {
            arguments.push_back(typeAnnotation());
        } while (match(K::Comma));
    }
    consume(K::Greater, "Expected '>' after generic type arguments");

    name += "<";
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        if (index) name += ",";
        name += arguments[index];
    }
    name += ">";
    return name;
}

std::unique_ptr<S> Parser::variableDeclaration(S::BindingKind bindingKind) {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Variable;
    node->location = previous().location;
    node->bindingKind = bindingKind;

    if (check(K::Identifier)) {
        node->name = advance().lexeme;
    } else {
        consume(K::Identifier, "Expected variable name");
    }

    if (isTypeToken(peek().kind) &&
        (peek(1).kind == K::Equal || peek(1).kind == K::Less)) {
        node->annotation = typeAnnotation();
    } else if (match(K::QuestionQuestion)) {
        node->annotation = "optional";
    }

    if (match(K::Equal)) {
        node->expression = expression();
    } else {
        report("Expected '=' and initializer");
    }
    return node;
}

std::unique_ptr<S> Parser::ifStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::If;
    node->location = previous().location;
    node->condition = expression();
    node->body = block();

    skipSeparators();
    if (match(K::KwElse)) {
        if (match(K::KwIf)) {
            auto nested = ifStatement();
            if (nested) {
                node->alternative.push_back(std::move(nested));
            }
        } else {
            node->alternative = block();
        }
    }
    return node;
}

std::unique_ptr<S> Parser::guardStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Guard;
    node->location = previous().location;
    node->condition = expression();
    node->body = block();
    skipSeparators();

    if (match(K::KwElse)) {
        node->alternative = block();
    }
    return node;
}

std::unique_ptr<S> Parser::matchStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Match;
    node->location = previous().location;
    node->expression = expression();

    skipSeparators();
    consume(K::Indent, "Expected an indented match body");
    skipSeparators();

    while (!atEnd() && !check(K::Dedent)) {
        if (!(check(K::KwReserved) && peek().lexeme == "case")) {
            report("Expected 'case' in match body");
            synchronize();
            skipSeparators();
            continue;
        }

        auto arm = std::make_unique<S>();
        arm->kind = S::Kind::MatchArm;
        arm->location = advance().location;
        arm->pattern = expression();
        consume(K::Newline, "Expected a new line after match case");
        arm->body = block();
        node->body.push_back(std::move(arm));
        skipSeparators();
    }

    consume(K::Dedent, "Expected end of match body");
    return node;
}

std::unique_ptr<S> Parser::whileStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::While;
    node->location = previous().location;
    node->condition = expression();
    node->body = block();
    return node;
}

std::unique_ptr<S> Parser::loopStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Loop;
    node->location = previous().location;
    node->body = block();
    return node;
}

std::unique_ptr<S> Parser::blockStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Block;
    node->location = previous().location;
    node->body = block();
    return node;
}

std::unique_ptr<S> Parser::forStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::For;
    node->location = previous().location;

    if (check(K::Identifier)) {
        node->name = advance().lexeme;
    } else {
        consume(K::Identifier, "Expected loop variable");
    }

    if (match(K::KwIn)) {
        node->annotation = "in";
        node->expression = expression();
        if (match(K::KwUpto)) {
            node->annotation = "range";
            node->condition = expression();
        }
    } else {
        report("Expected 'in' after loop variable");
    }

    node->body = block();
    return node;
}

std::unique_ptr<S> Parser::functionDeclaration(bool isExtern) {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Function;
    node->location = previous().location;
    node->isExtern = isExtern;

    if (check(K::Identifier) || (check(K::KwReserved) &&
        (peek().lexeme == "init" || peek().lexeme == "deinit" || peek().lexeme == "operator"))) {
        node->name = advance().lexeme;
    } else {
        report("Expected function name");
    }

    consume(K::LeftParen, "Expected '(' after function name");
    if (!check(K::RightParen)) {
        do {
            if (!check(K::Identifier)) {
                consume(K::Identifier, "Expected parameter name");
                break;
            }

            std::string parameter = advance().lexeme;
            if (isTypeToken(peek().kind)) {
                parameter += ":" + typeAnnotation();
            } else {
                report("Expected parameter type");
            }
            node->parameters.push_back(std::move(parameter));
        } while (match(K::Comma));
    }
    consume(K::RightParen, "Expected ')' after parameters");

    if (match(K::Arrow)) {
        if (isTypeToken(peek().kind)) {
            node->annotation = typeAnnotation();
        } else {
            report("Expected return type after '->'");
        }
    }

    if (!isExtern) {
        node->body = block();
    }
    return node;
}

std::unique_ptr<S> Parser::returnStatement() {
    auto node = std::make_unique<S>();
    node->kind = S::Kind::Return;
    node->location = previous().location;
    if (!check(K::Newline) && !check(K::Dedent) &&
        !check(K::Semicolon) && !atEnd()) {
        node->expression = expression();
    }
    return node;
}

std::unique_ptr<S> Parser::simpleDeclaration(S::Kind kind) {
    auto node = std::make_unique<S>();
    node->kind = kind;
    node->location = previous().location;

    if (check(K::Identifier) || check(K::String)) {
        node->name = advance().lexeme;
    } else {
        report("Expected declaration name");
    }

    if (kind == S::Kind::Type) {
        if (match(K::Equal)) {
            node->expression = expression();
        } else {
            report("Expected '=' and aliased type");
        }
    } else if (kind == S::Kind::Struct || kind == S::Kind::Enum) {
        const int oldMode = aggregateMode_;
        aggregateMode_ = kind == S::Kind::Struct ? 1 : 2;
        node->body = block();
        aggregateMode_ = oldMode;
    }
    return node;
}

std::vector<std::unique_ptr<S>> Parser::block() {
    std::vector<std::unique_ptr<S>> statements;
    if (match(K::Newline)) {
        skipSeparators();
    }
    consume(K::Indent, "Expected an indented block");
    skipSeparators();

    while (!atEnd() && !check(K::Dedent)) {
        const auto before = current_;
        auto item = declaration();
        if (item) {
            statements.push_back(std::move(item));
        }
        if (before == current_) {
            report("Could not parse block statement");
            advance();
        }
        skipSeparators();
    }

    consume(K::Dedent, "Expected end of indented block");
    return statements;
}

std::unique_ptr<S> Parser::statement() {
    if (aggregateMode_ == 1 && check(K::KwReserved) &&
        (peek().lexeme == "public" || peek().lexeme == "private")) {
        advance();
    }

    if (aggregateMode_ == 1 && check(K::Identifier)) {
        auto node = std::make_unique<S>();
        node->kind = S::Kind::Field;
        node->location = peek().location;
        node->name = advance().lexeme;
        if (isTypeToken(peek().kind)) {
            node->annotation = typeAnnotation();
        } else {
            report("Expected field type");
        }
        if (match(K::Equal)) {
            node->expression = expression();
        }
        return node;
    }

    if (aggregateMode_ == 2 && check(K::Identifier)) {
        auto node = std::make_unique<S>();
        node->kind = S::Kind::Variant;
        node->location = peek().location;
        node->name = advance().lexeme;
        if (match(K::LeftParen)) {
            if (!check(K::RightParen)) {
                do {
                    if (!check(K::Identifier)) {
                        consume(K::Identifier, "Expected enum payload field name");
                        break;
                    }
                    std::string payload = advance().lexeme;
                    if (!isTypeToken(peek().kind)) {
                        report("Expected enum payload field type");
                        break;
                    }
                    payload += ":" + typeAnnotation();
                    node->parameters.push_back(std::move(payload));
                } while (match(K::Comma));
            }
            consume(K::RightParen, "Expected ')' after enum payload fields");
        }
        return node;
    }

    if (match(K::KwIf)) return ifStatement();
    if (match(K::KwLoop)) return loopStatement();
    if (match(K::KwBlock)) return blockStatement();
    if (match(K::KwGuard)) return guardStatement();
    if (match(K::KwMatch)) return matchStatement();
    if (match(K::KwWhile)) return whileStatement();
    if (match(K::KwFor)) return forStatement();
    if (match(K::KwReturn)) return returnStatement();

    if (check(K::KwReserved) && peek().lexeme == "switch") {
        advance();
        return matchStatement();
    }

    if (match(K::KwBreak) || match(K::KwContinue)) {
        auto node = std::make_unique<S>();
        node->kind = S::Kind::Expression;
        node->location = previous().location;
        auto value = std::make_unique<E>();
        value->kind = E::Kind::Identifier;
        value->location = previous().location;
        value->value = previous().lexeme;
        node->expression = std::move(value);
        return node;
    }

    if (check(K::KwReserved) && peek().lexeme == "pass") {
        auto node = std::make_unique<S>();
        node->kind = S::Kind::Expression;
        node->location = advance().location;
        auto value = std::make_unique<E>();
        value->kind = E::Kind::Null;
        value->location = node->location;
        node->expression = std::move(value);
        return node;
    }

    auto node = std::make_unique<S>();
    node->kind = S::Kind::Expression;
    node->location = peek().location;
    node->expression = expression();
    return node;
}

    std::unique_ptr<E> Parser::binary(std::unique_ptr<E>a,const T&o,std::unique_ptr<E>b) {
        auto n=std::make_unique<E>();
        n->kind=E::Kind::Binary;
        n->location=o.location;
        n->value=o.lexeme;
        n->left=std::move(a);
        n->right=std::move(b);
        return n;
    }
    std::unique_ptr<E> Parser::expression() {
        return assignment();
    }
    std::unique_ptr<E> Parser::assignment() {
        auto a=logicalOr();
        if(match(K::Equal)||match(K::PlusEqual)||match(K::MinusEqual)||match(K::StarEqual)||match(K::SlashEqual)||match(K::PercentEqual)||match(K::PowerEqual)||match(K::IntegerDivideEqual)||match(K::AmpersandEqual)||match(K::PipeEqual)||match(K::CaretEqual)||match(K::ShiftLeftEqual)||match(K::ShiftRightEqual)||match(K::ShiftRightUnsignedEqual)||match(K::NullCoalescingEqual)) {
            auto o=previous();
            auto b=assignment();
            auto n=std::make_unique<E>();
            n->kind=E::Kind::Assignment;
            n->location=o.location;
            n->value=o.lexeme;
            n->left=std::move(a);
            n->right=std::move(b);
            return n;
        }
        return a;
    }
    std::unique_ptr<E> Parser::logicalOr() {
        auto e=logicalXor();
        while(match(K::OrOr)||(check(K::KwReserved)&&peek().lexeme=="or"&&(advance(),true))) {
            auto o=previous();
            e=binary(std::move(e),o,logicalXor());
        }
        return e;
    }
    std::unique_ptr<E> Parser::logicalXor() {
        auto e=logicalAnd();
        while(match(K::LogicalXor)) {
            auto o=previous();
            e=binary(std::move(e),o,logicalAnd());
        }
        return e;
    }
    std::unique_ptr<E> Parser::logicalAnd() {
        auto e=bitwiseOr();
        while(match(K::AndAnd)||(check(K::KwReserved)&&peek().lexeme=="and"&&(advance(),true))) {
            auto o=previous();
            e=binary(std::move(e),o,bitwiseOr());
        }
        return e;
    }
    std::unique_ptr<E> Parser::bitwiseOr() {
        auto e=bitwiseXor();
        while(match(K::Pipe)) {
            auto o=previous();
            e=binary(std::move(e),o,bitwiseXor());
        }
        return e;
    }
    std::unique_ptr<E> Parser::bitwiseXor() {
        auto e=bitwiseAnd();
        while(match(K::Caret)) {
            auto o=previous();
            e=binary(std::move(e),o,bitwiseAnd());
        }
        return e;
    }
    std::unique_ptr<E> Parser::bitwiseAnd() {
        auto e=equality();
        while(match(K::Ampersand)) {
            auto o=previous();
            e=binary(std::move(e),o,equality());
        }
        return e;
    }
    std::unique_ptr<E> Parser::equality() {
        auto e=comparison();
        while(match(K::EqualEqual)||match(K::BangEqual)) {
            auto o=previous();
            e=binary(std::move(e),o,comparison());
        }
        return e;
    }
    std::unique_ptr<E> Parser::comparison() {
        auto e=shift();
        while(match(K::Less)||match(K::LessEqual)||match(K::Greater)||match(K::GreaterEqual)||match(K::Spaceship)||
              (check(K::KwReserved) && (peek().lexeme == "is" || peek().lexeme == "as") && (advance(), true))) {
            auto o=previous();
            e=binary(std::move(e),o,term());
        }
        return e;
    }
    std::unique_ptr<E> Parser::shift() {
        auto e=term();
        while(match(K::ShiftLeft)||match(K::ShiftRight)||match(K::ShiftRightUnsigned)) {
            auto o=previous();
            e=binary(std::move(e),o,term());
        }
        return e;
    }
    std::unique_ptr<E> Parser::term() {
        auto e=factor();
        while(match(K::Plus)||match(K::Minus)) {
            auto o=previous();
            e=binary(std::move(e),o,factor());
        }
        return e;
    }
    std::unique_ptr<E> Parser::factor() {
        auto e=unary();
        while(match(K::Star)||match(K::Slash)||match(K::Percent)||match(K::IntegerDivide)) {
            auto o=previous();
            e=binary(std::move(e),o,unary());
        }
        return e;
    }
    std::unique_ptr<E> Parser::unary() {
        if (match(K::Bang) || match(K::Minus)) {
            const auto operation = previous();
            auto node = std::make_unique<E>();
            node->kind = E::Kind::Unary;
            node->location = operation.location;
            node->value = operation.lexeme;
            node->right = unary();
            return node;
        }

        if (check(K::KwReserved)) {
            const std::string& keyword = peek().lexeme;
            const bool isPrefixOperator =
                keyword == "not" ||
                keyword == "await" ||
                keyword == "try" ||
                keyword == "cast" ||
                keyword == "throw";

            if (isPrefixOperator) {
                const auto operation = advance();
                auto node = std::make_unique<E>();
                node->kind = E::Kind::Unary;
                node->location = operation.location;
                node->value = operation.lexeme;
                node->right = unary();
                return node;
            }
        }

        return power();
    }
    std::unique_ptr<E> Parser::power() {
        auto e=postfix();
        if(match(K::Power)) { auto o=previous(); e=binary(std::move(e),o,unary()); }
        return e;
    }
    std::unique_ptr<E> Parser::postfix() {
        auto e=primary();
        for(; ; ) {
            if(match(K::LeftParen)) {
                auto c=std::make_unique<E>();
                c->kind=E::Kind::Call;
                c->location=previous().location;
                c->left=std::move(e);
                if(!check(K::RightParen)) {
                    do {
                        c->arguments.push_back(expression());
                    }
                    while(match(K::Comma));
                }
                consume(K::RightParen,"Expected ')' after arguments");
                e=std::move(c);
            }
            else if(match(K::Dot)) {
                auto m=std::make_unique<E>();
                m->kind=E::Kind::Member;
                m->location=previous().location;
                m->left=std::move(e);
                if(check(K::Identifier))m->value=advance().lexeme;
                else consume(K::Identifier,"Expected member name");
                e=std::move(m);
            }
            else if(match(K::LeftBracket)) {
                auto x=std::make_unique<E>();
                x->kind=E::Kind::Index;
                x->location=previous().location;
                x->left=std::move(e);
                x->right=expression();
                consume(K::RightBracket,"Expected ']'");
                e=std::move(x);
            }
            else break;
        }
        return e;
    }
    std::unique_ptr<E> Parser::primary() {
        auto t=peek();
        E::Kind k;
        switch(t.kind) {
            case K::Identifier:case K::KwSelf:case K::KwReserved:k=E::Kind::Identifier;
            break;
            case K::Integer:k=E::Kind::Integer;
            break;
            case K::Float:k=E::Kind::Float;
            break;
            case K::String:k=E::Kind::String;
            break;
            case K::KwTrue:case K::KwFalse:case K::Question:k=E::Kind::Boolean;
            break;
            case K::KwNull:k=E::Kind::Null;
            break;
            case K::LeftParen: {
                advance();
                auto n=std::make_unique<E>();
                n->kind=E::Kind::Group;
                n->location=t.location;
                n->left=expression();
                consume(K::RightParen,"Expected ')'");
                return n;
            }
            case K::LeftBracket: {
                advance();
                auto n=std::make_unique<E>();
                n->kind=E::Kind::Array;
                n->location=t.location;
                if (!check(K::RightBracket)) {
                    do {
                        n->arguments.push_back(expression());
                    } while (match(K::Comma));
                }
                consume(K::RightBracket,"Expected ']' after array literal");
                return n;
            }
            case K::Error:report("Invalid lexer token '"+t.lexeme+"'");
            if(!atEnd())advance();
            break;
            default:report("Expected expression");
            if(!atEnd()&&!check(K::Newline)&&!check(K::Dedent))advance();
            break;
        }
        if(t.kind!=K::Identifier&&t.kind!=K::KwSelf&&t.kind!=K::KwReserved&&t.kind!=K::Integer&&t.kind!=K::Float&&t.kind!=K::String&&t.kind!=K::KwTrue&&t.kind!=K::KwFalse&&t.kind!=K::Question&&t.kind!=K::KwNull) {
            auto n=std::make_unique<E>();
            n->kind=E::Kind::Null;
            n->location=t.location;
            return n;
        }
        advance();
        auto n=std::make_unique<E>();
        n->kind=k;
        n->location=t.location;
        n->value=t.lexeme;
        return n;
    }
}