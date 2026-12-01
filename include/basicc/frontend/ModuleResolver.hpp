#pragma once

#include "basicc/frontend/SourceManager.hpp"
#include "basicc/parser/AST.hpp"
#include "basicc/pipeline/Stage.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace basicc::frontend {

using ModuleId = std::uint32_t;

struct ModuleDependency {
    ModuleId target{0};
    SourceLocation importLocation{};
};

struct ResolvedModule {
    ModuleId id{0};
    std::string name;
    SourceFileId source;
    std::vector<ModuleDependency> dependencies;
};

struct ModuleResolutionResult {
    bool ok{false};
    std::vector<ModuleId> dependencyOrder;
    std::vector<std::string> diagnostics;
};

class ModuleResolver {
public:
    explicit ModuleResolver(const SourceManager& sources) noexcept;

    // Module names are logical import paths (for example "math/vector").
    // Imports are collected from top-level AST import declarations.
    ModuleId addModule(
        std::string moduleName,
        SourceFileId source,
        const ast::Program& program
    );

    ModuleResolutionResult resolve(const std::string& entryModule) const;
    const ResolvedModule* getModule(ModuleId id) const noexcept;
    const ResolvedModule* findModule(const std::string& name) const noexcept;
    std::size_t moduleCount() const noexcept { return modules_.size(); }

    static pipeline::StageResult run();

private:
    struct PendingImport {
        std::string name;
        SourceLocation location;
    };
    struct ModuleRecord {
        ResolvedModule module;
        std::vector<PendingImport> imports;
    };

    static std::string normalizeModuleName(const std::string& name);
    const SourceManager& sources_;
    std::vector<ModuleRecord> modules_;
    std::unordered_map<std::string, ModuleId> moduleNames_;
};

} // namespace basicc::frontend
