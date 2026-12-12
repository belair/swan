#pragma once

#include "argonc/pipeline/Stage.hpp"
#include "argonc/ir/IR.hpp"
#include "argonc/thir/THIR.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace argonc::sil {
using ValueId = std::uint32_t;
using BlockId = std::uint32_t;
constexpr ValueId InvalidValue = 0;
constexpr BlockId InvalidBlock = 0;

enum class TypeKind { Void, Bool, Int, Float, String, Aggregate, Pointer, Array, Enum, Task, Iterator, Null, Function, Unknown };
struct Type { TypeKind kind{TypeKind::Unknown}; std::string name; };

enum class Opcode {
    Constant, Parameter, Undef, Unary, Binary, Cast, Phi, Call,
    Load, Store, Allocate, GetField, SetField, GetIndex, SetIndex,
    Array, Tuple, Enum, TaskConstruct, TaskGet, FunctionReference,
    IndirectCall, IteratorBegin, IteratorHasNext, IteratorNext, ReturnValue
};
struct Instruction {
    Opcode opcode{Opcode::Undef};
    ValueId result{InvalidValue};
    Type type{};
    std::vector<ValueId> operands;
    std::vector<BlockId> incomingBlocks;
    std::string operation;
    std::string literal;
    bool sideEffect{false};
    bool mayTrap{false};
    std::uint32_t symbol{ir::InvalidSymbol};
};
struct Terminator {
    enum class Kind { None, Branch, Conditional, Return, Unreachable };
    Kind kind{Kind::None};
    ValueId condition{InvalidValue};
    ValueId value{InvalidValue};
    BlockId first{InvalidBlock}, second{InvalidBlock};
};
struct BasicBlock {
    BlockId id{InvalidBlock};
    std::string name;
    std::vector<Instruction> instructions;
    Terminator terminator;
};
struct Function {
    std::uint32_t symbol{0};
    std::string name;
    Type returnType{};
    bool isAsync{false};
    bool isGenericTemplate{false};
    std::uint32_t genericSpecializationOf{0};
    std::vector<std::string> genericParameters;
    std::vector<BasicBlock> blocks;
    ValueId nextValue{1};
};
struct Module { std::string name{"argon.sil"}; std::vector<Function> functions; };
struct Diagnostic { std::string message; std::string function; BlockId block{InvalidBlock}; ValueId value{InvalidValue}; };
struct VerificationResult {
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};
struct OptimizationStatistics {
    std::size_t blocksRemoved{0}, instructionsRemoved{0}, constantsFolded{0}, branchesFolded{0}, phiNodesSimplified{0}, integerIdentitiesSimplified{0}, booleanIdentitiesSimplified{0}, redundantCastsRemoved{0}, commonExpressionsEliminated{0}, passesExecuted{0};
};
struct OptimizationResult {
    OptimizationStatistics statistics;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Verifier {
public: static VerificationResult verify(const Module& module); static pipeline::StageResult run(); static pipeline::StageResult runStage(const Module& module);
};
class DemandAnalysis {
public:
    struct Result { std::vector<ValueId> demandedValues; std::vector<BlockId> reachableBlocks; };
    static Result run(const Function& function); static pipeline::StageResult run(); static pipeline::StageResult runStage(const Function& function);
};
class Optimizer {
public:
    static OptimizationResult run(Module& module, bool verifyInput = true); static pipeline::StageResult run(); static pipeline::StageResult runStage(Module& module, bool verifyInput = true);
};
class Generator {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const ir::Module& source, Module& output);
    static pipeline::StageResult run(const thir::Module& typed,
                                     const ir::Module& source, Module& output);
};
} // namespace argonc::sil
