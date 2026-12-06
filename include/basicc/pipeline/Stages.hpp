#pragma once
#include "basicc/pipeline/Stage.hpp"
#include "basicc/frontend/SourceManager.hpp"
#include "basicc/frontend/ModuleResolver.hpp"
#include "basicc/ir/IR.hpp"
#include "basicc/hir/HIR.hpp"
#include "basicc/thir/THIR.hpp"
#include "basicc/sil/SIL.hpp"
#include "basicc/mir/MIR.hpp"
#include "basicc/cmm/CMM.hpp"

namespace basicc::monomorphization {
class Collector { public: static pipeline::StageResult run(const ir::Module& module); };
class Specializer { public: static pipeline::StageResult run(ir::Module& module); };
}
namespace basicc::llvm_backend {
struct LLVMModuleResult;
struct LLVMObjectResult;
class Generator {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const ir::Module& source, LLVMModuleResult& output);
};
class Verifier {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const LLVMModuleResult& module);
};
class Optimizer {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(LLVMModuleResult& module, unsigned optimizationLevel = 2);
};
class TargetCodeGenerator {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(
        LLVMModuleResult& module,
        LLVMObjectResult& output,
        const std::string& targetTriple = {},
        const std::string& cpu = "generic"
    );
};
}
namespace basicc::linker {
class RuntimeResolver { public: static pipeline::StageResult run(); };
class Linker { public: static pipeline::StageResult run(); };
}
namespace basicc::emitter {
class Emitter {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const llvm_backend::LLVMObjectResult& object,
                                     const std::string& outputPath);
    static pipeline::StageResult run(const llvm_backend::LLVMModuleResult& module,
                                     const std::string& outputPath);
};
}
