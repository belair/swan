#pragma once

#include "basicc/Token.hpp"
#include "basicc/pipeline/Stage.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace basicc::frontend {

struct SourceFileId {
    std::uint32_t value{0};

    constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr bool operator==(SourceFileId a, SourceFileId b) noexcept {
        return a.value == b.value;
    }
    friend constexpr bool operator!=(SourceFileId a, SourceFileId b) noexcept {
        return !(a == b);
    }
};

struct SourceSpan {
    SourceFileId file;
    std::size_t begin{0};
    std::size_t end{0};
};

struct SourceFile {
    SourceFileId id;
    std::string name;
    std::string contents;
    // Byte offset of the first byte of each line. Line numbers are 1-based.
    std::vector<std::size_t> lineStarts;
};

struct TransparentStringHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view value) const noexcept {
        return std::hash<std::string_view>{}(value);
    }
};

class SourceManager {
public:
    // Adds an immutable source buffer. Names must be non-empty and unique
    // within this manager. Throws std::invalid_argument for invalid input.
    SourceFileId addSource(std::string name, std::string contents);

    const SourceFile* getSource(SourceFileId id) const noexcept;
    const SourceFile* findSource(std::string_view name) const noexcept;

    // Returns nullopt for an unknown file or an offset beyond its buffer.
    std::optional<SourceLocation> getLocation(
        SourceFileId id,
        std::size_t byteOffset
    ) const noexcept;

    // Returns a view into the owned source buffer; invalid spans return nullopt.
    std::optional<std::string_view> slice(SourceSpan span) const noexcept;

    std::size_t sourceCount() const noexcept { return files_.size(); }
    static pipeline::StageResult run();

private:
    // deque keeps SourceFile addresses stable as more files are registered.
    std::deque<SourceFile> files_;
    std::unordered_map<std::string, SourceFileId, TransparentStringHash, std::equal_to<>> names_;
};

} // namespace basicc::frontend
