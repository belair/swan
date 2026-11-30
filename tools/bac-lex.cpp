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
              "Tokenize a Basic-C source file and print its token stream.\n";
}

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
    if (argc != 2) {
        printUsage(std::cerr);
        return 2;
    }

    const std::string filename = argv[1];
    if (!filename.empty() && filename.front() == '-') {
        std::cerr << "bac-lex: unexpected option '" << filename << "'\n";
        printUsage(std::cerr);
        return 2;
    }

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
        if (!token.lexeme.empty()) {
            std::cout << "  ";
            printEscaped(token.lexeme);
        }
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
