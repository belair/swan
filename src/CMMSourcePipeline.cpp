#include "basicc/cmm/SourcePipeline.hpp"

namespace basicc::cmm::source {

Result Pipeline::run(const std::string& source) {
    Result result;
    // Establish the pre-lexer boundary now. Do not guess lifetimes using
    // textual heuristics: incorrect early destruction is a memory-safety bug.
    result.source = source;
    return result;
}

const char* stageName(Stage stage) noexcept {
    switch (stage) {
    case Stage::OperationPlanning: return "CMM operation planning";
    case Stage::LifetimeAnalysis: return "CMM lifetime analysis";
    case Stage::KeywordInsertion: return "CMM keyword insertion";
    case Stage::Lowering: return "CMM lowering";
    case Stage::Optimization: return "CMM optimization";
    }
    return "unknown CMM source stage";
}

} // namespace basicc::cmm::source
