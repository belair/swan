#pragma once

#include "argonc/mir/MIR.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace argonc::cmm {

enum class OwnershipKind { Trivial, Owned, Borrowed, Unknown };
enum class EscapeKind { None, Return, HeapStore, UnknownCall };
enum class StorageKind { Register, Stack, Heap, Static, AsyncFrame };
enum class InternalOperationKind {
    Initialize, Destroy, Retain, Release, ReleaseReplacedValue, Transfer, StorageLive, StorageDead
};

struct Diagnostic {
    std::string message;
    std::string function;
    mir::BlockId block{mir::InvalidBlock};
    mir::LocalId local{mir::InvalidLocal};
};

struct LocalFacts {
    mir::LocalId local{mir::InvalidLocal};
    OwnershipKind ownership{OwnershipKind::Unknown};
    bool needsDrop{false};
    EscapeKind escape{EscapeKind::None};
    StorageKind storage{StorageKind::Stack};
    std::size_t size{0};
    std::size_t alignment{1};
    std::size_t offset{static_cast<std::size_t>(-1)};
    bool definitelyInitialized{false};
    bool storageInitialized{false};
    bool liveAcrossSuspend{false};
    bool borrowedEscape{false};
    std::vector<mir::BlockId> liveBlocks;
};

struct FunctionFacts {
    std::string name;
    std::vector<LocalFacts> locals;
    std::size_t stackSize{0};
    std::size_t asyncFrameSize{0};
};

struct AnalysisResult {
    std::vector<FunctionFacts> functions;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

struct InternalOperation {
    std::string function;
    mir::BlockId block{mir::InvalidBlock};
    std::size_t statementIndex{0};
    mir::LocalId local{mir::InvalidLocal};
    InternalOperationKind kind{InternalOperationKind::Initialize};
    std::size_t sourceInstructionIndex{static_cast<std::size_t>(-1)};
    // Non-zero only for cleanup that must execute on one specific CFG edge.
    mir::BlockId edgeTarget{mir::InvalidBlock};
};

struct Plan {
    AnalysisResult analysis;
    std::vector<InternalOperation> operations;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty() && analysis.ok(); }
};

class OwnershipAnalysis {
public:
    static void run(const mir::Module& module, AnalysisResult& result);
};

class LifetimeAnalysis {
public:
    static void run(const mir::Module& module, AnalysisResult& result);
};

class BorrowAnalysis {
public:
    static void run(const mir::Module& module, AnalysisResult& result);
};

class EscapeAnalysis {
public:
    static void run(const mir::Module& module, AnalysisResult& result);
};

class InitializationAnalysis {
public:
    static void run(const mir::Module& module, AnalysisResult& result);
};

class AggregateLayout {
public:
    static void run(const mir::Module& module, AnalysisResult& result);
};

class StoragePlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class RegisterPlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class StackPlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class StaticStoragePlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class AsyncStoragePlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class ABIStoragePlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class InternalOperationGenerator {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class InitializationPlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class DestructionPlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class LifetimeBoundaryPlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class StorageReleasePlanner {
public:
    static void run(const mir::Module& module, Plan& plan);
};

class Verifier {
public:
    static std::vector<Diagnostic> verify(const mir::Module& module, const Plan& plan);
};

struct LoweringResult {
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Lowering {
public:
    static LoweringResult apply(const mir::Module& mirModule, const Plan& plan,
                                ir::Module& irModule);
};

class Pipeline {
public:
    static Plan run(const mir::Module& module);
};

} // namespace argonc::cmm
