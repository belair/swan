#include "basicc/frontend/ModuleResolver.hpp"

#include <algorithm>
#include <functional>
#include <unordered_set>
#include <utility>

namespace basicc::frontend {

ModuleResolver::ModuleResolver(const SourceManager& sources) noexcept
    : sources_(sources) {}

std::string ModuleResolver::normalizeModuleName(const std::string& input) {
    std::string name;
    name.reserve(input.size());
    for (char ch : input) {
        name.push_back(ch == '\\' ? '/' : ch);
    }
    while (name.compare(0, 2, "./") == 0) name.erase(0, 2);
    if (name.size() >= 5 &&
        name.compare(name.size() - 5, 5, ".swan") == 0) {
        name.resize(name.size() - 5);
    }
    return name;
}

ModuleId ModuleResolver::addModule(
    std::string moduleName,
    SourceFileId source,
    const ast::Program& program
) {
    moduleName = normalizeModuleName(moduleName);
    if (moduleName.empty() || !sources_.getSource(source) ||
        moduleNames_.find(moduleName) != moduleNames_.end()) {
        return 0;
    }
    if (modules_.size() >= static_cast<std::size_t>(UINT32_MAX - 1)) {
        return 0;
    }

    ModuleRecord record;
    record.module.id = static_cast<ModuleId>(modules_.size() + 1);
    record.module.name = moduleName;
    record.module.source = source;

    for (const auto& statement : program.statements) {
        if (!statement || statement->kind != ast::Stmt::Kind::Import) continue;
        const std::string imported = normalizeModuleName(statement->name);
        if (imported.empty()) continue;
        record.imports.push_back({imported, statement->location});
    }

    const ModuleId id = record.module.id;
    modules_.push_back(std::move(record));
    moduleNames_.emplace(modules_.back().module.name, id);
    return id;
}

const ResolvedModule* ModuleResolver::getModule(ModuleId id) const noexcept {
    if (id == 0 || id > modules_.size()) return nullptr;
    return &modules_[static_cast<std::size_t>(id - 1)].module;
}

const ResolvedModule* ModuleResolver::findModule(
    const std::string& name
) const noexcept {
    const auto found = moduleNames_.find(normalizeModuleName(name));
    return found == moduleNames_.end() ? nullptr : getModule(found->second);
}

ModuleResolutionResult ModuleResolver::resolve(
    const std::string& entryModule
) const {
    ModuleResolutionResult result;
    const std::string entryName = normalizeModuleName(entryModule);
    const auto entry = moduleNames_.find(entryName);
    if (entry == moduleNames_.end()) {
        result.diagnostics.push_back("Entry module '" + entryName + "' was not registered");
        return result;
    }

    struct Edge {
        std::string name;
        ModuleId target{0};
        SourceLocation location{};
    };
    std::vector<std::vector<Edge>> edges(modules_.size());
    for (std::size_t i = 0; i < modules_.size(); ++i) {
        for (const PendingImport& import : modules_[i].imports) {
            const auto target = moduleNames_.find(import.name);
            edges[i].push_back({
                import.name,
                target == moduleNames_.end() ? 0 : target->second,
                import.location
            });
        }
    }

    enum class Visit : unsigned char { Unvisited, Visiting, Complete };
    std::vector<Visit> visits(modules_.size(), Visit::Unvisited);
    std::vector<ModuleId> stack;
    bool hasErrors = false;

    std::function<void(ModuleId)> visit = [&](ModuleId id) {
        const std::size_t index = static_cast<std::size_t>(id - 1);
        if (visits[index] == Visit::Complete) return;
        if (visits[index] == Visit::Visiting) return;

        visits[index] = Visit::Visiting;
        stack.push_back(id);
        std::unordered_set<std::string> seenImports;

        for (const Edge& edge : edges[index]) {
            if (!seenImports.insert(edge.name).second) {
                result.diagnostics.push_back(
                    "Module '" + modules_[index].module.name +
                    "' imports '" + edge.name + "' more than once"
                );
                hasErrors = true;
                continue;
            }
            if (edge.target == 0) {
                const SourceFile* source = sources_.getSource(modules_[index].module.source);
                const std::string sourceName = source ? source->name : modules_[index].module.name;
                result.diagnostics.push_back(
                    sourceName + ":" + std::to_string(edge.location.line) +
                    ":" + std::to_string(edge.location.column) +
                    ": cannot resolve imported module '" + edge.name + "'"
                );
                hasErrors = true;
                continue;
            }

            const std::size_t targetIndex = static_cast<std::size_t>(edge.target - 1);
            if (visits[targetIndex] == Visit::Visiting) {
                auto begin = std::find(stack.begin(), stack.end(), edge.target);
                std::string cycle = "Circular module dependency: ";
                for (auto it = begin; it != stack.end(); ++it) {
                    if (it != begin) cycle += " -> ";
                    cycle += modules_[static_cast<std::size_t>(*it - 1)].module.name;
                }
                cycle += " -> " + modules_[targetIndex].module.name;
                result.diagnostics.push_back(std::move(cycle));
                hasErrors = true;
                continue;
            }
            visit(edge.target);
        }

        stack.pop_back();
        visits[index] = Visit::Complete;
        result.dependencyOrder.push_back(id);
    };

    visit(entry->second);
    if (hasErrors) {
        result.dependencyOrder.clear();
        return result;
    }

    result.ok = true;
    return result;
}

pipeline::StageResult ModuleResolver::run() {
    pipeline::StageResult result;
    result.state = pipeline::StageState::Implemented;
    result.stage = "module resolver";
    return result;
}

} // namespace basicc::frontend
