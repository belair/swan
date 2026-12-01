#include "basicc/Compiler.hpp"

#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"
#include "basicc/semantic/TraitResolution.hpp"
#include "basicc/pipeline/Stages.hpp"

#include <utility>

namespace basicc {

Compiler::Compiler(CompilerOptions options)
    : options_(std::move(options)) {}

CompilationResult Compiler::compile(
    const std::string& source,
    const std::string& filename
) const {
    CompilationResult result;

    Lexer lexer(source, filename);
    LexResult lexed = lexer.tokenize();
    result.statistics.tokenCount = lexed.tokens.size();

    if (!lexed.ok()) {
        for (const LexError& error : lexed.errors) {
            result.diagnostics.push_back({
                CompilationStage::Lexing,
                error.filename.empty() ? filename : error.filename,
                error.message,
                error.location
            });
        }

        return result;
    }

    parser::Parser parser(std::move(lexed.tokens));
    parser::ParseResult parsed = parser.parse();

    if (!parsed.ok()) {
        for (const parser::Diagnostic& diagnostic : parsed.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::Parsing,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }

        return result;
    }

    result.statistics.topLevelStatementCount =
        parsed.program.statements.size();

    semantic::SemanticAnalyzer analyzer;
    semantic::AnalysisResult analyzed = analyzer.analyze(parsed);

    if (!analyzed.ok()) {
        for (const semantic::Diagnostic& diagnostic : analyzed.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::SemanticAnalysis,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }

        return result;
    }

    const semantic::TraitResolutionResult traits =
        semantic::TraitResolver::run(analyzed.model);
    if (!traits.ok()) {
        for (const auto& diagnostic : traits.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::TraitResolution,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        return result;
    }

    result.statistics.symbolCount = analyzed.model.symbols.size();

    ir::IRGenerator generator;
    ir::GenerationResult generated =
        generator.generate(parsed.program, analyzed);

    if (!generated.ok()) {
        for (const ir::Diagnostic& diagnostic : generated.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::IRGeneration,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }

        return result;
    }

    result.module = std::move(generated.module);

    const pipeline::StageResult monomorphized =
        monomorphization::Specializer::run(result.module);
    if (monomorphized.state != pipeline::StageState::Implemented) {
        for (const std::string& diagnostic : monomorphized.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::Monomorphization,
                filename,
                diagnostic,
                {}
            });
        }
        result.module = ir::Module{};
        return result;
    }

    if (options_.verifyIR) {
        ir::Verifier verifier;
        const std::vector<ir::Diagnostic> verification =
            verifier.verify(result.module);

        if (!verification.empty()) {
            for (const ir::Diagnostic& diagnostic : verification) {
                result.diagnostics.push_back({
                    CompilationStage::IRVerification,
                    filename,
                    diagnostic.message,
                    diagnostic.location
                });
            }

            result.module = ir::Module{};
            return result;
        }
    }

    ir::Optimizer optimizer;
    // The explicit pre-optimization verification above already validates
    // this exact module. Do not pay for the optimizer's input verification a
    // second time; retain optimizer-side verification when the pipeline check
    // is disabled.
    ir::OptimizationResult optimized = optimizer.optimize(
        result.module,
        options_.optimizationLevel,
        !options_.verifyIR
    );

    result.statistics.optimization = optimized.statistics;

    if (!optimized.ok()) {
        for (const ir::Diagnostic& diagnostic : optimized.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::Optimization,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }

        result.module = ir::Module{};
        return result;
    }

    result.statistics.functionCount = result.module.functions.size();

    return result;
}

const char* compilationStageName(CompilationStage stage) noexcept {
    switch (stage) {
    case CompilationStage::Lexing:
        return "lexing";
    case CompilationStage::Parsing:
        return "parsing";
    case CompilationStage::SemanticAnalysis:
        return "semantic analysis";
    case CompilationStage::TraitResolution:
        return "trait resolution";
    case CompilationStage::IRGeneration:
        return "IR generation";
    case CompilationStage::Monomorphization:
        return "monomorphization";
    case CompilationStage::IRVerification:
        return "IR verification";
    case CompilationStage::Optimization:
        return "optimization";
    }

    return "unknown";
}

} // namespace basicc
