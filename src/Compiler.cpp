#include "argonc/Compiler.hpp"

#include "argonc/Lexer.hpp"
#include "argonc/cmm/SourcePipeline.hpp"
#include "argonc/parser/Parser.hpp"
#include "argonc/semantic/SemanticAnalyzer.hpp"
#include "argonc/semantic/TraitResolution.hpp"
#include "argonc/semantic/MacroExpansion.hpp"
#include "argonc/pipeline/Stages.hpp"
#include "argonc/frontend/ModuleResolver.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace argonc {
namespace {

std::string normalizeImportName(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    std::size_t prefix = 0;
    while (prefix + 1 < name.size() && name[prefix] == '.' && name[prefix + 1] == '/')
        prefix += 2;
    if (prefix != 0) name.erase(0, prefix);
    if (name.size() >= 5 && name.compare(name.size() - 5, 5, ".argon") == 0)
        name.resize(name.size() - 5);
    return name;
}

std::optional<std::filesystem::path> locateModule(
    const std::string& moduleName,
    const std::filesystem::path& localRoot,
    const std::vector<std::filesystem::path>& globalRoots
) {
    std::string relative = normalizeImportName(moduleName);
    std::replace(relative.begin(), relative.end(), '.', '/');
    const std::filesystem::path modulePath(relative);
    std::filesystem::path fileCandidate = modulePath;
    fileCandidate += ".argon";
    const std::array<std::filesystem::path, 3> candidates{
        std::move(fileCandidate), modulePath / "mod.argon", modulePath / "main.argon"
    };

    const auto searchRoot = [&](const std::filesystem::path& root)
        -> std::optional<std::filesystem::path> {
        if (root.empty()) return std::nullopt;
        for (const auto& candidate : candidates) {
            const auto path = root / candidate;
            std::error_code error;
            if (std::filesystem::is_regular_file(path, error) && !error)
                return std::filesystem::weakly_canonical(path, error);
        }
        return std::nullopt;
    };

    if (auto local = searchRoot(localRoot)) return local;
    for (const auto& root : globalRoots) {
        if (auto found = searchRoot(root)) return found;
    }
    return std::nullopt;
}

struct LoadedSourceModule {
    frontend::ModuleId id{0};
    std::string name;
    std::string filename;
    ast::Program program;
};

SourceLocation sourceLocationAt(const std::string& source, std::size_t offset) {
    SourceLocation location;
    location.offset = std::min(offset, source.size());
    for (std::size_t index = 0; index < location.offset;) {
        if (source[index] == '\r') {
            ++location.line;
            location.column = 1;
            ++index;
            if (index < location.offset && source[index] == '\n') ++index;
        } else if (source[index] == '\n') {
            ++location.line;
            location.column = 1;
            ++index;
        } else {
            ++location.column;
            ++index;
        }
    }
    return location;
}

} // namespace

Compiler::Compiler(CompilerOptions options)
    : options_(std::move(options)) {}

