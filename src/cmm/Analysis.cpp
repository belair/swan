#include "basicc/pipeline/Stages.hpp"
namespace basicc::cmm {
pipeline::StageResult OwnershipAnalysis::run() { return pipeline::scaffolded("CMM ownership analysis"); }
pipeline::StageResult LifetimeAnalysis::run() { return pipeline::scaffolded("CMM lifetime analysis"); }
pipeline::StageResult BorrowAnalysis::run() { return pipeline::scaffolded("CMM borrow analysis"); }
pipeline::StageResult EscapeAnalysis::run() { return pipeline::scaffolded("CMM escape analysis"); }
pipeline::StageResult InitializationAnalysis::run() { return pipeline::scaffolded("CMM initialization analysis"); }
}
