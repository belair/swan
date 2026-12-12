#include "basicc/Compiler.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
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
    assert(valid.statistics.hirNodeCount == valid.hirModule.nodes.size());
    assert(valid.statistics.thirNodeCount == valid.thirModule.nodes.size());
    assert(valid.thirModule.root == valid.hirModule.root);
    assert(valid.thirModule.nodes.size() == valid.hirModule.nodes.size());
    bool hasTypedFunction = false;
    for (const auto& node : valid.thirModule.nodes) {
        if (node.hasSymbol) hasTypedFunction = true;
    }
    assert(hasTypedFunction);
    assert(valid.hirModule.root != basicc::hir::InvalidNode);
    assert(basicc::hir::Verifier::verify(valid.hirModule).empty());
    assert(valid.statistics.functionCount > 0);
    assert(valid.statistics.hirOptimization.passesExecuted == 1);
    assert(valid.statistics.silDemandedValueCount > 0);
    assert(valid.statistics.silDemandReachableBlockCount > 0);
    assert(!valid.mirModule.functions.empty());
    assert(valid.statistics.mirBlockCount > 0);
    assert(valid.statistics.mirLocalCount > 0);
    assert(basicc::mir::Verifier::verify(valid.mirModule).empty());
    // CMM performs source planning before lexing, then verifies typed MIR
    // ownership/storage facts and materializes the runtime operations into IR.
    assert(valid.cmmPlan.ok());
    assert(valid.cmmPlan.analysis.functions.size() == valid.mirModule.functions.size());
    assert(valid.statistics.cmmOperationCount == valid.cmmPlan.operations.size());
    assert(valid.statistics.cmmBindingCount == 0);
    assert(valid.statistics.cmmPlannedOperationCount == 0);
    assert(basicc::ir::Verifier{}.verify(valid.module).empty());

    const std::string genericSource =
        "fn identity<T>(value T) -> T\n"
        "    return value\n"
        "fn main() -> int\n"
        "    let number int = identity(42)\n"
        "    let word String = identity(\"swan\")\n"
        "    return number\n";
    const basicc::CompilationResult genericResult =
        compiler.compile(genericSource, "generic.swan");
    if (!genericResult.ok()) {
        for (const auto& diagnostic : genericResult.diagnostics)
            std::cerr << diagnostic.message << "\n";
    }
    assert(genericResult.ok());
    assert(genericResult.statistics.thirGenericCallSiteCount == 2);
    assert(genericResult.statistics.thirUniqueSpecializationCount == 2);
    assert(genericResult.statistics.cmmBindingCount == 2);
    assert(genericResult.statistics.cmmPlannedOperationCount >= 4);
    assert(genericResult.statistics.cmmEscapeCount >= 1);

    const auto moduleRoot = std::filesystem::temp_directory_path() / "swan-module-resolution-test";
    std::filesystem::create_directories(moduleRoot);
    {
        std::ofstream helper(moduleRoot / "helper.swan", std::ios::binary);
        helper << "fn addOne(value Int) -> Int\n"
                  "    return value + 1\n";
    }
    basicc::CompilerOptions moduleOptions;
    moduleOptions.moduleSearchPaths.push_back(moduleRoot.string());
    basicc::Compiler moduleCompiler(moduleOptions);
    const auto importedModule = moduleCompiler.compile(
        "import helper\n"
        "fn main() -> Int\n"
        "    return helper.addOne(41)\n",
        "module-entry.swan"
    );
    if (!importedModule.ok()) {
        for (const auto& diagnostic : importedModule.diagnostics)
            std::cerr << diagnostic.filename << ": " << diagnostic.message << "\n";
    }
    assert(importedModule.ok());
    assert(importedModule.statistics.functionCount >= 2);
    std::filesystem::remove_all(moduleRoot);

