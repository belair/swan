#include "basicc/pipeline/Stages.hpp"
namespace basicc::llvm_backend {
pipeline::StageResult Optimizer::run() { return pipeline::scaffolded("LLVM optimization"); }
pipeline::StageResult TargetCodeGenerator::run() { return pipeline::scaffolded("LLVM target code generation"); }
}
