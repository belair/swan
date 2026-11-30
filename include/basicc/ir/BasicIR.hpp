#pragma once

#include "basicc/Token.hpp"
#include "basicc/semantic/SemanticModel.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace basicc::ir {

using ValueId = std::uint32_t;
using BlockId = std::uint32_t;
using FunctionId = std::uint32_t;
using GlobalId = std::uint32_t;
using SymbolId = semantic::SymbolId;

constexpr ValueId InvalidValue = 0;
constexpr BlockId InvalidBlock = 0;

enum class TypeKind {
    Void,
    Boolean,
    Integer,
    Float,
    String,
    Pointer,
    Array,
    Function,
    Aggregate,
    Unknown
};

struct Type {
    TypeKind kind{TypeKind::Unknown};
    std::uint16_t bitWidth{0};
    bool isSigned{false};
    std::string name;
    std::uint64_t elementCount{0};

    static Type voidType();
    static Type boolean();
    static Type integer(std::uint16_t width, bool isSigned = true);
    static Type floating(std::uint16_t width);
    static Type string();
    static Type pointer(Type pointee);
    static Type unknown(std::string name = {});

    bool isVoid() const noexcept;
    bool isInteger() const noexcept;
    bool isNumeric() const noexcept;
    bool isPointer() const noexcept;
    bool isUnknown() const noexcept;
    std::string toString() const;
    bool operator==(const Type& other) const noexcept;
    bool operator!=(const Type& other) const noexcept;
};

enum class Opcode {
    ConstantInteger,
    ConstantFloat,
    ConstantBoolean,
    ConstantString,
    Alloca,
    Load,
    Store,
    Add,
    Subtract,
    Multiply,
    Divide,
    Remainder,
    Negate,
    LogicalNot,
    Equal,
    NotEqual,
    LessThan,
    LessEqual,
    GreaterThan,
    GreaterEqual,
    LogicalAnd,
    LogicalOr,
    Cast,
    Call,
    GetElementPointer,
    ExtractMember,
    Phi,
    Branch,
    ConditionalBranch,
    Return,
    Unreachable
};

struct Instruction {
    Opcode opcode{Opcode::Unreachable};
    ValueId result{InvalidValue};
    Type type;
    std::vector<ValueId> operands;
    std::string text;
    std::int64_t integerValue{0};
    double floatValue{0.0};
    bool booleanValue{false};
    SourceLocation location{};
    bool hasSideEffects() const noexcept;
    bool isTerminator() const noexcept;
};

struct BasicBlock {
    BlockId id{InvalidBlock};
    std::string name;
    std::vector<Instruction> instructions;
    bool terminated() const noexcept;
    const Instruction* terminator() const noexcept;
    Instruction* terminator() noexcept;
};

struct Parameter {
    ValueId value{InvalidValue};
    SymbolId symbol{0};
    std::string name;
    Type type;
};

struct Function {
    FunctionId id{0};
    SymbolId symbol{0};
    std::string name;
    Type returnType{Type::voidType()};
    std::vector<Parameter> parameters;
    std::vector<BasicBlock> blocks;
    bool isExternal{false};
    bool isVariadic{false};
    SourceLocation location{};

    BasicBlock* findBlock(BlockId id) noexcept;
    const BasicBlock* findBlock(BlockId id) const noexcept;
};

struct Global {
    GlobalId id{0};
    SymbolId symbol{0};
    std::string name;
    Type type;
    bool isConstant{false};
    std::optional<std::int64_t> integerInitializer;
    std::optional<double> floatInitializer;
    std::optional<std::string> stringInitializer;
    SourceLocation location{};
};

struct SourceFile {
    std::string name;
    std::string contents;
};

struct Module {
    std::string name{"main"};
    std::vector<SourceFile> sourceFiles;
    std::vector<Global> globals;
    std::vector<Function> functions;
    std::unordered_map<SymbolId, FunctionId> functionSymbols;
    std::unordered_map<SymbolId, GlobalId> globalSymbols;
    std::uint32_t nextValueId{1};
    std::uint32_t nextBlockId{1};

    Function* findFunction(FunctionId id) noexcept;
    const Function* findFunction(FunctionId id) const noexcept;
    Global* findGlobal(GlobalId id) noexcept;
    const Global* findGlobal(GlobalId id) const noexcept;
    Function* findFunctionBySymbol(SymbolId id) noexcept;
    const Function* findFunctionBySymbol(SymbolId id) const noexcept;
};

struct Diagnostic {
    std::string message;
    SourceLocation location{};
};

struct VerificationResult {
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept;
};

class Verifier {
public:
    VerificationResult verify(const Module& module) const;
};

struct LoweringOptions {
    std::string moduleName{"main"};
    bool emitDebugLocations{true};
    bool lowerExternDeclarations{true};
};

struct LoweringResult {
    Module module;
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept;
};

class BasicIRBuilder {
public:
    explicit BasicIRBuilder(LoweringOptions options = {});
    LoweringResult lower(
        const ast::Program& program,
        const semantic::SemanticModel& semantics);

private:
    struct FunctionContext;

    LoweringOptions options_;
    Module module_;
    const semantic::SemanticModel* semantics_{nullptr};
    FunctionContext* context_{nullptr};
    std::vector<Diagnostic> diagnostics_;

    void lowerTopLevel(const ast::Stmt& statement);
    void lowerFunction(const ast::Stmt& statement);
    void lowerStatement(const ast::Stmt& statement);
    ValueId lowerExpression(const ast::Expr& expression);
    ValueId lowerCall(const ast::Expr& expression);
    ValueId emit(Opcode opcode, Type type, std::vector<ValueId> operands, SourceLocation location, std::string text = {});
    ValueId emitInteger(std::int64_t value, SourceLocation location);
    ValueId emitFloat(double value, SourceLocation location);
    ValueId emitBoolean(bool value, SourceLocation location);
    ValueId emitString(std::string value, SourceLocation location);
    BlockId createBlock(std::string name);
    BasicBlock* currentBlock() noexcept;
    void setInsertionPoint(BlockId block);
    void branch(BlockId destination, SourceLocation location);
    void conditionalBranch(ValueId condition, BlockId thenBlock, BlockId elseBlock, SourceLocation location);
    void emitReturn(ValueId value, SourceLocation location);
    void report(std::string message, SourceLocation location);
    Type typeFromName(const std::string& name) const;
    ValueId loadSymbol(SymbolId symbol, SourceLocation location);
    ValueId addressOfSymbol(SymbolId symbol, SourceLocation location);
    void ensureTerminated(SourceLocation location);
};

const char* opcodeName(Opcode opcode) noexcept;
std::string print(const Module& module);

} // namespace basicc::ir
