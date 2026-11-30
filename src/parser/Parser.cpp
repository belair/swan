#include "basicc/parser/Parser.hpp"
#include <sstream>
#include <utility>
namespace basicc::parser  {
    using K=TokenKind;
    using T=Token;
    using E=ast::Expr;
    using S=ast::Stmt;
    Parser::Parser(std::vector<T> t):tokens_(std::move(t)) {
        if(tokens_.empty()||tokens_.back().kind!=K::EndOfFile) {
            T e;
            e.kind=K::EndOfFile;
            if(!tokens_.empty())e.location=tokens_.back().location;
            tokens_.push_back(e);
        }
    }
    const T& Parser::peek(std::size_t n)const {
        auto i=current_+n;
        return tokens_[i<tokens_.size()?i:tokens_.size()-1];
    }
    const T& Parser::previous()const {
        return tokens_[current_?current_-1:0];
    }
    bool Parser::atEnd()const {
        return check(K::EndOfFile);
    }
    bool Parser::check(K k)const {
        return peek().kind==k;
    }
    bool Parser::match(K k) {
        if(!check(k))return false;
        advance();
        return true;
    }
    const T& Parser::advance() {
        if(!atEnd())++current_;
        return previous();
    }
    const T& Parser::consume(K k,const std::string&m) {
        if(check(k))return advance();
        report(m);
        return peek();
    }
    void Parser::report(const std::string&m) {
        diagnostics_.push_back( {
            m,peek().location
        }
        );
    }
    void Parser::skipSeparators() {
        while(match(K::Newline)||match(K::Semicolon)) {
        }
    }
    void Parser::synchronize() {
        while(!atEnd()) {
            if(current_&&(previous().kind==K::Newline||previous().kind==K::Semicolon))return;
            switch(peek().kind) {
                case K::KwLet:case K::KwVar:case K::KwConst:case K::KwFn:case K::KwIf:case K::KwWhile:case K::KwFor:case K::KwReturn:return;
                default:advance();
            }
        }
    }
    ParseResult Parser::parse() {
        ast::Program p;
        skipSeparators();
        while(!atEnd()) {
            auto before=current_;
            auto n=declaration();
            if(n)p.statements.push_back(std::move(n));
            if(current_==before) {
                report("Parser made no progress");
                advance();
            }
            if(!diagnostics_.empty()&&!check(K::Newline)&&!check(K::Semicolon)&&!check(K::RightBrace)&&!atEnd())synchronize();
            skipSeparators();
        }
        return {
            std::move(p),std::move(diagnostics_)
        }
        ;
    }
    std::unique_ptr<S> Parser::declaration() {
        if(match(K::KwExtern)) {
            if(!match(K::KwFn)) {
                report("'extern' must be followed by 'fn'");
                synchronize();
                return nullptr;
            }
            return functionDeclaration(true);
        }
        if(match(K::KwLet)||match(K::KwVar)||match(K::KwConst))return variableDeclaration();
        if(match(K::KwFn)||match(K::KwFnThread))return functionDeclaration();
        if(match(K::KwImport))return simpleDeclaration(S::Kind::Import);
        if(match(K::KwExport))return simpleDeclaration(S::Kind::Export);
        if(match(K::KwType))return simpleDeclaration(S::Kind::Type);
        if(match(K::KwStruct))return simpleDeclaration(S::Kind::Struct);
        if(match(K::KwEnum))return simpleDeclaration(S::Kind::Enum);
        return statement();
    }
    std::unique_ptr<S> Parser::variableDeclaration() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Variable;
        n->location=previous().location;
        if(check(K::Identifier))n->name=advance().lexeme;
        else consume(K::Identifier,"Expected variable name");
        if(match(K::Colon)) {
            if(check(K::Identifier))n->annotation=advance().lexeme;
            else report("Expected type name");
        }
        if(match(K::Equal))n->expression=expression();
        else report("Expected '=' and initializer");
        return n;
    }
    std::unique_ptr<S> Parser::ifStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::If;
        n->location=previous().location;
        n->condition=expression();
        n->body=block();
        skipSeparators();
        if(match(K::KwElse)) {
            if(match(K::KwIf)) {
                auto nested=ifStatement();
                if(nested)n->alternative.push_back(std::move(nested));
            }
            else {
                consume(K::Colon,"Expected ':' after else");
                n->alternative=block();
            }
        }
        return n;
    }
    std::unique_ptr<S> Parser::guardStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Guard;
        n->location=previous().location;
        n->condition=expression();
        n->body=block();
        skipSeparators();
        if(match(K::KwElse)) {
            consume(K::Colon,"Expected ':' after else");
            n->alternative=block();
        }
        return n;
    }
    std::unique_ptr<S> Parser::matchStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Match;
        n->location=previous().location;
        n->expression=expression();
        consume(K::LeftBrace,"Expected '{' after match expression");
        skipSeparators();
        while(!atEnd()&&!check(K::RightBrace)) {
            auto arm=std::make_unique<S>();
            arm->kind=S::Kind::MatchArm;
            arm->location=peek().location;
            arm->pattern=expression();
            consume(K::FatArrow,"Expected '=>' after match pattern");
            if(check(K::LeftBrace)) {
                arm->body=block();
            } else {
                auto bodyStatement=statement();
                if(bodyStatement) arm->body.push_back(std::move(bodyStatement));
            }
            n->body.push_back(std::move(arm));
            skipSeparators();
            if(match(K::Comma)) skipSeparators();
        }
        consume(K::RightBrace,"Expected '}' after match arms");
        return n;
    }
    std::unique_ptr<S> Parser::whileStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::While;
        n->location=previous().location;
        n->condition=expression();
        n->body=block();
        return n;
    }
    std::unique_ptr<S> Parser::loopStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Loop;
        n->location=previous().location;
        n->body=block();
        return n;
    }
    std::unique_ptr<S> Parser::blockStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Block;
        n->location=previous().location;
        n->body=block();
        return n;
    }
    std::unique_ptr<S> Parser::forStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::For;
        n->location=previous().location;
        if(check(K::Identifier))n->name=advance().lexeme;
        else consume(K::Identifier,"Expected loop variable");
        if(match(K::KwIn)) {
            n->annotation="in";
            n->expression=expression();
        }
        else if(match(K::KwFrom)) {
            n->annotation="range";
            n->expression=expression();
            consume(K::KwUpto,"Expected 'upto' after range start");
            n->condition=expression();
        }
        else {
            report("Expected 'in' or 'from' after loop variable");
        }
        n->body=block();
        return n;
    }
    std::unique_ptr<S> Parser::functionDeclaration(bool ext) {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Function;
        n->location=previous().location;
        n->isExtern=ext;
        if(check(K::Identifier))n->name=advance().lexeme;
        else consume(K::Identifier,"Expected function name");
        consume(K::LeftParen,"Expected '('");
        if(!check(K::RightParen)) {
            do {
                if(check(K::Identifier)) {
                    auto p=advance().lexeme;
                    if(match(K::Colon)) {
                        if(check(K::Identifier))p+=":"+advance().lexeme;
                        else report("Expected parameter type");
                    }
                    n->parameters.push_back(p);
                }
                else {
                    consume(K::Identifier,"Expected parameter");
                    break;
                }
            }
            while(match(K::Comma));
        }
        consume(K::RightParen,"Expected ')'");
        if(match(K::Arrow)) {
            if(check(K::Identifier))n->annotation=advance().lexeme;
            else report("Expected return type after ->");
        }
        if(!ext)n->body=block();
        return n;
    }
    std::unique_ptr<S> Parser::returnStatement() {
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Return;
        n->location=previous().location;
        if(!check(K::Newline)&&!check(K::Semicolon)&&!check(K::RightBrace)&&!atEnd())n->expression=expression();
        return n;
    }
    std::unique_ptr<S> Parser::simpleDeclaration(S::Kind k) {
        auto n=std::make_unique<S>();
        n->kind=k;
        n->location=previous().location;
        if(check(K::Identifier)||check(K::String))n->name=advance().lexeme;
        else report("Expected declaration name");
        if(k==S::Kind::Import&&match(K::KwFrom)) {
            if(check(K::Identifier)||check(K::String))n->annotation=advance().lexeme;
            else report("Expected module name after 'from'");
        }
        else if(k==S::Kind::Type) {
            if(match(K::Equal))n->expression=expression();
            else report("Expected '=' and aliased type");
        }
        else if(k==S::Kind::Struct||k==S::Kind::Enum) {
            if(check(K::LeftBrace)) {
                const int previousMode=aggregateMode_;
                aggregateMode_=(k==S::Kind::Struct)?1:2;
                n->body=block();
                aggregateMode_=previousMode;
            }
        }
        return n;
    }
    std::vector<std::unique_ptr<S>> Parser::block() {
        std::vector<std::unique_ptr<S>> out;
        consume(K::LeftBrace,"Expected '{' to begin block");
        skipSeparators();
        while(!atEnd()&&!check(K::RightBrace)) {
            const auto before=current_;
            auto item=declaration();
            if(item) out.push_back(std::move(item));
            if(before==current_) {
                report("Could not parse block statement");
                advance();
            }
            skipSeparators();
        }
        consume(K::RightBrace,"Expected '}' to close block");
        return out;
    }
    std::unique_ptr<S> Parser::statement() {
        if(aggregateMode_==1&&check(K::Identifier)&&peek(1).kind==K::Colon) {
            auto n=std::make_unique<S>();
            n->kind=S::Kind::Field;
            n->location=peek().location;
            n->name=advance().lexeme;
            advance();
            if(check(K::Identifier))n->annotation=advance().lexeme;
            else report("Expected field type");
            if(match(K::Equal))n->expression=expression();
            return n;
        }
        if(aggregateMode_==2&&check(K::Identifier)) {
            auto n=std::make_unique<S>();
            n->kind=S::Kind::Variant;
            n->location=peek().location;
            n->name=advance().lexeme;
            return n;
        }
        if(match(K::KwIf))return ifStatement();
        if(match(K::KwGuard))return guardStatement();
        if(match(K::KwMatch))return matchStatement();
        if(match(K::KwWhile))return whileStatement();
        if(match(K::KwLoop))return loopStatement();
        if(match(K::KwBlock))return blockStatement();
        if(match(K::KwFor))return forStatement();
        if(match(K::KwReturn))return returnStatement();
        if(match(K::KwBreak)||match(K::KwContinue)) {
            auto n=std::make_unique<S>();
            n->kind=S::Kind::Expression;
            n->location=previous().location;
            auto e=std::make_unique<E>();
            e->kind=E::Kind::Identifier;
            e->location=previous().location;
            e->value=previous().lexeme;
            n->expression=std::move(e);
            return n;
        }
        auto n=std::make_unique<S>();
        n->kind=S::Kind::Expression;
        n->location=peek().location;
        n->expression=expression();
        return n;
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
        while(match(K::Less)||match(K::LessEqual)||match(K::Greater)||match(K::GreaterEqual)||match(K::Spaceship)) {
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
        if(match(K::Bang)||match(K::Minus)) {
            auto o=previous();
            auto n=std::make_unique<E>();
            n->kind=E::Kind::Unary;
            n->location=o.location;
            n->value=o.lexeme;
            n->right=unary();
            return n;
        }
        if(check(K::KwReserved)&&peek().lexeme=="not") { auto o=advance(); auto n=std::make_unique<E>(); n->kind=E::Kind::Unary; n->location=o.location; n->value=o.lexeme; n->right=unary(); return n; }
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
            case K::Identifier:case K::KwSelf:k=E::Kind::Identifier;
            break;
            case K::Integer:k=E::Kind::Integer;
            break;
            case K::Float:k=E::Kind::Float;
            break;
            case K::String:k=E::Kind::String;
            break;
            case K::KwTrue:case K::KwFalse:k=E::Kind::Boolean;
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
            case K::Error:report("Invalid lexer token '"+t.lexeme+"'");
            if(!atEnd())advance();
            break;
            default:report("Expected expression");
            if(!atEnd()&&!check(K::Newline)&&!check(K::Dedent))advance();
            break;
        }
        if(t.kind!=K::Identifier&&t.kind!=K::KwSelf&&t.kind!=K::Integer&&t.kind!=K::Float&&t.kind!=K::String&&t.kind!=K::KwTrue&&t.kind!=K::KwFalse&&t.kind!=K::KwNull) {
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
