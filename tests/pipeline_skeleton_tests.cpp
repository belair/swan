#include "basicc/pipeline/Stages.hpp"
#include "basicc/driver/PassManager.hpp"
#include <cassert>
int main() {
    using namespace basicc;
    assert(frontend::SourceManager::run().state == pipeline::StageState::Implemented);
    assert(frontend::ModuleResolver::run().state == pipeline::StageState::Implemented);
    assert(hir::Lowering::run().state == pipeline::StageState::Scaffolded);
    assert(thir::Lowering::run().state == pipeline::StageState::Scaffolded);
    assert(sil::Generator::run().state == pipeline::StageState::Scaffolded);
    assert(mir::Construction::run().state == pipeline::StageState::Scaffolded);
    assert(cmm::OwnershipAnalysis::run().state == pipeline::StageState::Scaffolded);
    assert(cmm::LifetimeAnalysis::run().state == pipeline::StageState::Scaffolded);
    assert(cmm::EscapeAnalysis::run().state == pipeline::StageState::Scaffolded);
    assert(cmm::StoragePlanner::run().state == pipeline::StageState::Scaffolded);
    assert(cmm::InternalOperationGenerator::run().state == pipeline::StageState::Scaffolded);
    assert(cmm::Verifier::run().state == pipeline::StageState::Scaffolded);
    assert(llvm_backend::Generator::run().state == pipeline::StageState::Scaffolded);
    assert(llvm_backend::Optimizer::run().state == pipeline::StageState::Scaffolded);
    driver::PassManager manager;
    manager.add(&hir::Lowering::run);
    assert(manager.run().state == pipeline::StageState::Scaffolded);
}