CompilationResult Compiler::compile(
    const std::string& source,
    const std::string& filename
) const {
    CompilationResult result;
    // AST nodes use a per-compilation arena instead of one general-purpose
    // heap allocation per Expr/Stmt. All AST owners are local to this call.
    ast::Arena astArena;
    ast::ArenaScope astArenaScope(astArena);

    // Keep the lexer's owned source copy scoped to tokenization. Retaining it
    // until compile() returns needlessly overlaps it with every later IR stage.
    // CMM runs on raw source before the normal lexer.
    const cmm::source::Result cmmSource = cmm::source::Pipeline::run(source);
    result.statistics.cmmPlannedOperationCount += cmmSource.plannedOperations;
    result.statistics.cmmBindingCount += cmmSource.lifetimes.size();
    result.statistics.cmmEscapeCount += static_cast<std::size_t>(std::count_if(
        cmmSource.lifetimes.begin(), cmmSource.lifetimes.end(),
        [](const cmm::source::BindingLifetime& binding) { return binding.escapes; }
    ));
    if (!cmmSource.ok()) {
        for (const auto& diagnostic : cmmSource.diagnostics)
            result.diagnostics.push_back({CompilationStage::CMMPreprocessing, filename, diagnostic.message, sourceLocationAt(source, diagnostic.offset)});
        return result;
    }
    LexResult lexed;
    {
        Lexer lexer(cmmSource.source, filename, BorrowedSourceTag{});
        lexed = lexer.tokenize();
    }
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
    macro::ExpansionResult expanded = macroExpander.expand(std::move(lexed.tokens));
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

    frontend::SourceManager sourceManager;
    frontend::ModuleResolver moduleResolver(sourceManager);
    std::vector<LoadedSourceModule> loadedModules;
    loadedModules.reserve(16);
    std::unordered_map<std::string, frontend::ModuleId> moduleIds;
    moduleIds.reserve(16);
    std::vector<std::filesystem::path> globalSearchRoots;
    if (filename != "<memory>") {
        const auto parent = std::filesystem::path(filename).parent_path();
        if (!parent.empty()) globalSearchRoots.push_back(parent);
    }
    for (const auto& path : options_.moduleSearchPaths)
        if (!path.empty()) globalSearchRoots.emplace_back(path);
#ifdef ARGON_STDLIB_DIR
    globalSearchRoots.emplace_back(ARGON_STDLIB_DIR);
#endif
#ifdef ARGON_INSTALL_STDLIB_DIR
    globalSearchRoots.emplace_back(ARGON_INSTALL_STDLIB_DIR);
#endif

    // Compilation diagnostics use locations embedded in tokens/AST nodes. The
    // module resolver only needs the registered source name, not another copy
    // of the complete entry-file buffer.
    auto mainSourceId = sourceManager.addSource(filename, {});
    const frontend::ModuleId entryModule = moduleResolver.addModule(
        "__argon_entry__", mainSourceId, parsed.program
    );
    if (!entryModule) {
        result.diagnostics.push_back({
            CompilationStage::ModuleResolution, filename,
            "Unable to register the entry module", {}
        });
        return result;
    }
    moduleIds.emplace("__argon_entry__", entryModule);
    loadedModules.push_back({
        entryModule, "__argon_entry__", filename, std::move(parsed.program)
    });

    // Self-recursive generic lambda avoids std::function type erasure and
    // heap allocation in recursive import loading.
    const auto loadImports = [&](auto&& self, std::size_t moduleIndex) -> void {
        // AST statements are individually heap-owned; their addresses remain
        // stable if loadedModules grows while recursive imports are appended.
        // Keep pointers rather than copying every import spelling.
        // Keep a pointer to the AST's stable element buffer rather than
        // allocating a temporary vector of import pointers. Moving the owning
        // LoadedSourceModule during recursive growth preserves the inner
        // std::vector element buffer.
        const auto* statements =
            loadedModules[moduleIndex].program.statements.data();
        const std::size_t statementCount =
            loadedModules[moduleIndex].program.statements.size();
        const auto localRoot = std::filesystem::path(
            loadedModules[moduleIndex].filename
        ).parent_path();

        for (std::size_t statementIndex = 0;
             statementIndex < statementCount; ++statementIndex) {
            const auto& statement = statements[statementIndex];
            if (!statement || statement->kind != ast::Stmt::Kind::Import) continue;
            const ast::Stmt* rawImport = statement.get();
            const std::string importName = normalizeImportName(rawImport->name);
            if (importName.empty() || moduleIds.count(importName)) continue;
            const auto modulePath = locateModule(importName, localRoot, globalSearchRoots);
            if (!modulePath) continue; // ModuleResolver reports unresolved imports and their source locations.

            std::ifstream moduleInput(*modulePath, std::ios::binary);
            if (!moduleInput) continue;
            std::string moduleSource(
                (std::istreambuf_iterator<char>(moduleInput)),
                std::istreambuf_iterator<char>()
            );
            const std::string moduleFilename = modulePath->string();

            // Transfer the file buffer and release it as soon as tokenization ends.
            const cmm::source::Result moduleCmm = cmm::source::Pipeline::run(moduleSource);
            result.statistics.cmmPlannedOperationCount += moduleCmm.plannedOperations;
            result.statistics.cmmBindingCount += moduleCmm.lifetimes.size();
            result.statistics.cmmEscapeCount += static_cast<std::size_t>(std::count_if(
                moduleCmm.lifetimes.begin(), moduleCmm.lifetimes.end(),
                [](const cmm::source::BindingLifetime& binding) { return binding.escapes; }
            ));
            if (!moduleCmm.ok()) {
                for (const auto& diagnostic : moduleCmm.diagnostics)
                    result.diagnostics.push_back({CompilationStage::CMMPreprocessing, moduleFilename, diagnostic.message, sourceLocationAt(moduleSource, diagnostic.offset)});
                continue;
            }
            LexResult moduleLexed;
            {
                Lexer moduleLexer(moduleCmm.source, moduleFilename);
                moduleLexed = moduleLexer.tokenize();
            }
            result.statistics.tokenCount += moduleLexed.tokens.size();
            if (!moduleLexed.ok()) {
                for (const LexError& error : moduleLexed.errors) {
                    result.diagnostics.push_back({
                        CompilationStage::Lexing, moduleFilename,
                        error.message, error.location
                    });
                }
                continue;
            }
            macro::Expander moduleMacroExpander;
            auto moduleExpanded = moduleMacroExpander.expand(std::move(moduleLexed.tokens));
            if (!moduleExpanded.ok()) {
                for (const auto& diagnostic : moduleExpanded.diagnostics) {
                    result.diagnostics.push_back({
                        CompilationStage::MacroExpansion, moduleFilename,
                        diagnostic.message, diagnostic.location
                    });
                }
                continue;
            }
            parser::Parser moduleParser(std::move(moduleExpanded.tokens));
            auto moduleParsed = moduleParser.parse();
            if (!moduleParsed.ok()) {
                for (const auto& diagnostic : moduleParsed.diagnostics) {
                    result.diagnostics.push_back({
                        CompilationStage::Parsing, moduleFilename,
                        diagnostic.message, diagnostic.location
                    });
                }
                continue;
            }

            frontend::SourceFileId sourceId;
            if (const auto* existing = sourceManager.findSource(moduleFilename))
                sourceId = existing->id;
            else
                // The resolver needs the source identity/name; AST locations already
                // carry line and column data, so retaining every module's text here
                // would duplicate the lexer/AST working set for the whole compile.
                sourceId = sourceManager.addSource(moduleFilename, {});
            const auto moduleId = moduleResolver.addModule(
                importName, sourceId, moduleParsed.program
            );
            if (!moduleId) {
                result.diagnostics.push_back({
                    CompilationStage::ModuleResolution, moduleFilename,
                    "Unable to register imported module '" + importName + "'", {}
                });
                continue;
            }
            moduleIds.emplace(importName, moduleId);
            loadedModules.push_back({
                moduleId, importName, moduleFilename, std::move(moduleParsed.program)
            });
            self(self, loadedModules.size() - 1);
        }
    };
    loadImports(loadImports, 0);

    if (!result.diagnostics.empty()) return result;
    const auto resolution = moduleResolver.resolve("__argon_entry__");
    if (!resolution.ok) {
        for (const auto& diagnostic : resolution.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::ModuleResolution, filename, diagnostic, {}
            });
        }
        return result;
    }

    std::unordered_map<std::string, std::string> moduleAliases;
    std::unordered_map<std::string, std::unordered_set<std::string>> moduleSelections;
    std::unordered_set<std::string> wholeModuleImports;
    for (const auto& loaded : loadedModules) {
        for (const auto& statement : loaded.program.statements) {
            if (!statement || statement->kind != ast::Stmt::Kind::Import) continue;
            const std::string importedName = normalizeImportName(statement->name);
            if (statement->parameters.empty()) {
                wholeModuleImports.insert(importedName);
            } else {
                auto& selected = moduleSelections[importedName];
                for (const auto& name : statement->parameters)
                    selected.insert(name);
            }
            const std::string alias = statement->annotation.empty()
                ? importedName : statement->annotation;
            const auto inserted = moduleAliases.emplace(importedName, alias);
            if (!inserted.second && inserted.first->second != alias &&
                statement->parameters.empty()) {
                result.diagnostics.push_back({
                    CompilationStage::ModuleResolution, loaded.filename,
                    "Module '" + importedName + "' is imported with conflicting aliases",
                    statement->location
                });
            }
        }
    }
    if (!result.diagnostics.empty()) return result;

    ast::Program combinedProgram;
    std::size_t combinedStatementCapacity = 0;
    for (const auto& loaded : loadedModules)
        combinedStatementCapacity += loaded.program.statements.size();
    combinedProgram.statements.reserve(combinedStatementCapacity);

    // Module IDs are assigned densely in insertion order, and every
    // successfully registered module is appended to loadedModules in that
    // same order. Resolve dependency IDs directly instead of rescanning the
    // entire module vector for every dependency (quadratic on large graphs).
    for (const auto moduleId : resolution.dependencyOrder) {
        if (moduleId == 0 || static_cast<std::size_t>(moduleId) > loadedModules.size())
            continue;
        auto& loaded = loadedModules[static_cast<std::size_t>(moduleId) - 1];
        if (loaded.id != moduleId) continue;

        if (moduleId == entryModule) {
            for (auto& statement : loaded.program.statements) {
                if (!statement || statement->kind == ast::Stmt::Kind::Import) continue;
                combinedProgram.statements.push_back(std::move(statement));
            }
            continue;
        }

        const auto selectedModule = moduleSelections.find(loaded.name);
        if (selectedModule != moduleSelections.end() &&
            wholeModuleImports.count(loaded.name) == 0) {
            std::unordered_set<std::string> found;
            for (auto& statement : loaded.program.statements) {
                if (!statement || statement->kind == ast::Stmt::Kind::Import) continue;
                if (selectedModule->second.count(statement->name) == 0) continue;
                found.insert(statement->name);
                combinedProgram.statements.push_back(std::move(statement));
            }
            for (const auto& selectedName : selectedModule->second) {
                if (found.count(selectedName) != 0) continue;
                result.diagnostics.push_back({
                    CompilationStage::ModuleResolution, loaded.filename,
                    "Module '" + loaded.name + "' does not export '" + selectedName + "'",
                    {}
                });
            }
            continue;
        }

        auto moduleNamespace = std::make_unique<ast::Stmt>();
        moduleNamespace->kind = ast::Stmt::Kind::Namespace;
        const auto alias = moduleAliases.find(loaded.name);
        moduleNamespace->name = alias == moduleAliases.end()
            ? loaded.name : alias->second;
        if (!loaded.program.statements.empty() && loaded.program.statements.front())
            moduleNamespace->location = loaded.program.statements.front()->location;
        for (auto& statement : loaded.program.statements) {
            if (!statement || statement->kind == ast::Stmt::Kind::Import) continue;
            moduleNamespace->body.push_back(std::move(statement));
        }
        combinedProgram.statements.push_back(std::move(moduleNamespace));
    }

    if (!result.diagnostics.empty()) return result;

    // Keep a validated, source-oriented HIR artifact for subsequent typed
    // lowering passes while the existing backend continues consuming IR.
    hir::LoweringResult lowered = hir::Lowering::run(combinedProgram);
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

    const hir::OptimizationResult hirOptimized =
        hir::Optimizer::run(result.hirModule, options_.verifyIR);
    result.statistics.hirOptimization = hirOptimized.statistics;
    if (!hirOptimized.ok()) {
        for (const hir::Diagnostic& diagnostic : hirOptimized.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::HIROptimization,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        result.hirModule = hir::Module{};
        return result;
    }
    result.statistics.hirNodeCount = result.hirModule.nodes.size();

    semantic::SemanticAnalyzer analyzer;
    semantic::AnalysisResult analyzed = analyzer.analyze(combinedProgram);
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

    thir::LoweringResult typed = thir::Lowering::run(combinedProgram, analyzed.model);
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

    const thir::OptimizationResult thirOptimized =
        thir::Optimizer::run(result.thirModule, options_.verifyIR);
    result.statistics.thirOptimization = thirOptimized.statistics;
    if (!thirOptimized.ok()) {
        for (const thir::Diagnostic& diagnostic : thirOptimized.diagnostics) {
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

    const thir::MonomorphizationPlan thirMonomorphization =
        thir::Monomorphizer::collect(result.thirModule);
    if (!thirMonomorphization.ok()) {
        for (const thir::Diagnostic& diagnostic : thirMonomorphization.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::THIRMonomorphizationPlanning,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        return result;
    }
    result.statistics.thirGenericCallSiteCount =
        thirMonomorphization.callSites.size();
    result.statistics.thirUniqueSpecializationCount =
        thirMonomorphization.uniqueSpecializations;

    const auto appliedTHIRFacts =
        thir::Optimizer::applyToAST(combinedProgram, result.thirModule);
    if (!appliedTHIRFacts.empty()) {
        for (const thir::Diagnostic& diagnostic : appliedTHIRFacts) {
            result.diagnostics.push_back({
                CompilationStage::THIROptimization,
                filename,
                diagnostic.message,
                diagnostic.location
            });
        }
        return result;
    }

    ir::IRGenerator generator;
    ir::GenerationResult generated = generator.generate(combinedProgram, analyzed);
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

    const pipeline::StageResult silGenerated =
        sil::Generator::run(result.thirModule, result.module, result.silModule);
    if (!silGenerated.ready()) {
        for (const std::string& message : silGenerated.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::SILGeneration, filename, message, {}
            });
        result.silModule = sil::Module{};
        return result;
    }
    const pipeline::StageResult silVerified = sil::Verifier::runStage(result.silModule);
    if (!silVerified.ready()) {
        for (const std::string& message : silVerified.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::SILVerification, filename, message, {}
            });
        result.silModule = sil::Module{};
        return result;
    }
    // Demand analysis is an explicit pipeline stage. The optimizer also
    // consults demand information while iterating, but this first analysis
    // establishes and records the verified module's live-value/reachability
    // baseline before any SIL rewrites.
    for (const auto& function : result.silModule.functions) {
        const sil::DemandAnalysis::Result demand =
            sil::DemandAnalysis::run(function);
        result.statistics.silDemandedValueCount += demand.demandedValues.size();
        result.statistics.silDemandReachableBlockCount += demand.reachableBlocks.size();
    }

    const sil::OptimizationResult silOptimized = sil::Optimizer::run(result.silModule);
    if (!silOptimized.ok()) {
        for (const sil::Diagnostic& diagnostic : silOptimized.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::SILOptimization, filename,
                diagnostic.message + " in " + diagnostic.function, {}
            });
        result.silModule = sil::Module{};
        return result;
    }
    result.statistics.silFunctionCount = result.silModule.functions.size();
    for (const auto& function : result.silModule.functions)
        result.statistics.silBlockCount += function.blocks.size();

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

    // CMM's typed ownership/storage analysis runs once the verified MIR exposes
    // control-flow, local types, address-taking, and suspension points. The
    // source-oriented CMM planner still runs before lexing; this materialization
    // boundary turns those semantic facts into executable runtime operations.
    result.cmmPlan = cmm::Pipeline::run(result.mirModule);
    if (!result.cmmPlan.ok()) {
        for (const cmm::Diagnostic& diagnostic : result.cmmPlan.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::CMMAnalysis, filename,
                diagnostic.message + (diagnostic.function.empty()
                    ? std::string{} : " in " + diagnostic.function), {}
            });
        }
        result.mirModule = mir::Module{};
        return result;
    }
    result.statistics.cmmOperationCount = result.cmmPlan.operations.size();
    for (const auto& function : result.cmmPlan.analysis.functions) {
        result.statistics.stackFrameBytes += function.stackSize;
        result.statistics.asyncFrameBytes += function.asyncFrameSize;
    }
    const auto cmmErrors = cmm::Verifier::verify(result.mirModule, result.cmmPlan);
    if (!cmmErrors.empty()) {
        for (const cmm::Diagnostic& diagnostic : cmmErrors) {
            result.diagnostics.push_back({
                CompilationStage::CMMVerification, filename,
                diagnostic.message + (diagnostic.function.empty()
                    ? std::string{} : " in " + diagnostic.function), {}
            });
        }
        result.mirModule = mir::Module{};
        return result;
    }

    const cmm::LoweringResult cmmLowered =
        cmm::Lowering::apply(result.mirModule, result.cmmPlan, result.module);
    if (!cmmLowered.ok()) {
        for (const cmm::Diagnostic& diagnostic : cmmLowered.diagnostics) {
            result.diagnostics.push_back({
                CompilationStage::CMMLowering, filename,
                diagnostic.message + (diagnostic.function.empty()
                    ? std::string{} : " in " + diagnostic.function), {}
            });
        }
        result.mirModule = mir::Module{};
        return result;
    }
    if (options_.verifyIR) {
        const auto errors = ir::Verifier{}.verify(result.module);
        for (const auto& error : errors)
            result.diagnostics.push_back({
                CompilationStage::IRVerification, filename, error.message, error.location
            });
        if (!result.diagnostics.empty()) {
            result.mirModule = mir::Module{};
            return result;
        }
    }

    // Runtime calls and ownership operations change the executable IR. Rebuild
    // MIR from the lowered module so downstream consumers never observe stale
    // pre-lowering control-flow or local metadata.
    mirBuilt = mir::Construction::run(result.module);
    if (!mirBuilt.ok()) {
        for (const mir::Diagnostic& diagnostic : mirBuilt.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::MIRConstruction, filename, diagnostic.message, {}
            });
        result.mirModule = mir::Module{};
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
    result.statistics.functionCount = result.module.functions.size();

    // CMM may add runtime declarations and synthesized drop functions after
    // the ordinary SIL stage. Refresh the returned SIL artifact from the final
    // executable IR so the public compilation result does not expose a stale
    // pre-CMM view of the module.
    sil::Module finalSil;
    const pipeline::StageResult finalSilGenerated =
        sil::Generator::run(result.thirModule, result.module, finalSil);
    if (!finalSilGenerated.ready()) {
        for (const std::string& message : finalSilGenerated.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::SILGeneration, filename,
                "final IR-to-SIL synchronization: " + message, {}
            });
        result.silModule = sil::Module{};
        return result;
    }
    const pipeline::StageResult finalSilVerified = sil::Verifier::runStage(finalSil);
    if (!finalSilVerified.ready()) {
        for (const std::string& message : finalSilVerified.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::SILVerification, filename,
                "final SIL verification: " + message, {}
            });
        result.silModule = sil::Module{};
        return result;
    }
    result.statistics.silDemandedValueCount = 0;
    result.statistics.silDemandReachableBlockCount = 0;
    for (const auto& function : finalSil.functions) {
        const sil::DemandAnalysis::Result demand =
            sil::DemandAnalysis::run(function);
        result.statistics.silDemandedValueCount += demand.demandedValues.size();
        result.statistics.silDemandReachableBlockCount += demand.reachableBlocks.size();
    }
    const sil::OptimizationResult finalSilOptimized = sil::Optimizer::run(finalSil);
    if (!finalSilOptimized.ok()) {
        for (const sil::Diagnostic& diagnostic : finalSilOptimized.diagnostics)
            result.diagnostics.push_back({
                CompilationStage::SILOptimization, filename,
                "final SIL optimization: " + diagnostic.message +
                    " in " + diagnostic.function, {}
            });
        result.silModule = sil::Module{};
        return result;
    }
    result.silModule = std::move(finalSil);
    result.statistics.silFunctionCount = result.silModule.functions.size();
    result.statistics.silBlockCount = 0;
    for (const auto& function : result.silModule.functions)
        result.statistics.silBlockCount += function.blocks.size();

    return result;
}

