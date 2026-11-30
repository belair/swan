#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>

#ifndef BASIC_C_VERSION
#define BASIC_C_VERSION "0.1.0"
#endif

namespace {

void printUsage(std::ostream& output) {
    output << "Usage: bac-check [--help] [--version] <source.bac>...\n"
              "Parse and semantically analyze one or more Basic-C source files.\n";
}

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

int checkFile(const std::string& filename) {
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

    if (!parsed.ok()) return 1;

    basicc::semantic::SemanticAnalyzer analyzer;
    auto analyzed = analyzer.analyze(parsed.program);
    for (const auto& diagnostic : analyzed.diagnostics) {
        std::cerr << filename << ':' << diagnostic.location.line << ':'
                  << diagnostic.location.column << ": error: "
                  << diagnostic.message << '\n';
    }
    if (!analyzed.ok()) return 1;

    std::cout << filename << ": semantic OK ("
              << parsed.program.statements.size()
              << " top-level statements, " << analyzed.symbolsDeclared
              << " symbols, " << analyzed.scopesCreated << " scopes)\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && (std::string(argv[1]) == "--help" ||
                      std::string(argv[1]) == "-h")) {
        printUsage(std::cout);
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--version") {
        std::cout << "bac-check " << BASIC_C_VERSION << '\n';
        return 0;
    }
    if (argc < 2) {
        printUsage(std::cerr);
        return 2;
    }

    int result = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--help" || argument == "-h" ||
            argument == "--version" || (!argument.empty() && argument[0] == '-')) {
            std::cerr << "bac-check: unexpected option '" << argument << "'\n";
            printUsage(std::cerr);
            return 2;
        }

        const int fileResult = checkFile(argument);
        if (fileResult == 2) result = 2;
        else if (fileResult == 1 && result == 0) result = 1;
    }
    return result;
}
