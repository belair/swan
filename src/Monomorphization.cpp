#include "basicc/pipeline/Stages.hpp"
namespace basicc::monomorphization {
pipeline::StageResult Collector::run() { return pipeline::scaffolded("monomorphization collection"); }
pipeline::StageResult Specializer::run() { return pipeline::scaffolded("monomorphization"); }
}
