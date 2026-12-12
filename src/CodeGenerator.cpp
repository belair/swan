#include "argonc/codegen/CodeGenerator.hpp"

#include <cctype>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace argonc::codegen {
namespace {

using namespace ir;

std::string cIdentifier(const std::string& value) {
    static const std::unordered_set<std::string> keywords = {
        "auto", "break", "case", "char", "const", "continue", "default",
        "do", "double", "else", "enum", "extern", "float", "for", "goto",
        "if", "inline", "int", "long", "register", "restrict", "return",
        "short", "signed", "sizeof", "static", "struct", "switch", "typedef",
        "union", "unsigned", "void", "volatile", "while", "_Alignas",
        "_Alignof", "_Atomic", "_Bool", "_Complex", "_Generic", "_Imaginary",
        "_Noreturn", "_Static_assert", "_Thread_local"
    };

    std::string result;
    result.reserve(value.size() + 5);
    for (unsigned char ch : value) {
        result.push_back(std::isalnum(ch) || ch == '_'
            ? static_cast<char>(ch)
            : '_');
    }

    const bool requiresMangle =
        result.empty() ||
        std::isdigit(static_cast<unsigned char>(result.front())) ||
        result.front() == '_' ||
        keywords.find(result) != keywords.end() ||
        result != value;

    if (requiresMangle) {
        std::uint64_t hash = 14695981039346656037ull;
        for (unsigned char ch : value) {
            hash ^= ch;
            hash *= 1099511628211ull;
        }

        std::ostringstream suffix;
        suffix << "argon_" << result << "_" << std::hex
               << std::setw(16) << std::setfill('0') << hash;
        return suffix.str();
    }

    return result;
}

std::string taskTypeIdentifier(const std::string& valueTypeName) {
    const std::string prefixedName = cIdentifier("argon_task_" + valueTypeName);
    return prefixedName.substr(std::string("argon_task_").size());
}

Type symbolTypeFromName(const std::string& name) {
    if (name == "void" || name == "Void")
        return {TypeKind::Void, "void"};
    if (name == "bool" || name == "Bool" || name == "Boolean")
        return {TypeKind::Bool, "bool"};
    if (name == "float" || name == "Float" || name == "Double" ||
        name == "f64")
        return {TypeKind::Float, "f64"};
    if (name == "string" || name == "String" || name == "Str" || name == "str")
        return {TypeKind::String, "string"};
    if (name == "function" ||
        (name.size() > 10 && name.compare(0, 9, "Function<") == 0 && name.back() == 62))
        return {TypeKind::Pointer, name};
    if (name.size() > 7 && name.compare(0, 6, "Array<") == 0 &&
        name.back() == '>')
        return {TypeKind::Array, name.substr(6, name.size() - 7)};
    if (name.size() > 6 && name.compare(0, 5, "Task<") == 0 &&
        name.back() == '>')
        return {TypeKind::Task, name.substr(5, name.size() - 6)};
    if (name == "int" || name == "Int" || name == "Integer" ||
        name == "i64" || name.empty())
        return {TypeKind::Int, "i64"};
    return {TypeKind::Aggregate, name};
}

bool isFunctionTypeName(const std::string& name) {
    return name == "function" ||
        (name.size() > 10 && name.compare(0, 9, "Function<") == 0 && name.back() == 62);
}

std::string cType(const Type& type) {
    switch (type.kind) {
    case TypeKind::Void: return "void";
    case TypeKind::Bool: return "bool";
    case TypeKind::Int: return "int64_t";
    case TypeKind::Float: return "double";
    case TypeKind::String: return "const char *";
    case TypeKind::Array: return "struct argon_array";
    case TypeKind::Iterator: return "struct argon_iterator *";
    case TypeKind::Task: return "struct argon_task_" + taskTypeIdentifier(type.name);
    case TypeKind::Null: return "void *";
    case TypeKind::Pointer:
        return isFunctionTypeName(type.name) ? "struct argon_closure" : "void *";
    case TypeKind::Aggregate: return "struct argon_type_" + cIdentifier(type.name);
    case TypeKind::Enum: return "int64_t";
    case TypeKind::Unknown: return "int64_t";
    }
    return "int64_t";
}

const TypeDeclaration* typeForSymbol(const Module& module, SymbolId symbol) {
    for (const TypeDeclaration& type : module.types)
        if (type.symbol == symbol) return &type;
    return nullptr;
}

const TypeDeclaration* typeForName(const Module& module, const std::string& name) {
    for (const TypeDeclaration& type : module.types)
        if (type.name == name) return &type;
    return nullptr;
}

const TypeMember* memberForName(const TypeDeclaration& type, const std::string& name) {
    for (const TypeMember& member : type.members)
        if (member.name == name) return &member;
    return nullptr;
}

bool enumHasPayload(const TypeDeclaration& declaration) {
    if (declaration.kind != "enum") return false;
    for (const TypeMember& member : declaration.members) {
        if (!member.payloadTypes.empty()) return true;
    }
    return false;
}

const TypeMember* variantForSymbol(
    const Module& module,
    SymbolId symbol,
    const TypeDeclaration*& owner
) {
    for (const TypeDeclaration& declaration : module.types) {
        if (declaration.kind != "enum") continue;
        for (const TypeMember& member : declaration.members) {
            if (member.symbol == symbol) {
                owner = &declaration;
                return &member;
            }
        }
    }
    owner = nullptr;
    return nullptr;
}

Type symbolType(const Module& module, SymbolId id) {
    if (id < module.symbols.size() && module.symbols[id].id == id) {
        const std::string& name = module.symbols[id].declaredType;
        if (name == "Bool" || name == "Boolean" || name == "bool")
            return {TypeKind::Bool, "bool"};
        if (name == "Float" || name == "Double" || name == "float")
            return {TypeKind::Float, "f64"};
        if (name == "String" || name == "Str" || name == "str" ||
            name == "string")
            return {TypeKind::String, "string"};
        if (name == "Void" || name == "void")
            return {TypeKind::Void, "void"};
        if (isFunctionTypeName(name))
            return {TypeKind::Pointer, name};
        if (name.size() > 7 && name.compare(0, 6, "Array<") == 0 &&
            name.back() == '>')
            return {TypeKind::Array, name.substr(6, name.size() - 7)};
        if (name.size() > 6 && name.compare(0, 5, "Task<") == 0 &&
            name.back() == '>')
            return {TypeKind::Task, name.substr(5, name.size() - 6)};
        if (name == "Int" || name == "Integer" || name == "int" ||
            name.empty())
            return {TypeKind::Int, "i64"};
        if (!name.empty()) {
            if (const TypeDeclaration* declaration = typeForName(module, name)) {
                if (declaration->kind == "enum")
                    return enumHasPayload(*declaration)
                        ? Type{TypeKind::Aggregate, name}
                        : Type{TypeKind::Enum, name};
            }
            return {TypeKind::Aggregate, name};
        }
    }
    return {TypeKind::Int, "i64"};
}

Type effectiveReturnType(const Function& function) {
    if (function.returnType.kind != TypeKind::Unknown)
        return function.returnType;
    std::unordered_map<ValueId, Type> types;
    for (const Parameter& parameter : function.parameters)
        types[parameter.value] = parameter.type;
    bool hasValueReturn = false;
    Type inferred{TypeKind::Void, "void"};
    for (const BasicBlock& block : function.blocks) {
        for (const Instruction& instruction : block.instructions)
            if (instruction.result != InvalidValue)
                types[instruction.result] = instruction.type;
        if (block.terminator.kind == Terminator::Kind::Return &&
            block.terminator.value != InvalidValue) {
            hasValueReturn = true;
            const auto found = types.find(block.terminator.value);
            inferred = found != types.end() && found->second.kind != TypeKind::Unknown
                ? found->second : Type{TypeKind::Int, "i64"};
        }
    }
    return hasValueReturn ? inferred : Type{TypeKind::Void, "void"};
}

std::string fnName(SymbolId id) {
    return "argon_fn_" + std::to_string(id);
}
std::string valueName(ValueId id) {
    return "v" + std::to_string(id);
}
std::string slotName(SymbolId id) {
    return "slot_" + std::to_string(id);
}
std::string blockName(BlockId id) {
    return "bb" + std::to_string(id);
}

std::string escapeCString(const std::string& input) {
    std::ostringstream out;
    for (unsigned char ch : input) {
        switch (ch) {
        case '\\': out << "\\\\"; break;
        case '"': out << "\\\""; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        case '\0': out << "\\0"; break;
        default:
            if (ch < 0x20 || ch >= 0x7f) {
                // Fixed-width octal escapes cannot consume following hex digits.
                out << "\\" << std::oct << std::setw(3)
                    << std::setfill('0') << static_cast<unsigned int>(ch)
                    << std::dec;
            } else out << static_cast<char>(ch);
        }
    }
    return out.str();
}

std::string literal(const Instruction& instruction) {
    if (instruction.type.kind == TypeKind::String) {
        std::string value = instruction.text;
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);
        return "\"" + escapeCString(value) + "\"";
    }
    if (instruction.type.kind == TypeKind::Bool) {
        return instruction.text == "true" ? "true" : "false";
    }
    if (instruction.type.kind == TypeKind::Null) return "NULL";
    return instruction.text.empty() ? "0" : instruction.text;
}

