#include "basicc/driver/PassManager.hpp"
namespace basicc::driver {
void PassManager::add(Pass pass) { passes_.push_back(pass); }
pipeline::StageResult PassManager::run() const {
    for (Pass pass : passes_) {
        if (pass == nullptr) {
            pipeline::StageResult failure;
            failure.state = pipeline::StageState::Failed;
            failure.stage = "PassManager";
            failure.diagnostics.emplace_back("null compiler pass");
            return failure;
        }
        auto result = pass();
        if (result.state != pipeline::StageState::Implemented) return result;
    }
    pipeline::StageResult success;
    success.state = pipeline::StageState::Implemented;
    success.stage = "PassManager";
    return success;
}
}
