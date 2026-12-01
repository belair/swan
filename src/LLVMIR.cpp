#include "basicc/pipeline/Stages.hpp"
namespace basicc::llvm_backend {
pipeline::StageResult Generator::run() { return pipeline::scaffolded("LLVM IR generation"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("LLVM IR verification"); }
}
