#pragma once

#include "basicc/hir/HIR.hpp"
#include "basicc/semantic/SemanticModel.hpp"
#include "basicc/pipeline/Stage.hpp"

#include <string>
#include <vector>

namespace basicc::thir {

enum class TypeCategory {
    Void, Boolean, Integer, Floating, String, Array, Tuple, Function,
    Aggregate, Enum, Pointer, Task, Iterator, Null, Never, Unknown
};

struct Type {
    std::string spelling;
    TypeCategory category{TypeCategory::Unknown};
};

struct TypedNode {
    hir::NodeId id{hir::InvalidNode};
    Type type;
    semantic::SymbolId symbol{0};
    bool hasType{false};
    bool hasSymbol{false};
    std::vector<semantic::SymbolId> parameters;
};

struct Module {
    hir::Module source;
    std::vector<TypedNode> nodes;
    hir::NodeId root{hir::InvalidNode};

    const TypedNode* get(hir::NodeId id) const noexcept;
};

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct LoweringResult {
    Module module;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept { return diagnostics.empty(); }
};

class Lowering {
public:
    static LoweringResult run(
        const ast::Program& program,
        const semantic::SemanticModel& semantics
    );
    static pipeline::StageResult run();
};

class Verifier {
public:
    static std::vector<Diagnostic> verify(
        const Module& module,
        const semantic::SemanticModel& semantics
    );
    static pipeline::StageResult run();
};

} // namespace basicc::thir
