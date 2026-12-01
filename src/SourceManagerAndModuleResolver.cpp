#include "basicc/pipeline/Stages.hpp"
namespace basicc::frontend {
pipeline::StageResult ModuleResolver::run() {
    return pipeline::scaffolded("module resolver");
}
}
