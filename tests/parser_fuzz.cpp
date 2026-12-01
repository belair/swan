#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::string source;
    if (size != 0) source.assign(reinterpret_cast<const char*>(data), size);

    basicc::Lexer lexer(source, "<parser-fuzz>");
    auto lexed = lexer.tokenize();
    if (lexed.tokens.empty() ||
        lexed.tokens.back().kind != basicc::TokenKind::EndOfFile) {
        __builtin_trap();
    }

    basicc::parser::Parser parser(std::move(lexed.tokens));
    auto parsed = parser.parse();
    for (const auto& diagnostic : parsed.diagnostics) {
        if (diagnostic.location.offset > source.size()) {
            __builtin_trap();
        }
    }

    // A parser error may leave a partial AST for tooling, but every owned
    // statement and expression must remain safely destructible.
    return 0;
}