#ifdef SWAN_TEST_STDLIB_DIR
    basicc::CompilerOptions mathOptions;
    mathOptions.moduleSearchPaths.push_back(SWAN_TEST_STDLIB_DIR);
    basicc::Compiler mathCompiler(mathOptions);
    const auto mathResult = mathCompiler.compile(
        "import math\n"
        "fn main() -> Int\n"
        "    return math.sum([1, 2, 3])\n",
        "math-entry.swan"
    );
    if (!mathResult.ok()) {
        for (const auto& diagnostic : mathResult.diagnostics)
            std::cerr << diagnostic.filename << ": " << diagnostic.message << "\n";
    }
    assert(mathResult.ok());

    const auto stdResult = mathCompiler.compile(
        "import std\n"
        "fn main()\n"
        "    std.println(\"Swan\")\n"
        "    std.assert(true)\n",
        "std-entry.swan"
    );
    if (!stdResult.ok()) {
        for (const auto& diagnostic : stdResult.diagnostics)
            std::cerr << diagnostic.filename << ": " << diagnostic.message << "\n";
    }
    assert(stdResult.ok());
#endif
    assert(genericResult.hirModule.root != basicc::hir::InvalidNode);
    assert(genericResult.thirModule.root != basicc::hir::InvalidNode);
    assert(genericResult.statistics.thirNodeCount == genericResult.statistics.hirNodeCount);
    bool hirHasGenericDeclaration = false;
    for (const auto& node : genericResult.hirModule.nodes) {
        if (node.kind == basicc::hir::NodeKind::Function &&
            node.name == "identity" && node.genericParameters.size() == 1)
            hirHasGenericDeclaration = true;
    }
    assert(hirHasGenericDeclaration);
    bool thirHasTypedGeneric = false;
    for (const auto& node : genericResult.thirModule.nodes) {
        if (node.hasSymbol && node.hasType) thirHasTypedGeneric = true;
    }
    assert(thirHasTypedGeneric);
    std::size_t genericTemplates = 0;
    std::size_t genericSpecializations = 0;
    for (const auto& function : genericResult.module.functions) {
        if (function.isGenericTemplate) ++genericTemplates;
        if (function.genericSpecializationOf != basicc::ir::InvalidSymbol)
            ++genericSpecializations;
    }
    assert(genericTemplates == 1);
    assert(genericSpecializations == 2);

    const std::string nestedGenericSource =
        "fn inner<U>(value U) -> U\n"
        "    return value\n"
        "fn outer<T>(value T) -> T\n"
        "    return inner(value)\n"
        "fn main() -> int\n"
        "    return outer(42)\n";
    const basicc::CompilationResult nestedGenericResult =
        compiler.compile(nestedGenericSource, "nested-generic.swan");
    assert(nestedGenericResult.ok());
    std::size_t nestedSpecializations = 0;
    for (const auto& function : nestedGenericResult.module.functions) {
        if (function.genericSpecializationOf != basicc::ir::InvalidSymbol)
            ++nestedSpecializations;
    }
    assert(nestedSpecializations == 2);

    const std::string validTraitSource =
        "fn constrained<T is Comparable & Hashable>(value T) -> T\n"
        "    return value\n"
        "fn main() -> int\n"
        "    return constrained(42)\n";
    const auto validTraitResult = compiler.compile(validTraitSource, "valid-trait.swan");
    assert(validTraitResult.ok());

    const std::string invalidTraitSource =
        "fn numeric<T is Numeric>(value T) -> T\n"
        "    return value\n"
        "fn main() -> String\n"
        "    return numeric(\"not numeric\")\n";
    const auto invalidTraitResult = compiler.compile(invalidTraitSource, "invalid-trait.swan");
    assert(!invalidTraitResult.ok());
    assert(invalidTraitResult.diagnostics.front().stage ==
           basicc::CompilationStage::TraitResolution);

    const std::string userTraitSource =
        "trait Printable\n"
        "    fn display(value Player) -> String\n"
        "struct Player\n"
        "    health int\n"
        "impl Printable for Player\n"
        "    fn display(value Player) -> String\n"
        "        return \"player\"\n"
        "fn preserve<T is Printable>(value T) -> T\n"
        "    return value\n"
        "fn main() -> Player\n"
        "    return preserve(Player(0))\n";
    const auto userTraitResult = compiler.compile(userTraitSource, "user-trait.swan");
    assert(userTraitResult.ok());
    bool hirHasTrait = false;
    bool hirHasImplementation = false;
    for (const auto& node : userTraitResult.hirModule.nodes) {
        hirHasTrait = hirHasTrait || node.kind == basicc::hir::NodeKind::Trait;
        hirHasImplementation = hirHasImplementation || node.kind == basicc::hir::NodeKind::Impl;
    }
    assert(hirHasTrait && hirHasImplementation);

    const std::string incompleteTraitSource =
        "trait Printable\n"
        "    fn display(value Player) -> String\n"
        "struct Player\n"
        "    health int\n"
        "impl Printable for Player\n"
        "    pass\n"
        "fn preserve<T is Printable>(value T) -> T\n"
        "    return value\n"
        "fn main() -> Player\n"
        "    return preserve(Player(0))\n";
    const auto incompleteTraitResult =
        compiler.compile(incompleteTraitSource, "incomplete-trait.swan");
    assert(!incompleteTraitResult.ok());
    assert(incompleteTraitResult.diagnostics.front().stage ==
           basicc::CompilationStage::TraitResolution);

    const std::string unknownTraitSource =
        "fn custom<T is MadeUp>(value T) -> T\n"
        "    return value\n"
        "fn main() -> int\n"
        "    return custom(1)\n";
    const auto unknownTraitResult = compiler.compile(unknownTraitSource, "unknown-trait.swan");
    assert(!unknownTraitResult.ok());
    assert(unknownTraitResult.diagnostics.front().stage ==
           basicc::CompilationStage::TraitResolution);

    const std::string lexicalError =
        "let value = \"unterminated\n";

    const basicc::CompilationResult invalidLexical =
        compiler.compile(lexicalError, "invalid-lexical.swan");

    assert(!invalidLexical.ok());
    assert(!invalidLexical.diagnostics.empty());
    // CMM runs before the regular lexer and owns malformed quoted spans
    // encountered while scanning raw source.
    assert(invalidLexical.diagnostics.front().stage ==
           basicc::CompilationStage::CMMPreprocessing);
    assert(invalidLexical.diagnostics.front().location.line == 1);
    assert(invalidLexical.diagnostics.front().location.column == 13);

    const std::string multilineLexicalError =
        "let first = 1\r\nlet broken = \"unterminated\n";
    const auto invalidMultiline =
        compiler.compile(multilineLexicalError, "invalid-multiline.swan");
    assert(!invalidMultiline.ok());
    assert(invalidMultiline.diagnostics.front().stage ==
           basicc::CompilationStage::CMMPreprocessing);
    assert(invalidMultiline.diagnostics.front().location.line == 2);
    assert(invalidMultiline.diagnostics.front().location.column == 14);

    const std::string semanticError =
        "let value MissingType = 1\n";

    const basicc::CompilationResult invalidSemantic =
        compiler.compile(semanticError, "invalid-semantic.swan");

    assert(!invalidSemantic.ok());
    assert(!invalidSemantic.diagnostics.empty());
    assert(invalidSemantic.diagnostics.front().stage ==
           basicc::CompilationStage::SemanticAnalysis);

    const std::string macroSource =
        "macro identity($value)\n"
        "    $value\n"
        "fn main() -> int\n"
        "    return identity!(42)\n";
    const auto macroResult = compiler.compile(macroSource, "macro.swan");
    assert(macroResult.ok());
    assert(macroResult.statistics.functionCount == 1);

    const std::string invalidMacroSource =
        "macro identity($value)\n"
        "    $value\n"
        "fn main() -> int\n"
        "    return identity!()\n";
    const auto invalidMacroResult =
        compiler.compile(invalidMacroSource, "invalid-macro.swan");
    assert(!invalidMacroResult.ok());
    assert(invalidMacroResult.diagnostics.front().stage ==
           basicc::CompilationStage::MacroExpansion);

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
