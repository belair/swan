#include "basicc/ir/BasicIR.hpp"

#include <algorithm>
#include <sstream>
#include <utility>

namespace basicc::ir {

Type Type::voidType() {
    Type type;
    type.kind = TypeKind::Void;
    type.name = "Void";
    return type;
}

Type Type::boolean() {
    Type type;
    type.kind = TypeKind::Boolean;
    type.bitWidth = 1;
    type.name = "Bool";
    return type;
}

Type Type::integer(std::uint16_t width, bool signedValue) {
    Type type;
    type.kind = TypeKind::Integer;
    type.bitWidth = width;
    type.isSigned = signedValue;
    type.name = signedValue ? "Int" : "UInt";
    return type;
}

Type Type::floating(std::uint16_t width) {
    Type type;
    type.kind = TypeKind::Float;
    type.bitWidth = width;
    type.name = "Float";
    return type;
}

Type Type::string() {
    Type type;
    type.kind = TypeKind::String;
    type.name = "String";
    return type;
}

Type Type::pointer(Type pointee) {
    Type type;
    type.kind = TypeKind::Pointer;
    type.name = pointee.toString() + "*";
    return type;
}

Type Type::unknown(std::string typeName) {
    Type type;
    type.kind = TypeKind::Unknown;
    type.name = std::move(typeName);
    return type;
}

bool Type::isVoid() const noexcept {
    return kind == TypeKind::Void;
}

bool Type::isInteger() const noexcept {
    return kind == TypeKind::Integer || kind == TypeKind::Boolean;
}

bool Type::isNumeric() const noexcept {
    return kind == TypeKind::Integer || kind == TypeKind::Float;
}

bool Type::isPointer() const noexcept {
    return kind == TypeKind::Pointer;
}

bool Type::isUnknown() const noexcept {
    return kind == TypeKind::Unknown;
}

std::string Type::toString() const {
    if (!name.empty()) {
        return name;
    }
    switch (kind) {
        case TypeKind::Void: return "Void";
        case TypeKind::Boolean: return "Bool";
        case TypeKind::Integer: return (isSigned ? "i" : "u") + std::to_string(bitWidth);
        case TypeKind::Float: return "f" + std::to_string(bitWidth);
        case TypeKind::String: return "String";
        case TypeKind::Pointer: return "ptr";
        case TypeKind::Array: return "array";
        case TypeKind::Function: return "function";
        case TypeKind::Aggregate: return "aggregate";
        case TypeKind::Unknown: return "unknown";
    }
    return "unknown";
}

bool Type::operator==(const Type& other) const noexcept {
    return kind == other.kind
        && bitWidth == other.bitWidth
        && isSigned == other.isSigned
        && name == other.name
        && elementCount == other.elementCount;
}

bool Type::operator!=(const Type& other) const noexcept {
    return !(*this == other);
}

bool Instruction::hasSideEffects() const noexcept {
    switch (opcode) {
        case Opcode::Store:
        case Opcode::Call:
        case Opcode::Branch:
        case Opcode::ConditionalBranch:
        case Opcode::Return:
        case Opcode::Unreachable:
            return true;
        default:
            return false;
    }
}

bool Instruction::isTerminator() const noexcept {
    return opcode == Opcode::Branch
        || opcode == Opcode::ConditionalBranch
        || opcode == Opcode::Return
        || opcode == Opcode::Unreachable;
}

bool BasicBlock::terminated() const noexcept {
    return !instructions.empty() && instructions.back().isTerminator();
}

const Instruction* BasicBlock::terminator() const noexcept {
    return terminated() ? &instructions.back() : nullptr;
}

Instruction* BasicBlock::terminator() noexcept {
    return terminated() ? &instructions.back() : nullptr;
}

BasicBlock* Function::findBlock(BlockId blockId) noexcept {
    const auto found = std::find_if(blocks.begin(), blocks.end(), [blockId](const BasicBlock& block) {
        return block.id == blockId;
    });
    return found == blocks.end() ? nullptr : &*found;
}

const BasicBlock* Function::findBlock(BlockId blockId) const noexcept {
    const auto found = std::find_if(blocks.begin(), blocks.end(), [blockId](const BasicBlock& block) {
        return block.id == blockId;
    });
    return found == blocks.end() ? nullptr : &*found;
}

Function* Module::findFunction(FunctionId functionId) noexcept {
    const auto found = std::find_if(functions.begin(), functions.end(), [functionId](const Function& function) {
        return function.id == functionId;
    });
    return found == functions.end() ? nullptr : &*found;
}

const Function* Module::findFunction(FunctionId functionId) const noexcept {
    const auto found = std::find_if(functions.begin(), functions.end(), [functionId](const Function& function) {
        return function.id == functionId;
    });
    return found == functions.end() ? nullptr : &*found;
}

Global* Module::findGlobal(GlobalId globalId) noexcept {
    const auto found = std::find_if(globals.begin(), globals.end(), [globalId](const Global& global) {
        return global.id == globalId;
    });
    return found == globals.end() ? nullptr : &*found;
}

const Global* Module::findGlobal(GlobalId globalId) const noexcept {
    const auto found = std::find_if(globals.begin(), globals.end(), [globalId](const Global& global) {
        return global.id == globalId;
    });
    return found == globals.end() ? nullptr : &*found;
}

Function* Module::findFunctionBySymbol(SymbolId symbol) noexcept {
    const auto found = functionSymbols.find(symbol);
    return found == functionSymbols.end() ? nullptr : findFunction(found->second);
}

const Function* Module::findFunctionBySymbol(SymbolId symbol) const noexcept {
    const auto found = functionSymbols.find(symbol);
    return found == functionSymbols.end() ? nullptr : findFunction(found->second);
}

bool VerificationResult::ok() const noexcept {
    return diagnostics.empty();
}

bool LoweringResult::ok() const noexcept {
    return diagnostics.empty();
}

const char* opcodeName(Opcode opcode) noexcept {
    switch (opcode) {
        case Opcode::ConstantInteger: return "const.int";
        case Opcode::ConstantFloat: return "const.float";
        case Opcode::ConstantBoolean: return "const.bool";
        case Opcode::ConstantString: return "const.string";
        case Opcode::Alloca: return "alloca";
        case Opcode::Load: return "load";
        case Opcode::Store: return "store";
        case Opcode::Add: return "add";
        case Opcode::Subtract: return "sub";
        case Opcode::Multiply: return "mul";
        case Opcode::Divide: return "div";
        case Opcode::Remainder: return "rem";
        case Opcode::Negate: return "neg";
        case Opcode::LogicalNot: return "not";
        case Opcode::Equal: return "eq";
        case Opcode::NotEqual: return "ne";
        case Opcode::LessThan: return "lt";
        case Opcode::LessEqual: return "le";
        case Opcode::GreaterThan: return "gt";
        case Opcode::GreaterEqual: return "ge";
        case Opcode::LogicalAnd: return "and";
        case Opcode::LogicalOr: return "or";
        case Opcode::Cast: return "cast";
        case Opcode::Call: return "call";
        case Opcode::GetElementPointer: return "gep";
        case Opcode::ExtractMember: return "extract.member";
        case Opcode::Phi: return "phi";
        case Opcode::Branch: return "br";
        case Opcode::ConditionalBranch: return "condbr";
        case Opcode::Return: return "ret";
        case Opcode::Unreachable: return "unreachable";
    }
    return "unknown";
}

std::string print(const Module& module) {
    std::ostringstream output;
    output << "module " << module.name << "\n";

    for (const auto& global : module.globals) {
        output << "global @" << global.name << " : " << global.type.toString();
        if (global.integerInitializer) {
            output << " = " << *global.integerInitializer;
        }
        if (global.floatInitializer) {
            output << " = " << *global.floatInitializer;
        }
        if (global.stringInitializer) {
            output << " = \"" << *global.stringInitializer << "\"";
        }
        output << "\n";
    }

    for (const auto& function : module.functions) {
        output << (function.isExternal ? "extern " : "function ");
        output << '@' << function.name << '(';
        for (std::size_t index = 0; index < function.parameters.size(); ++index) {
            if (index != 0) {
                output << ", ";
            }
            output << '%' << function.parameters[index].value;
            output << ": " << function.parameters[index].type.toString();
        }
        output << ") -> " << function.returnType.toString() << "\n";

        for (const auto& block : function.blocks) {
            output << block.name << " [b" << block.id << "]:\n";
            for (const auto& instruction : block.instructions) {
                output << "  ";
                if (instruction.result != InvalidValue) {
                    output << '%' << instruction.result << " = ";
                }
                output << opcodeName(instruction.opcode);
                if (!instruction.text.empty()) {
                    output << ' ' << instruction.text;
                }
                for (const auto operand : instruction.operands) {
                    output << " %" << operand;
                }
                if (instruction.opcode == Opcode::ConstantInteger) {
                    output << ' ' << instruction.integerValue;
                }
                if (instruction.opcode == Opcode::ConstantFloat) {
                    output << ' ' << instruction.floatValue;
                }
                if (instruction.opcode == Opcode::ConstantBoolean) {
                    output << ' ' << (instruction.booleanValue ? "true" : "false");
                }
                if (instruction.opcode == Opcode::ConstantString) {
                    output << " \"" << instruction.text << "\"";
                }
                if (instruction.opcode == Opcode::Branch && !instruction.operands.empty()) {
                    output << " b" << instruction.operands.front();
                }
                if (instruction.opcode == Opcode::ConditionalBranch && instruction.operands.size() == 3) {
                    output << " b" << instruction.operands[1];
                    output << ", b" << instruction.operands[2];
                }
                if (instruction.opcode == Opcode::Return && instruction.operands.empty()) {
                    output << " void";
                }
                if (instruction.result != InvalidValue) {
                    output << " : " << instruction.type.toString();
                }
                output << "\n";
            }
        }
        output << "\n";
    }

    return output.str();
}

} // namespace basicc::ir
