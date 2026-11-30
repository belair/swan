#include "basicc/Token.hpp"

namespace basicc {

std::string_view tokenKindName(TokenKind kind) noexcept {
    switch (kind) {
#define BASIC_C_TOKEN(name) case TokenKind::name: return #name
        BASIC_C_TOKEN(EndOfFile);
        BASIC_C_TOKEN(Error);
        BASIC_C_TOKEN(Newline);
        BASIC_C_TOKEN(Indent);
        BASIC_C_TOKEN(Dedent);
        BASIC_C_TOKEN(Identifier);
        BASIC_C_TOKEN(Integer);
        BASIC_C_TOKEN(Float);
        BASIC_C_TOKEN(String);
        BASIC_C_TOKEN(KwFn);
        BASIC_C_TOKEN(KwFnThread);
        BASIC_C_TOKEN(KwImport);
        BASIC_C_TOKEN(KwStruct);
        BASIC_C_TOKEN(KwEnum);
        BASIC_C_TOKEN(KwType);
        BASIC_C_TOKEN(KwExport);
        BASIC_C_TOKEN(KwLet);
        BASIC_C_TOKEN(KwVar);
        BASIC_C_TOKEN(KwConst);
        BASIC_C_TOKEN(KwExtern);
        BASIC_C_TOKEN(KwIf);
        BASIC_C_TOKEN(KwElse);
        BASIC_C_TOKEN(KwWhile);
        BASIC_C_TOKEN(KwFor);
        BASIC_C_TOKEN(KwIn);
        BASIC_C_TOKEN(KwLoop);
        BASIC_C_TOKEN(KwBlock);
        BASIC_C_TOKEN(KwGuard);
        BASIC_C_TOKEN(KwMatch);
        BASIC_C_TOKEN(KwReturn);
        BASIC_C_TOKEN(KwBreak);
        BASIC_C_TOKEN(KwContinue);
        BASIC_C_TOKEN(KwNull);
        BASIC_C_TOKEN(KwSelf);
        BASIC_C_TOKEN(KwTrue);
        BASIC_C_TOKEN(KwFalse);
        BASIC_C_TOKEN(KwFrom);
        BASIC_C_TOKEN(KwUpto);
        BASIC_C_TOKEN(Colon);
        BASIC_C_TOKEN(Comma);
        BASIC_C_TOKEN(Dot);
        BASIC_C_TOKEN(LeftParen);
        BASIC_C_TOKEN(RightParen);
        BASIC_C_TOKEN(LeftBracket);
        BASIC_C_TOKEN(RightBracket);
        BASIC_C_TOKEN(LeftBrace);
        BASIC_C_TOKEN(RightBrace);
        BASIC_C_TOKEN(Plus);
        BASIC_C_TOKEN(Minus);
        BASIC_C_TOKEN(Star);
        BASIC_C_TOKEN(Slash);
        BASIC_C_TOKEN(Percent);
        BASIC_C_TOKEN(Equal);
        BASIC_C_TOKEN(EqualEqual);
        BASIC_C_TOKEN(Bang);
        BASIC_C_TOKEN(BangEqual);
        BASIC_C_TOKEN(Less);
        BASIC_C_TOKEN(LessEqual);
        BASIC_C_TOKEN(Greater);
        BASIC_C_TOKEN(GreaterEqual);
        BASIC_C_TOKEN(AndAnd);
        BASIC_C_TOKEN(OrOr);
        BASIC_C_TOKEN(Arrow);
#undef BASIC_C_TOKEN
    }
    return "Unknown";
}

} // namespace basicc
