#include "basicc/Compiler.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifndef BASIC_C_VERSION
#define BASIC_C_VERSION "0.1.0"
#endif

namespace {

void printUsage(std::ostream& output) {
    output << "Usage: bac-check [--help] [--version] <source.bac>...\n"
              "Run the Basic-C frontend, semantic analysis, IR generation, "
              "verification, and optimization.\n";
}

int checkFile(const std::string& filename) {
    std::ifstream input(filename, std::ios::binary);

    if (!input) {
        std::cerr << "bac-check: cannot open '" << filename << "'\n";
        return 2;
    }

    const std::string source(
        (std::istreambuf_iterator<char>(input)),
        std::istreambuf_iterator<char>()
    );

    basicc::Compiler compiler;
    const basicc::CompilationResult result =
        compiler.compile(source, filename);

    for (const basicc::CompilerDiagnostic& diagnostic : result.diagnostics) {
        std::cerr << filename << ':' << diagnostic.location.line << ':'
                  << diagnostic.location.column << ": error: ["
                  << basicc::compilationStageName(diagnostic.stage) << "]: "
                  << diagnostic.message << '\n';
    }

    if (!result.ok()) {
        return 1;
    }

    std::cout << filename << ": compiler pipeline OK ("
              << result.statistics.tokenCount << " tokens, "
              << result.statistics.topLevelStatementCount
              << " top-level statements, "
              << result.statistics.symbolCount << " symbols, "
              << result.statistics.functionCount << " IR functions, "
              << result.statistics.optimization.blocksRemoved
              << " unreachable blocks removed, "
              << result.statistics.optimization.instructionsRemoved
              << " dead instructions removed)\n";

    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 &&
        (std::string(argv[1]) == "--help" ||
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

    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];

        if (argument == "--help" ||
            argument == "-h" ||
            argument == "--version" ||
            (!argument.empty() && argument.front() == '-')) {
            std::cerr << "bac-check: unexpected option '"
                      << argument << "'\n";
            printUsage(std::cerr);
            return 2;
        }

        const int fileResult = checkFile(argument);

        if (fileResult == 2) {
            result = 2;
        } else if (fileResult == 1 && result == 0) {
            result = 1;
        }
    }

    return result;
}
