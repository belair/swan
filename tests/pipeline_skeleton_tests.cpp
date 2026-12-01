#include "basicc/pipeline/Stages.hpp"
#include "basicc/hir/HIR.hpp"
#include <memory>
#include "basicc/driver/PassManager.hpp"
#include <cassert>
int main() {
    using namespace basicc;
    assert(frontend::SourceManager::run().state == pipeline::StageState::Implemented);
    assert(frontend::ModuleResolver::run().state == pipeline::StageState::Implemented);
    assert(hir::Lowering::run().state == pipeline::StageState::Scaffolded);
    ast::Program astProgram;
    auto function = std::make_unique<ast::Stmt>();
    function->kind = ast::Stmt::Kind::Function;
    function->name = "main";
    auto ret = std::make_unique<ast::Stmt>();
    ret->kind = ast::Stmt::Kind::Return;
    ret->expression = std::make_unique<ast::Expr>();
    ret->expression->kind = ast::Expr::Kind::Integer;
    ret->expression->value = "42";
    ret->body.clear();
    function->body.push_back(std::move(ret));
    astProgram.statements.push_back(std::move(function));
    auto lowered = hir::Lowering::run(astProgram);
    assert(lowered.ok());
    assert(lowered.module.root != hir::InvalidNode);
    assert(lowered.module.nodes.size() == 3);
    assert(hir::Verifier::verify(lowered.module).empty());
    auto malformed = lowered.module;
    malformed.root = hir::InvalidNode;
    assert(!hir::Verifier::verify(malformed).empty());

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
