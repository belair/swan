#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>

namespace {

void printLexicalDiagnostics(const basicc::LexResult& result,
                             const std::string& fallbackFilename) {
    for (const auto& error : result.errors) {
        const std::string& filename =
            error.filename.empty() ? fallbackFilename : error.filename;
        std::cerr << filename << ':' << error.location.line << ':'
                  << error.location.column << ": error: " << error.message
                  << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: bac-check <source.bac>\n";
        return 2;
    }

    const std::string filename = argv[1];
    std::ifstream input(filename, std::ios::binary);
    if (!input) {
        std::cerr << "bac-check: cannot open '" << filename << "'\n";
        return 2;
    }

    const std::string source((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());

    basicc::Lexer lexer(source, filename);
    auto lexed = lexer.tokenize();
    if (!lexed.ok()) {
        printLexicalDiagnostics(lexed, filename);
        return 1;
    }

    basicc::parser::Parser parser(std::move(lexed.tokens));
    auto parsed = parser.parse();
    for (const auto& diagnostic : parsed.diagnostics) {
        std::cerr << filename << ':' << diagnostic.location.line << ':'
                  << diagnostic.location.column << ": error: "
                  << diagnostic.message << '\n';
    }

    if (!parsed.ok()) {
        return 1;
    }

    std::cout << filename << ": syntax OK ("
              << parsed.program.statements.size()
              << " top-level statements)\n";
    return 0;
}
