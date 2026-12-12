#pragma once
#include <string>
#include <vector>
namespace argonc::pipeline {
enum class StageState { Scaffolded, Implemented, Failed };
struct StageResult {
    StageState state{StageState::Scaffolded};
    std::string stage;
    std::vector<std::string> diagnostics;
    bool ready() const noexcept { return state == StageState::Implemented; }
};
StageResult scaffolded(const char* stage);
}
