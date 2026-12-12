#include "argonc/Lexer.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::string source;
    if (size != 0) source.assign(reinterpret_cast<const char*>(data), size);
    argonc::Lexer lexer(source, "<fuzz>");
    const argonc::LexResult result = lexer.tokenize();

    std::size_t eofCount = 0;
    std::size_t previousOffset = 0;
    for (const auto& token : result.tokens) {
        if (token.location.offset > source.size() ||
            token.endLocation.offset > source.size() ||
            token.endLocation.offset < token.location.offset ||
            token.location.offset < previousOffset) {
            __builtin_trap();
        }
        previousOffset = token.location.offset;
        eofCount += token.kind == argonc::TokenKind::EndOfFile;
    }
    if (result.tokens.empty() ||
        result.tokens.back().kind != argonc::TokenKind::EndOfFile ||
        eofCount != 1) {
        __builtin_trap();
    }

    for (const auto& diagnostic : result.errors) {
        if (diagnostic.location.offset > source.size() ||
            diagnostic.endLocation.offset > source.size() ||
            diagnostic.endLocation.offset < diagnostic.location.offset) {
            __builtin_trap();
        }
    }
    return 0;
}
