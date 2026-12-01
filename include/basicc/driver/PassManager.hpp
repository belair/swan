#pragma once
#include "basicc/pipeline/Stage.hpp"
#include <vector>
namespace basicc::driver {
class PassManager {
public:
    using Pass = pipeline::StageResult (*)();
    void add(Pass pass);
    pipeline::StageResult run() const;
private:
    std::vector<Pass> passes_;
};
}
