#include "basicc/pipeline/Stages.hpp"
namespace basicc::emitter {
pipeline::StageResult Emitter::run() { return pipeline::scaffolded("artifact emission"); }
}
