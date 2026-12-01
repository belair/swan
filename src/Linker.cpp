#include "basicc/pipeline/Stages.hpp"
namespace basicc::linker {
pipeline::StageResult RuntimeResolver::run() { return pipeline::scaffolded("runtime resolution"); }
pipeline::StageResult Linker::run() { return pipeline::scaffolded("LLD linking"); }
}