const Function* functionForSymbol(const Module& module, SymbolId symbol) {
    for (const Function& function : module.functions)
        if (function.symbol == symbol) return &function;
    return nullptr;
}

class FunctionEmitter {
public:
    FunctionEmitter(const Module& module, const Function& function,
                    std::vector<Diagnostic>& diagnostics)
        : module_(module), function_(function), diagnostics_(diagnostics) {
        for (const Parameter& parameter : function.parameters) {
            valueTypes_[parameter.value] = parameter.type;
            parameterValues_.insert(parameter.value);
        }
        for (const BasicBlock& block : function.blocks) {
            for (const Instruction& instruction : block.instructions) {
                if (instruction.result != InvalidValue) {
                    Type type = instruction.type;
                    if (type.kind == TypeKind::Unknown &&
                        instruction.opcode == Opcode::Load)
                        type = symbolType(module_, instruction.symbol);
                    if (type.kind == TypeKind::Unknown &&
                        instruction.opcode == Opcode::Call) {
                        if (const Function* callee =
                                functionForSymbol(module_, instruction.symbol))
                            type = effectiveReturnType(*callee);
                        else if (const TypeDeclaration* aggregate =
                                     typeForSymbol(module_, instruction.symbol))
                            type = {TypeKind::Aggregate, aggregate->name};
                    }
                    if (type.kind == TypeKind::Unknown &&
                        instruction.opcode == Opcode::GetMember &&
                        !instruction.operands.empty()) {
                        const auto base = valueTypes_.find(instruction.operands[0]);
                        if (base != valueTypes_.end() &&
                            base->second.kind == TypeKind::Aggregate) {
                            if (const TypeDeclaration* aggregate =
                                    typeForName(module_, base->second.name)) {
                                if (const TypeMember* member =
                                        memberForName(*aggregate, instruction.text))
                                    type = member->type;
                            }
                        }
                    }
                    if (instruction.opcode == Opcode::FunctionReference) {
                        valueFunctionSymbols_[instruction.result] = instruction.symbol;
                        const Function* target = functionForSymbol(module_, instruction.symbol);
                        if (target && !target->captures.empty())
                            stackBackedValues_.insert(instruction.result);
                    }
                    if (instruction.opcode == Opcode::Load) {
                        const auto capturedFunction =
                            slotFunctionSymbols_.find(instruction.symbol);
                        if (capturedFunction != slotFunctionSymbols_.end())
                            valueFunctionSymbols_[instruction.result] =
                                capturedFunction->second;
                        if (slotStackBackedSymbols_.count(instruction.symbol))
                            stackBackedValues_.insert(instruction.result);
                    }
                    if (instruction.opcode == Opcode::ArrayConstruct ||
                        instruction.opcode == Opcode::IteratorBegin) {
                        stackBackedValues_.insert(instruction.result);
                    }
                    if (instruction.opcode == Opcode::Binary &&
                        instruction.text == "+" &&
                        instruction.operands.size() == 2) {
                        const auto leftType = valueTypes_.find(instruction.operands[0]);
                        if (leftType != valueTypes_.end() &&
                            leftType->second.kind == TypeKind::String)
                            stackBackedValues_.insert(instruction.result);
                    }
                    if (instruction.opcode == Opcode::GetIndex &&
                        !instruction.operands.empty()) {
                        const auto baseType = valueTypes_.find(instruction.operands[0]);
                        if (baseType != valueTypes_.end() &&
                            baseType->second.kind == TypeKind::String)
                            stackBackedValues_.insert(instruction.result);
                    }
                    if (instruction.opcode == Opcode::IteratorNext &&
                        instruction.type.kind == TypeKind::String)
                        stackBackedValues_.insert(instruction.result);
                    if ((instruction.opcode == Opcode::TaskConstruct ||
                         instruction.opcode == Opcode::TaskGet) &&
                        !instruction.operands.empty() &&
                        stackBackedValues_.count(instruction.operands[0]))
                        stackBackedValues_.insert(instruction.result);
                    if (instruction.opcode == Opcode::IndirectCall &&
                        !instruction.operands.empty()) {
                        const auto target = valueFunctionSymbols_.find(instruction.operands[0]);
                        if (target != valueFunctionSymbols_.end()) {
                            if (const Function* callee = functionForSymbol(module_, target->second))
                                type = effectiveReturnType(*callee);
                        }
                    }
                    if (instruction.opcode != Opcode::Allocate)
                        valueTypes_[instruction.result] = type;
                }
                if (instruction.opcode == Opcode::Store &&
                    instruction.symbol != InvalidSymbol &&
                    instruction.operands.size() == 2) {
                    const auto storedFunction =
                        valueFunctionSymbols_.find(instruction.operands[1]);
                    if (storedFunction != valueFunctionSymbols_.end())
                        slotFunctionSymbols_[instruction.symbol] =
                            storedFunction->second;
                    if (stackBackedValues_.count(instruction.operands[1]))
                        slotStackBackedSymbols_.insert(instruction.symbol);
                }
                if (instruction.opcode == Opcode::Allocate &&
                    instruction.symbol != InvalidSymbol &&
                    !isCapturedSymbol(instruction.symbol))
                    slots_.insert(instruction.symbol);
            }
        }
    }

