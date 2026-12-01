#include "basicc/pipeline/Stages.hpp"
namespace basicc::cmm {
pipeline::StageResult StoragePlanner::run() { return pipeline::scaffolded("CMM storage classification"); }
pipeline::StageResult RegisterPlanner::run() { return pipeline::scaffolded("CMM register planning"); }
pipeline::StageResult StackPlanner::run() { return pipeline::scaffolded("CMM stack planning"); }
pipeline::StageResult StaticStoragePlanner::run() { return pipeline::scaffolded("CMM static storage planning"); }
pipeline::StageResult AsyncStoragePlanner::run() { return pipeline::scaffolded("CMM async storage planning"); }
pipeline::StageResult AggregateLayout::run() { return pipeline::scaffolded("CMM aggregate layout"); }
pipeline::StageResult ABIStoragePlanner::run() { return pipeline::scaffolded("CMM ABI storage planning"); }
}
