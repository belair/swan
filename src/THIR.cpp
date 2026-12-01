#include "basicc/pipeline/Stages.hpp"
namespace basicc::thir {
pipeline::StageResult Lowering::run() { return pipeline::scaffolded("THIR lowering"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("THIR verifier"); }
}
