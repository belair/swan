#pragma once
#include "argonc/pipeline/Stage.hpp"
#include "argonc/frontend/SourceManager.hpp"
#include "argonc/frontend/ModuleResolver.hpp"
#include "argonc/ir/IR.hpp"
#include "argonc/hir/HIR.hpp"
#include "argonc/thir/THIR.hpp"
#include "argonc/sil/SIL.hpp"
#include "argonc/mir/MIR.hpp"
#include "argonc/cmm/CMM.hpp"
#include "argonc/linker/Linker.hpp"

namespace argonc::monomorphization {
class Collector { public: static pipeline::StageResult run(const ir::Module& module); };
class Specializer { public: static pipeline::StageResult run(ir::Module& module); };
}
namespace argonc::llvm_backend {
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
namespace argonc::emitter {
class Emitter {
public:
    static pipeline::StageResult run();
    static pipeline::StageResult run(const llvm_backend::LLVMObjectResult& object,
                                     const std::string& outputPath);
    static pipeline::StageResult run(const llvm_backend::LLVMModuleResult& module,
                                     const std::string& outputPath);
};
}