    bool isCapturedSymbol(SymbolId symbol) const {
        for (const Parameter& capture : function_.captures) {
            if (capture.symbol == symbol) return true;
        }
        return false;
    }

    std::string capturePointer(SymbolId symbol) const {
        for (std::size_t index = 0; index < function_.captures.size(); ++index) {
            if (function_.captures[index].symbol == symbol) {
                return "((struct argon_env_" + std::to_string(function_.symbol) +
                    " *)environment)->capture_" + std::to_string(index);
            }
        }
        return "&" + slotName(symbol);
    }

    std::string environmentExpression(const Function& target) const {
        if (target.captures.empty()) return "NULL";
        std::ostringstream out;
        out << "&(struct argon_env_" << target.symbol << "){";
        for (std::size_t index = 0; index < target.captures.size(); ++index) {
            if (index) out << ", ";
            out << ".capture_" << index << " = "
                << capturePointer(target.captures[index].symbol);
        }
        out << "}";
        return out.str();
    }

    std::string emit() {
        std::ostringstream out;
        out << cType(effectiveReturnType(function_)) << " " << fnName(function_.symbol) << "(";
        bool hasParameter = false;
        if (!function_.external) {
            out << "void *environment";
            hasParameter = true;
        }
        if (function_.parameters.empty() && function_.external) {
            out << "void";
        }
        for (std::size_t i = 0; i < function_.parameters.size(); ++i) {
            if (hasParameter || i != 0) out << ", ";
            out << cType(function_.parameters[i].type) << " "
                << valueName(function_.parameters[i].value);
            hasParameter = true;
        }
        out << ")";
        if (function_.external) return out.str() + ";\n";

        out << " {\n";
        for (SymbolId slot : slots_) {
            out << "    " << cType(symbolType(module_, slot)) << " "
                << slotName(slot) << " = {0};\n";
        }
        for (const auto& item : valueTypes_) {
            if (parameterValues_.count(item.first))
                continue;
            const auto functionSymbol = valueFunctionSymbols_.find(item.first);
            if (functionSymbol == valueFunctionSymbols_.end() &&
                item.second.kind == TypeKind::Pointer &&
                !isFunctionTypeName(item.second.name)) {
                error("IR value type '" + item.second.name +
                      "' requires pointer lowering", {});
                continue;
            }
            if (functionSymbol != valueFunctionSymbols_.end()) {
                out << "    struct argon_closure " << valueName(item.first)
                    << " = {0};\n";
            } else {
                out << "    " << cType(item.second) << " " << valueName(item.first)
                    << " = {0};\n";
            }
        }

        for (const BasicBlock& block : function_.blocks) {
            out << blockName(block.id) << ": ;\n";
            for (const Instruction& instruction : block.instructions)
                emitInstruction(out, instruction);
            emitTerminator(out, block.terminator);
        }
        out << "}\n";
        return out.str();
    }

private:
    void error(std::string message, SourceLocation location) {
        diagnostics_.push_back({std::move(message), location});
    }

    std::string operand(const Instruction& instruction, std::size_t index) const {
        return valueName(instruction.operands[index]);
    }

    Type arrayElementType(const std::string& name) const {
        const TypeDeclaration* declaration = typeForName(module_, name);
        if (declaration != nullptr && declaration->kind == "enum")
            return {TypeKind::Enum, name};
        return symbolTypeFromName(name);
    }