const char* compilationStageName(CompilationStage stage) noexcept {
    switch (stage) {
    case CompilationStage::CMMPreprocessing: return "CMM pre-lexer preprocessing";
    case CompilationStage::Lexing: return "lexing";
    case CompilationStage::MacroExpansion: return "macro expansion";
    case CompilationStage::Parsing: return "parsing";
    case CompilationStage::HIRLowering: return "HIR lowering";
    case CompilationStage::HIRVerification: return "HIR verification";
    case CompilationStage::HIROptimization: return "HIR optimization";
    case CompilationStage::SemanticAnalysis: return "semantic analysis";
    case CompilationStage::THIRLowering: return "THIR lowering";
    case CompilationStage::THIRVerification: return "THIR verification";
    case CompilationStage::THIROptimization: return "THIR optimization";
    case CompilationStage::THIRMonomorphizationPlanning: return "THIR monomorphization planning";
    case CompilationStage::TraitResolution: return "trait resolution";
    case CompilationStage::IRGeneration: return "IR generation";
    case CompilationStage::SILGeneration: return "SIL generation";
    case CompilationStage::SILVerification: return "SIL verification";
    case CompilationStage::SILDemandAnalysis: return "SIL demand analysis";
    case CompilationStage::SILOptimization: return "SIL optimization";
    case CompilationStage::Monomorphization: return "monomorphization";
    case CompilationStage::IRVerification: return "IR verification";
    case CompilationStage::ModuleResolution: return "module resolution";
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

} // namespace argonc
