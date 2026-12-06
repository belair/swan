#include "basicc/frontend/ModuleResolver.hpp"

#include <algorithm>
#include <limits>
#include <unordered_set>
#include <utility>

#include <stdexcept>

namespace basicc::frontend {

SourceFileId SourceManager::addSource(
    std::string name,
    std::string contents
) {
    if (name.empty()) throw std::invalid_argument("source name must not be empty");
    if (names_.find(name) != names_.end())
        throw std::invalid_argument("source is already registered: " + name);
    if (files_.size() >= std::numeric_limits<std::uint32_t>::max())
        throw std::overflow_error("source file ID space is exhausted");

    SourceFile file;
    file.id.value = static_cast<std::uint32_t>(files_.size() + 1);
    file.name = std::move(name);
    file.contents = std::move(contents);
    // Empty placeholder buffers are used by the compiler's module graph.
    // Avoid allocating a one-element line table when there are no bytes.
    if (!file.contents.empty()) {
        file.lineStarts.push_back(0);
        for (std::size_t i = 0; i < file.contents.size(); ++i) {
            if (file.contents[i] == '\n') file.lineStarts.push_back(i + 1);
        }
    }

    const SourceFileId id = file.id;
    files_.push_back(std::move(file));
    names_.emplace(files_.back().name, id);
    return id;
}

const SourceFile* SourceManager::getSource(SourceFileId id) const noexcept {
    if (!id.valid() || id.value > files_.size()) return nullptr;
    return &files_[static_cast<std::size_t>(id.value - 1)];
}

const SourceFile* SourceManager::findSource(std::string_view name) const noexcept {
    // Source names are already indexed for uniqueness during insertion.
    // Reuse that index rather than linearly scanning every loaded file.
    const auto found = names_.find(name);
    return found == names_.end() ? nullptr : getSource(found->second);
}

std::optional<SourceLocation> SourceManager::getLocation(
    SourceFileId id,
    std::size_t byteOffset
) const noexcept {
    const SourceFile* file = getSource(id);
    if (file == nullptr || byteOffset > file->contents.size()) return std::nullopt;
    if (file->lineStarts.empty()) {
        SourceLocation location;
        location.offset = byteOffset;
        location.line = 1;
        location.column = byteOffset + 1;
        return location;
    }

    const auto line = std::upper_bound(
        file->lineStarts.begin(), file->lineStarts.end(), byteOffset
    );
    const std::size_t lineIndex =
        static_cast<std::size_t>(line - file->lineStarts.begin() - 1);
    SourceLocation location;
    location.offset = byteOffset;
    location.line = lineIndex + 1;
    location.column = byteOffset - file->lineStarts[lineIndex] + 1;
    return location;
}

std::optional<std::string_view> SourceManager::slice(SourceSpan span) const noexcept {
    const SourceFile* file = getSource(span.file);
    if (file == nullptr || span.begin > span.end ||
        span.end > file->contents.size()) return std::nullopt;
    return std::string_view(file->contents).substr(span.begin, span.end - span.begin);
}

pipeline::StageResult SourceManager::run() {
    pipeline::StageResult result;
    result.state = pipeline::StageState::Implemented;
    result.stage = "source manager";
    return result;
}

} // namespace basicc::frontend

namespace basicc::frontend {

ModuleResolver::ModuleResolver(const SourceManager& sources) noexcept
    : sources_(sources) {}

std::string ModuleResolver::normalizeModuleName(const std::string& input) {
    std::string name;
    name.reserve(input.size());
    for (char ch : input) {
        name.push_back(ch == '\\' ? '/' : ch);
    }
    std::size_t prefix = 0;
    while (prefix + 1 < name.size() &&
           name[prefix] == '.' && name[prefix + 1] == '/') {
        prefix += 2;
    }
    if (prefix != 0) name.erase(0, prefix);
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

    enum class Visit : unsigned char { Unvisited, Visiting, Complete };
    std::vector<Visit> visits(modules_.size(), Visit::Unvisited);
    std::vector<ModuleId> stack;
    bool hasErrors = false;

    // Avoid std::function type erasure and possible heap allocation during traversal.
    const auto visit = [&](auto&& self, ModuleId id) -> void {
        const std::size_t index = static_cast<std::size_t>(id - 1);
        if (visits[index] == Visit::Complete) return;
        if (visits[index] == Visit::Visiting) return;

        visits[index] = Visit::Visiting;
        stack.push_back(id);
        std::unordered_set<std::string_view> seenImports;

        // Traverse the stored imports directly. Materializing a second edge
        // graph copied every import name and allocated one edge vector per
        // module on every compilation.
        for (const PendingImport& import : modules_[index].imports) {
            if (!seenImports.insert(import.name).second) {
                result.diagnostics.push_back(
                    "Module '" + modules_[index].module.name +
                    "' imports '" + import.name + "' more than once"
                );
                hasErrors = true;
                continue;
            }
            const auto target = moduleNames_.find(import.name);
            if (target == moduleNames_.end()) {
                const SourceFile* source = sources_.getSource(modules_[index].module.source);
                const std::string sourceName = source ? source->name : modules_[index].module.name;
                result.diagnostics.push_back(
                    sourceName + ":" + std::to_string(import.location.line) +
                    ":" + std::to_string(import.location.column) +
                    ": cannot resolve imported module '" + import.name + "'"
                );
                hasErrors = true;
                continue;
            }

            const ModuleId targetId = target->second;
            const std::size_t targetIndex = static_cast<std::size_t>(targetId - 1);
            if (visits[targetIndex] == Visit::Visiting) {
                auto begin = std::find(stack.begin(), stack.end(), targetId);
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
            self(self, targetId);
        }

        stack.pop_back();
        visits[index] = Visit::Complete;
        result.dependencyOrder.push_back(id);
    };

    visit(visit, entry->second);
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
