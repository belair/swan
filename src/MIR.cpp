#include "basicc/pipeline/Stages.hpp"
namespace basicc::mir {
pipeline::StageResult Lowering::run() { return pipeline::scaffolded("MIR lowering"); }
pipeline::StageResult Construction::run() { return pipeline::scaffolded("MIR construction"); }
pipeline::StageResult DataflowAnalysis::run() { return pipeline::scaffolded("MIR dataflow analysis"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("MIR verifier"); }
pipeline::StageResult Optimizer::run() { return pipeline::scaffolded("MIR optimizer"); }
}
