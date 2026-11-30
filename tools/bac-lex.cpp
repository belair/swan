#include "basicc/Lexer.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifndef BASIC_C_VERSION
#define BASIC_C_VERSION "0.1.0"
#endif

namespace {

void printUsage(std::ostream& output) {
    output << "Usage: bac-lex [--help] [--version] <source.bac>\n"
              "Print the tokens produced by the Basic-C lexer.\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && (std::string(argv[1]) == "--help" ||
                      std::string(argv[1]) == "-h")) {
        printUsage(std::cout);
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--version") {
        std::cout << "bac-lex " << BASIC_C_VERSION << '\n';
        return 0;
    }
    if (argc != 2 || argv[1][0] == '-') {
        printUsage(std::cerr);
        return 2;
    }

    const std::string filename = argv[1];
    std::ifstream input(filename, std::ios::binary);
    if (!input) {
        std::cerr << "bac-lex: cannot open '" << filename << "'\n";
        return 2;
    }

    const std::string source((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
    basicc::Lexer lexer(source, filename);
    const basicc::LexResult result = lexer.tokenize();

    for (const auto& token : result.tokens) {
        std::cout << token.location.line << ':' << token.location.column
                  << "  " << basicc::tokenKindName(token.kind);
        if (!token.lexeme.empty()) std::cout << "  " << token.lexeme;
        std::cout << '\n';
    }

    for (const auto& error : result.errors) {
        const std::string& errorFilename =
            error.filename.empty() ? filename : error.filename;
        std::cerr << errorFilename << ':' << error.location.line << ':'
                  << error.location.column << ": lexer error: "
                  << error.message << '\n';
    }
    return result.ok() ? 0 : 1;
}
