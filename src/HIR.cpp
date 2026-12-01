#include "basicc/pipeline/Stages.hpp"
namespace basicc::hir {
pipeline::StageResult Lowering::run() { return pipeline::scaffolded("HIR lowering"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("HIR verifier"); }
}
