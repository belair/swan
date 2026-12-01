#pragma once
#include "basicc/pipeline/Stage.hpp"
#include "basicc/frontend/SourceManager.hpp"
#include "basicc/frontend/ModuleResolver.hpp"
#include "basicc/ir/IR.hpp"

namespace basicc::hir { class Lowering { public: static pipeline::StageResult run(); }; class Verifier { public: static pipeline::StageResult run(); }; }
namespace basicc::thir { class Lowering { public: static pipeline::StageResult run(); }; class Verifier { public: static pipeline::StageResult run(); }; }
namespace basicc::sil { class Generator { public: static pipeline::StageResult run(); }; class Verifier { public: static pipeline::StageResult run(); }; class DemandAnalysis { public: static pipeline::StageResult run(); }; class Optimizer { public: static pipeline::StageResult run(); }; }
namespace basicc::mir { class Lowering { public: static pipeline::StageResult run(); }; class Construction { public: static pipeline::StageResult run(); }; class DataflowAnalysis { public: static pipeline::StageResult run(); }; class Verifier { public: static pipeline::StageResult run(); }; class Optimizer { public: static pipeline::StageResult run(); }; }
namespace basicc::cmm {
class OwnershipAnalysis { public: static pipeline::StageResult run(); }; class LifetimeAnalysis { public: static pipeline::StageResult run(); }; class BorrowAnalysis { public: static pipeline::StageResult run(); }; class EscapeAnalysis { public: static pipeline::StageResult run(); }; class InitializationAnalysis { public: static pipeline::StageResult run(); };
class StoragePlanner { public: static pipeline::StageResult run(); }; class RegisterPlanner { public: static pipeline::StageResult run(); }; class StackPlanner { public: static pipeline::StageResult run(); }; class StaticStoragePlanner { public: static pipeline::StageResult run(); }; class AsyncStoragePlanner { public: static pipeline::StageResult run(); }; class AggregateLayout { public: static pipeline::StageResult run(); }; class ABIStoragePlanner { public: static pipeline::StageResult run(); };
class InternalOperationGenerator { public: static pipeline::StageResult run(); }; class InitializationPlanner { public: static pipeline::StageResult run(); }; class DestructionPlanner { public: static pipeline::StageResult run(); }; class LifetimeBoundaryPlanner { public: static pipeline::StageResult run(); }; class StorageReleasePlanner { public: static pipeline::StageResult run(); }; class Verifier { public: static pipeline::StageResult run(); };
}
namespace basicc::monomorphization {
class Collector { public: static pipeline::StageResult run(const ir::Module& module); };
class Specializer { public: static pipeline::StageResult run(ir::Module& module); };
}
namespace basicc::llvm_backend { class Generator { public: static pipeline::StageResult run(); }; class Verifier { public: static pipeline::StageResult run(); }; class Optimizer { public: static pipeline::StageResult run(); }; class TargetCodeGenerator { public: static pipeline::StageResult run(); }; }
namespace basicc::linker { class RuntimeResolver { public: static pipeline::StageResult run(); }; class Linker { public: static pipeline::StageResult run(); }; }
namespace basicc::emitter { class Emitter { public: static pipeline::StageResult run(); }; }
