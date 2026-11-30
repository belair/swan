#include "basicc/Lexer.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifndef BASIC_C_VERSION
#define BASIC_C_VERSION "dev"
#endif

namespace {
void printEscaped(const std::string& value) {
    constexpr char hex[] = "0123456789ABCDEF";
    for (const unsigned char c : value) {
        switch (c) {
            case '\n': std::cout << "\\n"; break;
            case '\r': std::cout << "\\r"; break;
            case '\t': std::cout << "\\t"; break;
            case '\0': std::cout << "\\0"; break;
            case '\\': std::cout << "\\\\"; break;
            default:
                if (c < 0x20 || c == 0x7f)
                    std::cout << "\\x" << hex[c >> 4] << hex[c & 0x0f];
                else
                    std::cout << static_cast<char>(c);
                break;
        }
    }
}

void printUsage(std::ostream& output) {
    output << "Basic-C lexer " << BASIC_C_VERSION << "\n"
           << "Tokenize a Basic-C source file and print its token stream.\n"
           << "Usage: bac-lex <source.bac>\n"
           << "       bac-lex --help\n"
           << "       bac-lex --version\n";
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--version") {
        std::cout << "bac-lex " << BASIC_C_VERSION << '\n';
        return 0;
    }
    if (argc == 2 && (std::string(argv[1]) == "--help" ||
                      std::string(argv[1]) == "-h")) {
        printUsage(std::cout);
        return 0;
    }
    if (argc != 2) {
        printUsage(std::cerr);
        return 2;
    }
    if (argv[1][0] == '-') {
        std::cerr << "bac-lex: unknown option '" << argv[1] << "'\\n";
        printUsage(std::cerr);
        return 2;
    }

    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
        std::cerr << "bac-lex: cannot open '" << argv[1] << "'\n";
        return 2;
    }

    const std::string source((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
    if (input.bad()) {
        std::cerr << "bac-lex: failed while reading '" << argv[1] << "'\n";
        return 2;
    }

    basicc::Lexer lexer(source, argv[1]);
    const basicc::LexResult result = lexer.tokenize();

    for (const auto& token : result.tokens) {
        std::cout << token.location.line << ':' << token.location.column
                  << "  " << basicc::tokenKindName(token.kind);
        if (!token.lexeme.empty()) {
            std::cout << "  ";
            printEscaped(token.lexeme);
        }
        std::cout << '\n';
    }

    for (const auto& error : result.errors) {
        std::cerr << (error.filename.empty() ? argv[1] : error.filename)
                  << ':' << error.location.line << ':' << error.location.column
                  << ": lexer error: " << error.message << '\n';
    }
    return result.ok() ? 0 : 1;
}
