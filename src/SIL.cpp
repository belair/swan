#include "basicc/pipeline/Stages.hpp"
namespace basicc::sil {
pipeline::StageResult Generator::run() { return pipeline::scaffolded("SIL generation"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("SIL verifier"); }
pipeline::StageResult DemandAnalysis::run() { return pipeline::scaffolded("SIL demand analysis"); }
pipeline::StageResult Optimizer::run() { return pipeline::scaffolded("SIL optimizer"); }
}
