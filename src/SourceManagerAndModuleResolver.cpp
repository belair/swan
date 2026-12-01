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
        name.push_back(ch == '\\\\' ? '/' : ch);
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

    // Resolve all imports before graph traversal so diagnostics are stable and
    // independent of traversal order.
    std::vector<std::vector<ModuleDependency>> edges(modules_.size());
    for (std::size_t i = 0; i < modules_.size(); ++i) {
        std::unordered_set<std::string> seen;
        for (const PendingImport& import : modules_[i].imports) {
            if (!seen.insert(import.name).second) {
                result.diagnostics.push_back(
                    "Module '" + modules_[i].module.name +
                    "' imports '" + import.name + "' more than once"
                );
                continue;
            }
            const auto target = moduleNames_.find(import.name);
            if (target == moduleNames_.end()) {
                const SourceFile* source = sources_.getSource(modules_[i].module.source);
                const std::string sourceName = source ? source->name : modules_[i].module.name;
                result.diagnostics.push_back(
                    sourceName + ":" + std::to_string(import.location.line) +
                    ":" + std::to_string(import.location.column) +
                    ": cannot resolve imported module '" + import.name + "'"
                );
                continue;
            }
            edges[i].push_back({target->second, import.location});
        }
    }
    if (!result.diagnostics.empty()) return result;

    enum class Visit : unsigned char { Unvisited, Visiting, Complete };
    std::vector<Visit> visits(modules_.size(), Visit::Unvisited);
    std::vector<ModuleId> stack;
    bool hasCycle = false;

    std::function<void(ModuleId)> visit = [&](ModuleId id) {
        const std::size_t index = static_cast<std::size_t>(id - 1);
        if (visits[index] == Visit::Complete) return;
        if (visits[index] == Visit::Visiting) {
            hasCycle = true;
            auto begin = std::find(stack.begin(), stack.end(), id);
            std::string cycle = "Circular module dependency: ";
            for (auto it = begin; it != stack.end(); ++it) {
                if (it != begin) cycle += " -> ";
                cycle += modules_[static_cast<std::size_t>(*it - 1)].module.name;
            }
            cycle += " -> " + modules_[index].module.name;
            result.diagnostics.push_back(std::move(cycle));
            return;
        }

        visits[index] = Visit::Visiting;
        stack.push_back(id);
        for (const ModuleDependency& dependency : edges[index]) {
            if (visits[static_cast<std::size_t>(dependency.target - 1)] == Visit::Visiting) {
                hasCycle = true;
                auto begin = std::find(stack.begin(), stack.end(), dependency.target);
                std::string cycle = "Circular module dependency: ";
                for (auto it = begin; it != stack.end(); ++it) {
                    if (it != begin) cycle += " -> ";
                    cycle += modules_[static_cast<std::size_t>(*it - 1)].module.name;
                }
                cycle += " -> " + modules_[static_cast<std::size_t>(dependency.target - 1)].module.name;
                result.diagnostics.push_back(std::move(cycle));
            } else {
                visit(dependency.target);
            }
        }
        stack.pop_back();
        visits[index] = Visit::Complete;
        result.dependencyOrder.push_back(id);
    };

    visit(entry->second);
    if (hasCycle) {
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
