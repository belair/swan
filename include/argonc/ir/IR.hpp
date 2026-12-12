#pragma once

#include "argonc/parser/AST.hpp"
#include "argonc/semantic/SemanticAnalyzer.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace argonc::ir {

using ValueId = std::uint32_t;
using BlockId = std::uint32_t;
using SymbolId = semantic::SymbolId;

constexpr ValueId InvalidValue = 0;
constexpr BlockId InvalidBlock = 0;
constexpr SymbolId InvalidSymbol = static_cast<SymbolId>(-1);

enum class TypeKind {
    Void,
    Bool,
    Int,
    Float,
    String,
    Array,
    Null,
    Pointer,
    Iterator,
    Task,
    Aggregate,
    Enum,
    Unknown
};

struct Type {
    TypeKind kind{TypeKind::Unknown};
    std::string name;
};

enum class Opcode {
    Constant,
    ArrayConstruct,
    EnumConstruct,
    TaskConstruct,
    TaskGet,
    FunctionReference,
    Allocate,
    Load,
    Store,
    Unary,
    Binary,
    Call,
    IndirectCall,
    GetMember,
    SetMember,
    GetIndex,
    SetIndex,
    IteratorBegin,
    IteratorHasNext,
    IteratorNext
};

struct Instruction {
    Opcode opcode{Opcode::Constant};
    ValueId result{InvalidValue};
    Type type{};
    std::vector<ValueId> operands;
    std::string text;
    SourceLocation location{};
    SymbolId symbol{InvalidSymbol};
    std::vector<std::pair<std::string, std::string>> genericTypeArguments;
    SymbolId storageSymbol{InvalidSymbol};
};

struct Terminator {
    enum class Kind {
        None,
        Branch,
        ConditionalBranch,
        Return,
        Unreachable
    };

    Kind kind{Kind::None};
    ValueId condition{InvalidValue};
    BlockId first{InvalidBlock};
    BlockId second{InvalidBlock};
    ValueId value{InvalidValue};
    SourceLocation location{};
};

struct BasicBlock {
    BlockId id{InvalidBlock};
    std::string name;
    std::vector<Instruction> instructions;
    Terminator terminator;
};

struct Parameter {
    ValueId value{InvalidValue};
    SymbolId symbol{InvalidSymbol};
    std::string name;
    Type type{};
};

struct Function {
    SymbolId symbol{InvalidSymbol};
    std::string name;
    Type returnType{};
    bool external{false};
    bool isAsync{false};
    bool isGenericTemplate{false};
    SymbolId genericSpecializationOf{InvalidSymbol};
    std::vector<std::string> genericParameters;
    std::vector<Parameter> parameters;
    std::vector<Parameter> captures;
    std::vector<BasicBlock> blocks;
};

struct TypeMember {
    SymbolId symbol{InvalidSymbol};
    std::string name;
    Type type{};
    std::vector<std::string> payloadNames;
    std::vector<Type> payloadTypes;
};

struct TypeDeclaration {
    SymbolId symbol{InvalidSymbol};
    std::string name;
    std::string kind;
    std::vector<TypeMember> members;
};

struct Module {
    std::string name{"basic.module"};
    std::vector<semantic::SymbolInfo> symbols;
    std::vector<TypeDeclaration> types;
    std::vector<std::string> imports;
    std::vector<std::string> exports;
    std::vector<Function> functions;
};

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct GenerationResult {
    Module module;
    std::vector<Diagnostic> diagnostics;

    bool ok() const noexcept {
        return diagnostics.empty();
    }
};

class IRGenerator {
public:
    GenerationResult generate(
        const ast::Program& program,
        const semantic::AnalysisResult& semanticResult
    );

private:
    struct FunctionBuilder;
};

class Verifier {
public:
    std::vector<Diagnostic> verify(const Module& module) const;
};

const char* opcodeName(Opcode opcode) noexcept;
const char* typeKindName(TypeKind kind) noexcept;

} // namespace argonc::ir
