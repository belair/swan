#include "basicc/pipeline/Stages.hpp"
namespace basicc::frontend {
pipeline::StageResult SourceManager::run() { return pipeline::scaffolded("source manager"); }
pipeline::StageResult ModuleResolver::run() { return pipeline::scaffolded("module resolver"); }
}