    void emitInstruction(std::ostringstream& out, const Instruction& in) {
        const std::string result = valueName(in.result);
        switch (in.opcode) {
        case Opcode::Constant:
            out << "    " << result << " = " << literal(in) << ";\n";
            return;
        case Opcode::ArrayConstruct: {
            if (in.type.kind != TypeKind::Array) {
                error("Array construction has no element type", in.location);
                return;
            }
            const Type elementType = arrayElementType(in.type.name);
            out << "    " << result << " = (struct argon_array){ .data = ";
            if (in.operands.empty()) {
                out << "NULL";
            } else {
                out << "(void *)(" << cType(elementType) << "[]){";
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    if (i) out << ", ";
                    out << operand(in, i);
                }
                out << "}";
            }
            out << ", .length = " << in.operands.size()
                << ", .element_size = sizeof(" << cType(elementType) << ") };\n";
            return;
        }
        case Opcode::TaskConstruct: {
            if (in.type.kind != TypeKind::Task || in.operands.size() > 1) {
                error("Task construction has an invalid result type or operand count",
                      in.location);
                return;
            }
            out << "    " << result << " = (struct argon_task_"
                << taskTypeIdentifier(in.type.name) << "){ .completed = true";
            if (symbolTypeFromName(in.type.name).kind != TypeKind::Void) {
                out << ", .result = ";
                if (in.operands.empty()) out << "0";
                else out << operand(in, 0);
            }
            out << " };\n";
            return;
        }
        case Opcode::TaskGet:
            if (in.operands.size() != 1) break;
            out << "    if (!" << operand(in, 0)
                << ".completed) __builtin_trap();\n";
            if (in.type.kind != TypeKind::Void) {
                out << "    " << result << " = " << operand(in, 0) << ".result;\n";
            }
            return;
        case Opcode::EnumConstruct: {
            const TypeDeclaration* owner = nullptr;
            const TypeMember* variant = variantForSymbol(module_, in.symbol, owner);
            if (!owner || !variant || !enumHasPayload(*owner)) {
                error("Enum construction references an unknown payload variant", in.location);
                return;
            }
            if (in.operands.size() != variant->payloadTypes.size()) {
                error("Enum payload argument count does not match variant declaration",
                      in.location);
                return;
            }
            if (variant->payloadNames.size() != variant->payloadTypes.size()) {
                error("Enum variant payload names and types are inconsistent",
                      in.location);
                return;
            }
            for (std::size_t index = 0; index < in.operands.size(); ++index) {
                const auto actual = valueTypes_.find(in.operands[index]);
                if (actual == valueTypes_.end() ||
                    (actual->second.kind != variant->payloadTypes[index].kind &&
                     actual->second.kind != TypeKind::Unknown) ||
                    (actual->second.kind == TypeKind::Aggregate &&
                     actual->second.name != variant->payloadTypes[index].name)) {
                    error("Enum payload argument type does not match variant field '" +
                          variant->payloadNames[index] + "'", in.location);
                    return;
                }
            }
            const std::size_t tag = static_cast<std::size_t>(
                std::distance(owner->members.data(), variant)
            );
            out << "    " << result << " = (struct argon_type_"
                << cIdentifier(owner->name) << "){ .tag = " << tag;
            if (!in.operands.empty()) {
                out << ", .payload." << cIdentifier(variant->name) << " = {";
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    if (i) out << ", ";
                    out << "." << cIdentifier(variant->payloadNames[i])
                        << " = " << operand(in, i);
                }
                out << "}";
            }
            out << " };\n";
            return;
        }
        case Opcode::Allocate:
            // Allocate is a compiler IR stack slot, never a heap operation.
            if (in.symbol == InvalidSymbol)
                error("Stack allocation has no semantic symbol; iterator storage "
                      "must be lowered before C code generation", in.location);
            return;
        case Opcode::Load:
            if (in.symbol == InvalidSymbol) {
                error("Load has no symbol-backed stack slot", in.location);
                return;
            }
            if (isCapturedSymbol(in.symbol)) {
                out << "    " << result << " = *(" << capturePointer(in.symbol)
                    << ");\n";
            } else {
                out << "    " << result << " = " << slotName(in.symbol) << ";\n";
            }
            return;
        case Opcode::Store:
            if (in.symbol == InvalidSymbol) {
                error("Store has no symbol-backed stack slot", in.location);
                return;
            }
            if (isCapturedSymbol(in.symbol)) {
                out << "    *(" << capturePointer(in.symbol) << ") = "
                    << operand(in, 1) << ";\n";
            } else {
                out << "    " << slotName(in.symbol) << " = "
                    << operand(in, 1) << ";\n";
            }
            return;
        case Opcode::Unary:
            if (in.operands.size() != 1) break;
            if (in.text == "!" || in.text == "not" || in.text == "-" ||
                in.text == "+" || in.text == "~") {
                const std::string op = in.text == "not" ? "!" : in.text;
                out << "    " << result << " = (" << op
                    << operand(in, 0) << ");\n";
                return;
            }
            error("Unsupported unary operator '" + in.text + "'", in.location);
            return;
        case Opcode::Binary:
            if (in.operands.size() != 2) break;
            {
                const Type leftType = valueTypes_.count(in.operands[0])
                    ? valueTypes_.at(in.operands[0]) : Type{};
                const Type rightType = valueTypes_.count(in.operands[1])
                    ? valueTypes_.at(in.operands[1]) : Type{};
                const Type resultType = valueTypes_.count(in.result)
                    ? valueTypes_.at(in.result) : in.type;
                std::string op = in.text;
                if (op == "and") op = "&&";
                if (op == "or") op = "||";
                if (op == "^^") op = "^";
                if (op == "//") op = "/";
                static const std::unordered_set<std::string> supported = {
                    "+", "-", "*", "/", "%", "==", "!=", "<", "<=", ">",
                    ">=", "&&", "||", "&", "|", "^", "<<", ">>", ">>>", "<=>"
                };
                if (!supported.count(op)) {
                    error("Unsupported binary operator '" + in.text + "'", in.location);
                    return;
                }

                const std::string left = operand(in, 0);
                const std::string right = operand(in, 1);
                if (leftType.kind == TypeKind::String &&
                    rightType.kind == TypeKind::String) {
                    if (op == "+") {
                        out << "    size_t " << result << "_left_length = strlen("
                            << left << ");\n"
                            << "    size_t " << result << "_right_length = strlen("
                            << right << ");\n"
                            << "    if (" << result << "_right_length == SIZE_MAX || "
                            << result << "_left_length > SIZE_MAX - " << result
                            << "_right_length - 1) __builtin_trap();\n"
                            << "    char *" << result
                            << "_storage = (char *)__builtin_alloca("
                            << result << "_left_length + " << result
                            << "_right_length + 1);\n"
                            << "    memcpy(" << result << "_storage, " << left
                            << ", " << result << "_left_length);\n"
                            << "    memcpy(" << result << "_storage + " << result
                            << "_left_length, " << right << ", " << result
                            << "_right_length + 1);\n"
                            << "    " << result << " = " << result << "_storage;\n";
                        return;
                    }
                    if (op == "<=>") {
                        out << "    " << result << " = ((strcmp("
                            << left << ", " << right << ") > 0) - (strcmp("
                            << left << ", " << right << ") < 0));\n";
                        return;
                    }
                    if (op == "==" || op == "!=" || op == "<" ||
                        op == "<=" || op == ">" || op == ">=") {
                        out << "    " << result << " = (strcmp("
                            << left << ", " << right << ") " << op << " 0);\n";
                        return;
                    }
                    error("Unsupported string operator '" + in.text + "'", in.location);
                    return;
                }

                if (leftType.kind == TypeKind::Aggregate &&
                    rightType.kind == TypeKind::Aggregate &&
                    leftType.name == rightType.name &&
                    (op == "==" || op == "!=")) {
                    const TypeDeclaration* aggregate = typeForName(module_, leftType.name);
                    if (aggregate && enumHasPayload(*aggregate)) {
                        out << "    " << result << " = (" << left << ".tag "
                            << op << " " << right << ".tag);\n";
                        return;
                    }
                }
                if (op == "<=>") {
                    out << "    " << result << " = ((" << left << " > " << right
                        << ") - (" << left << " < " << right << "));\n";
                    return;
                }
                if (op == ">>>") {
                    out << "    " << result << " = ((uint64_t)" << left
                        << " >> (uint64_t)" << right << ");\n";
                    return;
                }
                if (op == "/" && resultType.kind == TypeKind::Float) {
                    out << "    " << result << " = ((double)" << left
                        << " / (double)" << right << ");\n";
                    return;
                }
                out << "    " << result << " = (" << left << " "
                    << op << " " << right << ");\n";
                return;
            }
        case Opcode::Call: {
            const Function* callee = functionForSymbol(module_, in.symbol);
            if (const TypeDeclaration* aggregate = typeForSymbol(module_, in.symbol)) {
                if (aggregate->kind != "struct") {
                    error("Enum construction requires explicit enum-value lowering", in.location);
                    return;
                }
                if (in.operands.size() != aggregate->members.size()) {
                    error("Struct construction argument count does not match field count for '" +
                          aggregate->name + "'", in.location);
                    return;
                }
                out << "    " << result << " = (struct argon_type_"
                    << cIdentifier(aggregate->name) << "){";
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    if (i) out << ", ";
                    out << "." << cIdentifier(aggregate->members[i].name)
                        << " = " << operand(in, i);
                }
                out << "};\n";
                return;
            }
            if (callee) {
                out << "    ";
                if (effectiveReturnType(*callee).kind != TypeKind::Void)
                    out << result << " = ";
                out << fnName(callee->symbol) << "(";
                bool hasArgument = false;
                if (!callee->external) {
                    out << environmentExpression(*callee);
                    hasArgument = true;
                }
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    if (hasArgument || i != 0) out << ", ";
                    out << operand(in, i);
                    hasArgument = true;
                }
                out << ");\n";
                return;
            }
            if (in.text == "print" || in.text == "println" || in.text == "log") {
                if (in.operands.size() != 1) {
                    error("print/log currently requires exactly one argument", in.location);
                    return;
                }
                out << "    (void)printf(";
                const Type argType = valueTypes_.count(in.operands[0])
                    ? valueTypes_.at(in.operands[0]) : Type{};
                if (argType.kind != TypeKind::String &&
                    argType.kind != TypeKind::Float &&
                    argType.kind != TypeKind::Bool &&
                    argType.kind != TypeKind::Int) {
                    error("print/log cannot format values of type '" +
                          argType.name + "'", in.location);
                    return;
                }
                if (argType.kind == TypeKind::String)
                    out << "\"%s" << (in.text == "println" ? "\\n" : "") << "\", ";
                else if (argType.kind == TypeKind::Float)
                    out << "\"%g" << (in.text == "println" ? "\\n" : "") << "\", ";
                else if (argType.kind == TypeKind::Bool)
                    out << "\"%s" << (in.text == "println" ? "\\n" : "") << "\", ";
                else
                    out << "\"%lld" << (in.text == "println" ? "\\n" : "") << "\", ";
                if (argType.kind == TypeKind::Bool)
                    out << "(" << operand(in, 0) << " ? \"true\" : \"false\")";
                else if (argType.kind == TypeKind::Int)
                    out << "(long long)" << operand(in, 0);
                else
                    out << operand(in, 0);
                out << ");\n";
                return;
            }
            error("Call target '" + in.text +
                  "' has no emitted function or supported runtime binding", in.location);
            return;
        }
        case Opcode::GetMember:
            if (in.operands.size() != 1) break;
            {
                const Type baseType = valueTypes_.count(in.operands[0])
                    ? valueTypes_.at(in.operands[0]) : Type{};
                const TypeDeclaration* aggregate =
                    baseType.kind == TypeKind::Aggregate
                        ? typeForName(module_, baseType.name) : nullptr;
                if (baseType.kind == TypeKind::Array && in.text == "length") {
                    out << "    " << result << " = " << operand(in, 0)
                        << ".length;\n";
                } else if (aggregate && enumHasPayload(*aggregate) &&
                           in.text == "tag") {
                    out << "    " << result << " = " << operand(in, 0)
                        << ".tag;\n";
                } else {
                    out << "    " << result << " = " << operand(in, 0)
                        << "." << cIdentifier(in.text) << ";\n";
                }
                return;
            }
        case Opcode::SetMember:
            if (in.operands.size() != 2) break;
            {
                const ValueId base = in.operands[0];
                const Instruction* sourceLoad = nullptr;
                for (const BasicBlock& block : function_.blocks)
                    for (const Instruction& candidate : block.instructions)
                        if (candidate.result == base && candidate.opcode == Opcode::Load)
                            sourceLoad = &candidate;
                if (!sourceLoad || sourceLoad->symbol == InvalidSymbol) {
                    error("Member assignment requires a directly addressable local struct value",
                          in.location);
                    return;
                }
                out << "    " << slotName(sourceLoad->symbol) << "."
                    << cIdentifier(in.text) << " = " << operand(in, 1) << ";\n";
            }
            return;
        case Opcode::FunctionReference: {
            const Function* target = functionForSymbol(module_, in.symbol);
            if (!target) {
                error("Function reference points to an unknown function symbol", in.location);
                return;
            }
            out << "    " << result << ".function = (void (*)(void))&"
                << fnName(target->symbol) << ";\n"
                << "    " << result << ".environment = "
                << environmentExpression(*target) << ";\n"
                << "    " << result << ".has_environment = "
                << (target->external ? "false" : "true") << ";\n";
            return;
        }
        case Opcode::IndirectCall: {
            if (in.operands.empty()) break;
            const auto calleeType = valueTypes_.find(in.operands[0]);
            if (calleeType == valueTypes_.end() ||
                calleeType->second.kind != TypeKind::Pointer ||
                !isFunctionTypeName(calleeType->second.name)) {
                error("Indirect call target is not a function value", in.location);
                return;
            }
            const Type returnType = in.type.kind == TypeKind::Unknown
                ? Type{TypeKind::Int, "i64"} : in.type;
            const bool returnsVoid = returnType.kind == TypeKind::Void;
            const auto emitArguments = [&](bool includeEnvironment) {
                bool hasArgument = false;
                if (includeEnvironment) {
                    out << operand(in, 0) << ".environment";
                    hasArgument = true;
                }
                for (std::size_t index = 1; index < in.operands.size(); ++index) {
                    if (hasArgument || index > 1) out << ", ";
                    out << operand(in, index);
                    hasArgument = true;
                }
            };
            const auto emitFunctionType = [&](bool includeEnvironment) {
                out << "((" << cType(returnType) << " (*) (";
                bool hasParameter = false;
                if (includeEnvironment) {
                    out << "void *";
                    hasParameter = true;
                }
                for (std::size_t index = 1; index < in.operands.size(); ++index) {
                    if (hasParameter || index > 1) out << ", ";
                    const auto argumentType = valueTypes_.find(in.operands[index]);
                    out << cType(argumentType == valueTypes_.end()
                        ? Type{TypeKind::Int, "i64"} : argumentType->second);
                    hasParameter = true;
                }
                if (!hasParameter) out << "void";
                out << "))" << operand(in, 0) << ".function)(";
                emitArguments(includeEnvironment);
                out << ")";
            };
            out << "    if (" << operand(in, 0) << ".has_environment) {\n"
                << "        ";
            if (!returnsVoid) out << result << " = ";
            emitFunctionType(true);
            out << ";\n    } else {\n        ";
            if (!returnsVoid) out << result << " = ";
            emitFunctionType(false);
            out << ";\n    }\n";
            return;
        }
        case Opcode::GetIndex:
            if (in.operands.size() != 2) break;
            {
                const Type baseType = valueTypes_.count(in.operands[0])
                    ? valueTypes_.at(in.operands[0]) : Type{};
                if (baseType.kind == TypeKind::Array) {
                    out << "    if ((int64_t)" << operand(in, 1)
                        << " < 0 || (uint64_t)" << operand(in, 1)
                        << " >= " << operand(in, 0) << ".length) __builtin_trap();\n"
                        << "    " << result << " = *(("
                        << cType(arrayElementType(baseType.name)) << " *)"
                        << operand(in, 0) << ".data + " << operand(in, 1) << ");\n";
                    return;
                }
                if (baseType.kind != TypeKind::String) {
                    error("Indexing requires a string or array value", in.location);
                    return;
                }
                out << "    if ((int64_t)" << operand(in, 1)
                    << " < 0 || (uint64_t)" << operand(in, 1)
                    << " >= (uint64_t)strlen(" << operand(in, 0)
                    << ")) __builtin_trap();\n"
                    << "    char *" << result
                    << "_storage = (char *)__builtin_alloca(2);\n"
                    << "    " << result << "_storage[0] = "
                    << operand(in, 0) << "[" << operand(in, 1) << "];\n"
                    << "    " << result << "_storage[1] = '\\0';\n"
                    << "    " << result << " = " << result << "_storage;\n";
                return;
            }
        case Opcode::SetIndex:
            if (in.operands.size() != 3) break;
            {
                const Type baseType = valueTypes_.count(in.operands[0])
                    ? valueTypes_.at(in.operands[0]) : Type{};
                if (baseType.kind != TypeKind::Array) {
                    error("Indexed assignment requires a mutable array value", in.location);
                    return;
                }
                out << "    if ((int64_t)" << operand(in, 1)
                    << " < 0 || (uint64_t)" << operand(in, 1)
                    << " >= " << operand(in, 0) << ".length) __builtin_trap();\n"
                    << "    *((" << cType(arrayElementType(baseType.name)) << " *)"
                    << operand(in, 0) << ".data + " << operand(in, 1) << ") = "
                    << operand(in, 2) << ";\n";
                return;
            }
        case Opcode::IteratorBegin:
            if (in.operands.size() != 1) break;
            {
                const Type iterableType = valueTypes_.count(in.operands[0])
                    ? valueTypes_.at(in.operands[0]) : Type{};
                out << "    " << result << " = &(struct argon_iterator){ .index = 0, ";
                if (iterableType.kind == TypeKind::String) {
                    out << ".is_string = true, .string_data = " << operand(in, 0);
                } else if (iterableType.kind == TypeKind::Array) {
                    out << ".is_string = false, .array = " << operand(in, 0);
                } else {
                    error("Iteration requires a string or array value", in.location);
                    return;
                }
                out << " };\n";
                return;
            }
        case Opcode::IteratorHasNext:
            if (in.operands.size() != 1) break;
            {
                if (!valueTypes_.count(in.operands[0]) ||
                    valueTypes_.at(in.operands[0]).kind != TypeKind::Iterator) {
                    error("Iterator test received a non-iterator value", in.location);
                    return;
                }
                out << "    " << result << " = " << operand(in, 0)
                    << "->index < (" << operand(in, 0) << "->is_string ? strlen("
                    << operand(in, 0) << "->string_data) : "
                    << operand(in, 0) << "->array.length);\n";
                return;
            }
        case Opcode::IteratorNext:
            if (in.operands.size() != 1) break;
            {
                if (!valueTypes_.count(in.operands[0]) ||
                    valueTypes_.at(in.operands[0]).kind != TypeKind::Iterator) {
                    error("Iterator next received a non-iterator value", in.location);
                    return;
                }
                if (in.type.kind == TypeKind::String) {
                    out << "    " << operand(in, 0) << "->character[0] = "
                        << operand(in, 0) << "->string_data[" << operand(in, 0)
                        << "->index++];\n"
                        << "    " << operand(in, 0) << "->character[1] = '\\0';\n"
                        << "    " << result << " = " << operand(in, 0)
                        << "->character;\n";
                } else {
                    out << "    " << result << " = *(("
                        << cType(in.type) << " *)" << operand(in, 0)
                        << "->array.data + " << operand(in, 0) << "->index++);\n";
                }
                return;
            }
        }
        error("Malformed or unsupported IR instruction '" +
              std::string(opcodeName(in.opcode)) + "'", in.location);
    }

    void emitTerminator(std::ostringstream& out, const Terminator& term) {
        switch (term.kind) {
        case Terminator::Kind::Branch:
            out << "    goto " << blockName(term.first) << ";\n";
            return;
        case Terminator::Kind::ConditionalBranch:
            out << "    if (" << valueName(term.condition) << ") goto "
                << blockName(term.first) << "; else goto "
                << blockName(term.second) << ";\n";
            return;
        case Terminator::Kind::Return:
            if (term.value != InvalidValue &&
                stackBackedValues_.count(term.value)) {
                error("Returning a stack-backed array, iterator, temporary string, or "
                      "capturing closure would outlive its compiler-managed storage",
                      term.location);
                return;
            }
            out << "    return";
            if (term.value != InvalidValue) out << " " << valueName(term.value);
            out << ";\n";
            return;
        case Terminator::Kind::Unreachable:
            out << "    __builtin_unreachable();\n";
            return;
        case Terminator::Kind::None:
            error("Cannot emit a basic block without a terminator", term.location);
            return;
        }
    }

    const Module& module_;
    const Function& function_;
    std::vector<Diagnostic>& diagnostics_;
    std::unordered_map<ValueId, Type> valueTypes_;
    std::unordered_map<ValueId, SymbolId> valueFunctionSymbols_;
    std::unordered_map<SymbolId, SymbolId> slotFunctionSymbols_;
    std::unordered_set<ValueId> stackBackedValues_;
    std::unordered_set<SymbolId> slotStackBackedSymbols_;
    std::unordered_set<ValueId> parameterValues_;
    std::unordered_set<SymbolId> slots_;
};

} // namespace

