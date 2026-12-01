#include "basicc/pipeline/Stages.hpp"
namespace basicc::cmm {
pipeline::StageResult InternalOperationGenerator::run() { return pipeline::scaffolded("CMM internal operation generation"); }
pipeline::StageResult InitializationPlanner::run() { return pipeline::scaffolded("CMM initialization planning"); }
pipeline::StageResult DestructionPlanner::run() { return pipeline::scaffolded("CMM destruction planning"); }
pipeline::StageResult LifetimeBoundaryPlanner::run() { return pipeline::scaffolded("CMM lifetime boundary planning"); }
pipeline::StageResult StorageReleasePlanner::run() { return pipeline::scaffolded("CMM storage release planning"); }
}
