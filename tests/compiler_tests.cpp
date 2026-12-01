#include "basicc/Compiler.hpp"

#include <cassert>
#include <string>

int main() {
    basicc::Compiler compiler;

    const std::string validSource =
        "fn main()\n"
        "    print(\"Hello, World!\")\n";

    const basicc::CompilationResult valid =
        compiler.compile(validSource, "valid.swan");

    assert(valid.ok());
    assert(valid.statistics.tokenCount > 0);
    assert(valid.statistics.topLevelStatementCount == 1);
    assert(valid.statistics.functionCount > 0);

    const std::string genericSource =
        "fn identity<T>(value T) -> T\n"
        "    return value\n"
        "fn main() -> int\n"
        "    let number int = identity(42)\n"
        "    let word String = identity(\\"swan\\")\n"
        "    return number\n";
    const basicc::CompilationResult genericResult =
        compiler.compile(genericSource, "generic.swan");
    assert(genericResult.ok());
    std::size_t genericTemplates = 0;
    std::size_t genericSpecializations = 0;
    for (const auto& function : genericResult.module.functions) {
        if (function.isGenericTemplate) ++genericTemplates;
        if (function.genericSpecializationOf != basicc::ir::InvalidSymbol)
            ++genericSpecializations;
    }
    assert(genericTemplates == 1);
    assert(genericSpecializations == 2);

    const std::string lexicalError =
        "let value = \"unterminated\n";

    const basicc::CompilationResult invalidLexical =
        compiler.compile(lexicalError, "invalid-lexical.swan");

    assert(!invalidLexical.ok());
    assert(!invalidLexical.diagnostics.empty());
    assert(invalidLexical.diagnostics.front().stage ==
           basicc::CompilationStage::Lexing);

    const std::string semanticError =
        "let value MissingType = 1\n";

    const basicc::CompilationResult invalidSemantic =
        compiler.compile(semanticError, "invalid-semantic.swan");

    assert(!invalidSemantic.ok());
    assert(!invalidSemantic.diagnostics.empty());
    assert(invalidSemantic.diagnostics.front().stage ==
           basicc::CompilationStage::SemanticAnalysis);

    basicc::CompilerOptions noOptimizationOptions;
    noOptimizationOptions.optimizationLevel =
        basicc::ir::OptimizationLevel::None;

    basicc::Compiler noOptimizationCompiler(noOptimizationOptions);
    const basicc::CompilationResult unoptimized =
        noOptimizationCompiler.compile(validSource, "unoptimized.swan");

    assert(unoptimized.ok());
    assert(unoptimized.statistics.optimization.instructionsRemoved == 0);

    return 0;
}
