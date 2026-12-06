#pragma once

#include "basicc/ir/IR.hpp"
#include "basicc/pipeline/Stage.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace basicc::mir {

using LocalId = std::uint32_t;
using BlockId = std::uint32_t;
constexpr LocalId InvalidLocal = 0;
constexpr BlockId InvalidBlock = 0;

struct Type {
    ir::TypeKind kind{ir::TypeKind::Unknown};
    std::string name;
};

struct LocalDecl {
    LocalId id{InvalidLocal};
    std::string name;
    Type type;
    bool argument{false};
    bool mutableValue{false};
    ir::SymbolId symbol{ir::InvalidSymbol};
};

enum class ProjectionKind { Field, Index, Dereference, Downcast };
struct Projection {
    ProjectionKind kind{ProjectionKind::Field};
    std::string field;
    LocalId index{InvalidLocal};
};
struct Place {
    LocalId local{InvalidLocal};
    std::vector<Projection> projections;
};

enum class StatementKind { Assign, Evaluate, StorageLive, StorageDead, Deinit, Nop };
struct Statement {
    StatementKind kind{StatementKind::Nop};
    LocalId destination{InvalidLocal};
    ir::Opcode sourceOpcode{ir::Opcode::Constant};
    std::vector<LocalId> operands;
    Type type;
    std::string operation;
    SourceLocation location{};
    bool sideEffect{false};
    bool mayTrap{false};
};

enum class TerminatorKind { Goto, Switch, Return, Unreachable, Call };
struct SwitchTarget { std::string value; BlockId target{InvalidBlock}; };
struct Terminator {
    TerminatorKind kind{TerminatorKind::Unreachable};
    LocalId condition{InvalidLocal};
    LocalId returnValue{InvalidLocal};
    BlockId target{InvalidBlock};
    BlockId otherwise{InvalidBlock};
    std::vector<SwitchTarget> targets;
    LocalId callDestination{InvalidLocal};
    std::vector<LocalId> callArguments;
    std::string callee;
};

struct BasicBlock {
    BlockId id{InvalidBlock};
    std::string name;
    std::vector<Statement> statements;
    Terminator terminator;
};

struct Function {
    ir::SymbolId symbol{ir::InvalidSymbol};
    std::string name;
    Type returnType;
    bool external{false};
    bool isAsync{false};
    std::vector<LocalDecl> locals;
    std::vector<LocalId> arguments;
    std::vector<BasicBlock> blocks;
    LocalId nextLocal{1};

    LocalDecl* local(LocalId id) noexcept;
    const LocalDecl* local(LocalId id) const noexcept;
    BasicBlock* block(BlockId id) noexcept;
    const BasicBlock* block(BlockId id) const noexcept;
};

struct Module {
    std::string name{"swan.mir"};
    std::vector<semantic::SymbolInfo> symbols;
    std::vector<ir::TypeDeclaration> types;
    std::vector<Function> functions;
};

struct Diagnostic {
    std::string message;
    std::string function;
    BlockId block{InvalidBlock};
    LocalId local{InvalidLocal};
};

struct LoweringResult {
    Module module;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

struct BlockDataflow {
    BlockId block{InvalidBlock};
    std::vector<LocalId> liveIn;
    std::vector<LocalId> liveOut;
};

struct DataflowResult {
    std::vector<BlockId> reachableBlocks;
    std::vector<BlockDataflow> blocks;
    std::vector<LocalId> liveIn;
    std::vector<LocalId> liveOut;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

struct OptimizationStatistics {
    std::size_t blocksRemoved{0};
    std::size_t statementsRemoved{0};
    std::size_t constantsFolded{0};
    std::size_t branchesFolded{0};
    std::size_t passesExecuted{0};
};
struct OptimizationResult {
    OptimizationStatistics statistics;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Construction {
public:
    static LoweringResult run(const ir::Module& source);
    static pipeline::StageResult run();
};

class Lowering {
public:
    static pipeline::StageResult run(Module& module);
    static pipeline::StageResult run();
};

class DataflowAnalysis {
public:
    static DataflowResult run(const Function& function);
    static pipeline::StageResult run();
};

class Verifier {
public:
    static std::vector<Diagnostic> verify(const Module& module);
    static pipeline::StageResult run();
};

class Optimizer {
public:
    static OptimizationResult run(Module& module, bool verifyInput = true);
    static pipeline::StageResult run();
};

} // namespace basicc::mir
