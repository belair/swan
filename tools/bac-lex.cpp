#include "basicc/Lexer.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: bac-lex <source.bac>\n";
        return 2;
    }

    std::ifstream input(argv[1]);
    if (!input) {
        std::cerr << "bac-lex: cannot open '" << argv[1] << "'\n";
        return 2;
    }

    const std::string source((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
    basicc::Lexer lexer(source, argv[1]);
    const basicc::LexResult result = lexer.tokenize();

    for (const auto& token : result.tokens) {
        std::cout << token.location.line << ':' << token.location.column
                  << "  " << basicc::tokenKindName(token.kind);
        if (!token.lexeme.empty()) std::cout << "  " << token.lexeme;
        std::cout << '\n';
    }

    for (const auto& error : result.errors) {
        std::cerr << (error.filename.empty() ? argv[1] : error.filename) << ':' << error.location.line << ':'
                  << error.location.column << ": lexer error: "
                  << error.message << '\n';
    }
    return result.ok() ? 0 : 1;
}
