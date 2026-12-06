#include "basicc/Compiler.hpp"

#include "basicc/Lexer.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"
#include "basicc/semantic/TraitResolution.hpp"
#include "basicc/semantic/MacroExpansion.hpp"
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

    macro::Expander macroExpander;
    macro::ExpansionResult expanded = macroExpander.expand(lexed.tokens);
    if (!expanded.ok()) {
        for (const macro::Diagnostic& diagnostic : expanded.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::MacroExpansion,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        return result;
    }

    parser::Parser parser(std::move(expanded.tokens));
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

    result.statistics.topLevelStatementCount = parsed.program.statements.size();

    // Keep a validated, source-oriented HIR artifact for subsequent typed
    // lowering passes while the existing backend continues consuming IR.
    hir::LoweringResult lowered = hir::Lowering::run(parsed.program);
    if (!lowered.ok()) {
        for (const hir::Diagnostic& diagnostic : lowered.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::HIRLowering,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        return result;
    }
    result.hirModule = std::move(lowered.module);
    result.statistics.hirNodeCount = result.hirModule.nodes.size();

    const auto hirErrors = hir::Verifier::verify(result.hirModule);
    if (!hirErrors.empty()) {
        for (const hir::Diagnostic& diagnostic : hirErrors) {
            result.diagnostics.push_back({
                CompilationStage::HIRVerification,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        result.hirModule = hir::Module{};
        return result;
    }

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

    thir::LoweringResult typed = thir::Lowering::run(parsed.program, analyzed.model);
    if (!typed.ok()) {
        for (const thir::Diagnostic& diagnostic : typed.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::THIRLowering,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        return result;
    }
    result.thirModule = std::move(typed.module);
    result.statistics.thirNodeCount = result.thirModule.nodes.size();

    const auto thirErrors = thir::Verifier::verify(result.thirModule, analyzed.model);
    if (!thirErrors.empty()) {
        for (const thir::Diagnostic& diagnostic : thirErrors) {
            result.diagnostics.push_back({
                CompilationStage::THIRVerification,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        result.thirModule = thir::Module{};
        return result;
    }

    ir::IRGenerator generator;
    ir::GenerationResult generated = generator.generate(parsed.program, analyzed);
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
        const std::vector<ir::Diagnostic> verification = verifier.verify(result.module);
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
    ir::OptimizationResult optimized = optimizer.optimize(
        result.module, options_.optimizationLevel, !options_.verifyIR);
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

    mir::LoweringResult mirBuilt = mir::Construction::run(result.module);
    if (!mirBuilt.ok()) {
        for (const mir::Diagnostic& diagnostic : mirBuilt.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::MIRConstruction,
                filename,
                diagnostic.message,
                {}
            });
        }
        result.module = ir::Module{};
        return result;
    }
    result.mirModule = std::move(mirBuilt.module);

    if (options_.verifyIR) {
        const std::vector<mir::Diagnostic> mirErrors = mir::Verifier::verify(result.mirModule);
        if (!mirErrors.empty()) {
            for (const mir::Diagnostic& diagnostic : mirErrors) {
                result.diagnostics.push_back({
                    CompilationStage::MIRVerification,
                    filename,
                    diagnostic.message,
                    {}
                });
            }
            result.mirModule = mir::Module{};
            return result;
        }
    }

    mir::OptimizationResult mirOptimized = mir::Optimizer::run(
        result.mirModule, options_.verifyIR);
    if (!mirOptimized.ok()) {
        for (const mir::Diagnostic& diagnostic : mirOptimized.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::MIROptimization,
                filename,
                diagnostic.message,
                {}
            });
        }
        result.mirModule = mir::Module{};
        return result;
    }
    for (const auto& function : result.mirModule.functions) {
        result.statistics.mirLocalCount += function.locals.size();
        result.statistics.mirBlockCount += function.blocks.size();
    }

    result.cmmPlan = cmm::Pipeline::run(result.mirModule);
    if (!result.cmmPlan.ok()) {
        for (const cmm::Diagnostic& diagnostic : result.cmmPlan.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::CMMPlanning,
                filename,
                diagnostic.message,
                {}
            });
        }
        result.mirModule = mir::Module{};
        result.cmmPlan = cmm::Plan{};
        return result;
    }
    result.statistics.cmmOperationCount = result.cmmPlan.operations.size();
    const auto cmmLowered = cmm::Lowering::apply(result.mirModule, result.cmmPlan, result.module);
    if (!cmmLowered.ok()) {
        for (const cmm::Diagnostic& diagnostic : cmmLowered.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::CMMLowering,
                filename,
                diagnostic.message,
                {}
            });
        }
        result.mirModule = mir::Module{};
        result.cmmPlan = cmm::Plan{};
        return result;
    }
    for (const auto& operation : result.cmmPlan.operations) {
        if (operation.kind == cmm::InternalOperationKind::Retain ||
            operation.kind == cmm::InternalOperationKind::Release ||
            operation.kind == cmm::InternalOperationKind::Destroy)
            ++result.statistics.cmmRuntimeCallCount;
    }
    for (const auto& function : result.cmmPlan.analysis.functions) {
        result.statistics.stackFrameBytes += function.stackSize;
        result.statistics.asyncFrameBytes += function.asyncFrameSize;
    }
    return result;
}

const char* compilationStageName(CompilationStage stage) noexcept {
    switch (stage) {
    case CompilationStage::Lexing: return "lexing";
    case CompilationStage::MacroExpansion: return "macro expansion";
    case CompilationStage::Parsing: return "parsing";
    case CompilationStage::HIRLowering: return "HIR lowering";
    case CompilationStage::HIRVerification: return "HIR verification";
    case CompilationStage::SemanticAnalysis: return "semantic analysis";
    case CompilationStage::THIRLowering: return "THIR lowering";
    case CompilationStage::THIRVerification: return "THIR verification";
    case CompilationStage::TraitResolution: return "trait resolution";
    case CompilationStage::IRGeneration: return "IR generation";
    case CompilationStage::Monomorphization: return "monomorphization";
    case CompilationStage::IRVerification: return "IR verification";
    case CompilationStage::Optimization: return "optimization";
    case CompilationStage::MIRConstruction: return "MIR construction";
    case CompilationStage::MIRVerification: return "MIR verification";
    case CompilationStage::MIROptimization: return "MIR optimization";
    case CompilationStage::CMMAnalysis: return "CMM analysis";
    case CompilationStage::CMMPlanning: return "CMM planning";
    case CompilationStage::CMMVerification: return "CMM verification";
    case CompilationStage::CMMLowering: return "CMM runtime lowering";
    }
    return "unknown";
}

} // namespace basicc