Result CBackend::generate(const ir::Module& module) const {
    Result result;
    const std::vector<ir::Diagnostic> verification = ir::Verifier{}.verify(module);
    if (!verification.empty()) {
        for (const auto& item : verification)
            result.diagnostics.push_back({ "Invalid IR: " + item.message, item.location });
        return result;
    }

    // Validate C's by-value aggregate layout before emitting declarations.
    // C requires a complete type for every by-value field and cannot represent
    // infinitely-sized recursive struct layouts.
    std::unordered_map<std::string, const ir::TypeDeclaration*> typesByName;
    std::unordered_set<ir::SymbolId> typeSymbols;
    for (const ir::TypeDeclaration& type : module.types) {
        if (type.name.empty()) {
            result.diagnostics.push_back({"Type declaration has an empty name", {}});
            continue;
        }
        if (type.kind != "struct" && type.kind != "enum") {
            result.diagnostics.push_back({
                "Unsupported type declaration kind '" + type.kind + "' for '" +
                    type.name + "'", {}
            });
        }
        if (!typesByName.emplace(type.name, &type).second) {
            result.diagnostics.push_back({
                "Duplicate type declaration name '" + type.name + "'", {}
            });
        }
        if (type.symbol == ir::InvalidSymbol ||
            !typeSymbols.insert(type.symbol).second) {
            result.diagnostics.push_back({
                "Type '" + type.name + "' has an invalid or duplicate semantic symbol ID", {}
            });
        }
    }

    std::unordered_map<std::string, std::vector<std::string>> layoutEdges;
    for (const ir::TypeDeclaration& type : module.types) {
        if (type.kind != "struct") continue;
        std::unordered_set<std::string> memberNames;
        for (const ir::TypeMember& member : type.members) {
            if (member.name.empty() || !memberNames.insert(member.name).second) {
                result.diagnostics.push_back({
                    "Struct '" + type.name + "' has an empty or duplicate field name", {}
                });
            }
            if (member.type.kind != ir::TypeKind::Aggregate) continue;
            const auto target = typesByName.find(member.type.name);
            if (target == typesByName.end()) {
                result.diagnostics.push_back({
                    "Struct field '" + type.name + "." + member.name +
                        "' refers to an undeclared aggregate type '" +
                        member.type.name + "'", {}
                });
            } else if (target->second->kind == "struct") {
                layoutEdges[type.name].push_back(member.type.name);
            }
        }
    }

    std::unordered_map<std::string, unsigned char> layoutState;
    std::function<void(const std::string&)> visitLayout =
        [&](const std::string& name) {
            unsigned char& state = layoutState[name];
            if (state == 2) return;
            if (state == 1) return;
            state = 1;
            const auto edges = layoutEdges.find(name);
            if (edges != layoutEdges.end()) {
                for (const std::string& dependency : edges->second) {
                    if (layoutState[dependency] == 1) {
                        result.diagnostics.push_back({
                            "Recursive by-value struct layout detected through '" +
                                name + "' and '" + dependency + "'", {}
                        });
                        continue;
                    }
                    visitLayout(dependency);
                }
            }
            state = 2;
        };
    for (const ir::TypeDeclaration& type : module.types) {
        if (type.kind == "struct") visitLayout(type.name);
    }

    if (!result.diagnostics.empty()) return result;

    std::ostringstream out;
    out << "/* Generated by Argon C backend. Do not edit. */\n"
        << "#include <stdbool.h>\n#include <stdint.h>\n"
        << "#include <stddef.h>\n#include <stdio.h>\n#include <string.h>\n\n"
        << "struct argon_array { void *data; size_t length; size_t element_size; };\n"
        << "struct argon_iterator { const char *string_data; struct argon_array array; "
        << "size_t index; bool is_string; char character[2]; };\n"
        << "struct argon_closure { void (*function)(void); void *environment; bool has_environment; };\n\n";

    for (const ir::TypeDeclaration& type : module.types)
        out << "struct argon_type_" << cIdentifier(type.name) << ";\n";
    out << "\n";

    for (const ir::TypeDeclaration& type : module.types) {
        if (type.kind == "struct") {
            out << "struct argon_type_" << cIdentifier(type.name) << " {\n";
            for (const ir::TypeMember& member : type.members)
                out << "    " << cType(member.type) << " "
                    << cIdentifier(member.name) << ";\n";
            out << "};\n";
        } else if (type.kind == "enum") {
            if (enumHasPayload(type)) {
                out << "struct argon_type_" << cIdentifier(type.name) << " {\n"
                    << "    int64_t tag;\n"
                    << "    union {\n";
                for (const TypeMember& variant : type.members) {
                    if (variant.payloadTypes.empty()) continue;
                    out << "        struct {\n";
                    for (std::size_t field = 0;
                         field < variant.payloadTypes.size(); ++field) {
                        out << "            " << cType(variant.payloadTypes[field])
                            << " " << cIdentifier(variant.payloadNames[field]) << ";\n";
                    }
                    out << "        } " << cIdentifier(variant.name) << ";\n";
                }
                out << "    } payload;\n};\n";
            }
            for (std::size_t i = 0; i < type.members.size(); ++i) {
                out << "static const int64_t argon_enum_" << cIdentifier(type.name)
                    << "_" << cIdentifier(type.members[i].name)
                    << " = " << i << ";\n";
            }
        }
    }
    std::vector<std::string> taskValueTypes;
    std::unordered_set<std::string> seenTaskValueTypes;
    const auto addTaskType = [&](const Type& type) {
        if (type.kind == TypeKind::Task &&
            seenTaskValueTypes.insert(type.name).second) {
            taskValueTypes.push_back(type.name);
        }
    };
    for (const semantic::SymbolInfo& symbol : module.symbols)
        addTaskType(symbolType(module, symbol.id));
    for (const ir::Function& function : module.functions) {
        if (function.isGenericTemplate) continue;
        addTaskType(function.returnType);
        for (const ir::Parameter& parameter : function.parameters)
            addTaskType(parameter.type);
        for (const ir::Parameter& capture : function.captures)
            addTaskType(capture.type);
        for (const ir::BasicBlock& block : function.blocks) {
            for (const ir::Instruction& instruction : block.instructions)
                addTaskType(instruction.type);
        }
    }
    std::sort(taskValueTypes.begin(), taskValueTypes.end());
    for (const std::string& taskValueName : taskValueTypes) {
        Type taskValueType = symbolTypeFromName(taskValueName);
        if (const TypeDeclaration* declaration = typeForName(module, taskValueName)) {
            if (declaration->kind == "enum") {
                taskValueType = enumHasPayload(*declaration)
                    ? Type{TypeKind::Aggregate, taskValueName}
                    : Type{TypeKind::Enum, taskValueName};
            }
        }
        out << "struct argon_task_" << taskTypeIdentifier(taskValueName) << " { bool completed;";
        if (taskValueType.kind != TypeKind::Void) {
            out << " " << cType(taskValueType) << " result;";
        }
        out << " };\n";
    }
    out << "\n";

    for (const ir::Function& function : module.functions) {
        if (function.isGenericTemplate || function.external || function.captures.empty()) continue;
        out << "struct argon_env_" << function.symbol << " {\n";
        for (std::size_t index = 0; index < function.captures.size(); ++index) {
            out << "    " << cType(function.captures[index].type) << " *capture_"
                << index << ";\n";
        }
        out << "};\n";
    }
    out << "\n";

    for (const ir::Function& function : module.functions) {
        if (function.isGenericTemplate) continue;
        out << cType(effectiveReturnType(function)) << " " << fnName(function.symbol) << "(";
        if (!function.external) out << "void *environment";
        if (function.parameters.empty() && function.external) out << "void";
        for (std::size_t i = 0; i < function.parameters.size(); ++i) {
            if (i || !function.external) out << ", ";
            out << cType(function.parameters[i].type) << " p"
                << function.parameters[i].value;
        }
        out << ");\n";
    }
    out << "\n";
    for (const ir::Function& function : module.functions) {
        if (function.isGenericTemplate || function.external) continue;
        FunctionEmitter emitter(module, function, result.diagnostics);
        out << emitter.emit() << "\n";
    }

    const ir::Function* mainFunction = nullptr;
    for (const ir::Function& function : module.functions) {
        if (!function.isGenericTemplate && function.name == "main") { mainFunction = &function; break; }
    }
    if (mainFunction) {
        out << "int main(void) {\n";
        if (effectiveReturnType(*mainFunction).kind == ir::TypeKind::Void)
            out << "    " << fnName(mainFunction->symbol) << "(NULL);\n    return 0;\n";
        else
            out << "    return (int)" << fnName(mainFunction->symbol) << "(NULL);\n";
        out << "}\n";
    } else {
        result.diagnostics.push_back({
            "Executable C output requires a Argon main() function", {}
        });
    }

    if (result.diagnostics.empty()) result.source = out.str();
    return result;
}

} // namespace argonc::codegen
