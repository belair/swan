#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace argonc::cmm::source {

enum class Stage {
    OperationPlanning,
    LifetimeAnalysis,
    KeywordInsertion,
    Lowering,
    Optimization
};

enum class TokenKind {
    Identifier,
    Number,
    String,
    Punctuation,
    Newline
};

struct Token {
    TokenKind kind{TokenKind::Punctuation};
    std::size_t begin{0};
    std::size_t end{0};
    std::size_t line{1};
    std::size_t column{1};
};

struct Diagnostic {
    std::string message;
    std::size_t offset{0};
};

enum class StorageClass {
    Stack,
    Heap,
    AsyncFrame
};

enum class OperationKind {
    DeclareBinding,
    UseBinding,
    WriteBinding,
    EscapeBinding,
    CaptureBinding,
    AggregateBinding,
    SelectStorage,
    EndLifetime
};

struct PlannedOperation {
    OperationKind kind{OperationKind::DeclareBinding};
    std::size_t bindingIndex{0};
    std::size_t offset{0};
};

struct BindingLifetime {
    std::string name;
    std::size_t declarationOffset{0};
    std::size_t lastUseOffset{0};
    std::size_t scopeEndOffset{0};
    std::size_t useCount{0};
    std::size_t writeCount{0};
    bool mutableBinding{false};
    bool aggregateMember{false};
    bool escapes{false};
    std::vector<std::size_t> containedBindings;
    StorageClass storageClass{StorageClass::Stack};
};

// CMM's keyword-insertion phase emits compiler-owned annotations rather
// than injecting source tokens. The normal lexer/parser must never see these.
enum class InternalKeywordKind {
    StackStorage,
    HeapStorage,
    AsyncFrameStorage
};

struct InternalKeyword {
    InternalKeywordKind kind{InternalKeywordKind::StackStorage};
    std::size_t bindingIndex{0};
    std::size_t offset{0};
};

struct Result {
    std::string source;
    std::vector<Token> tokens;
    std::vector<Diagnostic> diagnostics;
    std::vector<PlannedOperation> operations;
    std::vector<BindingLifetime> lifetimes;
    std::vector<InternalKeyword> internalKeywords;
    std::size_t plannedOperations{0};
    std::size_t insertedKeywords{0};
    bool ok() const noexcept { return diagnostics.empty(); }
};

// The pre-lexer CMM scanner preserves source bytes and records structural spans.
// Its source planner records lexical bindings, reads/writes, closure captures,
// aggregate/alias dependencies, conservative escape facts, and stack/heap/
// async-frame storage decisions. Keyword insertion emits typed internal
// storage annotations (never source tokens); executable storage lowering is
// performed later from verified MIR ownership facts.
class Pipeline {
public:
    static Result run(const std::string& source);
};

const char* stageName(Stage stage) noexcept;

} // namespace argonc::cmm::source
