#include "argonc/pipeline/Stage.hpp"
namespace argonc::pipeline {
StageResult scaffolded(const char* stage) {
    StageResult result;
    result.state = StageState::Scaffolded;
    result.stage = stage;
    result.diagnostics.emplace_back(std::string(stage) + " is scaffolded but not implemented");
    return result;
}
}
