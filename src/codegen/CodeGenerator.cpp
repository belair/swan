#include "basicc/codegen/CodeGenerator.hpp"

#include <cctype>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace basicc::codegen {
namespace {

using namespace ir;

std::string cType(const Type& type) {
    switch (type.kind) {
    case TypeKind::Void: return "void";
    case TypeKind::Bool: return "bool";
    case TypeKind::Int: return "int64_t";
    case TypeKind::Float: return "double";
    case TypeKind::String: return "const char *";
    case TypeKind::Null: return "void *";
    case TypeKind::Pointer: return "void *";
    case TypeKind::Iterator: return "void *";
    case TypeKind::Aggregate:
    case TypeKind::Unknown: return "int64_t";
    }
    return "int64_t";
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
        if (name == "Int" || name == "Integer" || name == "int" ||
            name.empty())
            return {TypeKind::Int, "i64"};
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
    return "swan_fn_" + std::to_string(id);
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
                out << "\\x" << std::hex << std::setw(2)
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
        for (const Parameter& parameter : function.parameters)
            valueTypes_[parameter.value] = parameter.type;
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
                            type = callee->returnType;
                    }
                    if (instruction.opcode != Opcode::Allocate)
                        valueTypes_[instruction.result] = type;
                }
                if (instruction.opcode == Opcode::Allocate &&
                    instruction.symbol != InvalidSymbol)
                    slots_.insert(instruction.symbol);
            }
        }
    }

    std::string emit() {
        std::ostringstream out;
        out << cType(effectiveReturnType(function_)) << " " << fnName(function_.symbol) << "(";
        if (function_.parameters.empty()) out << "void";
        for (std::size_t i = 0; i < function_.parameters.size(); ++i) {
            if (i) out << ", ";
            out << cType(function_.parameters[i].type) << " p"
                << function_.parameters[i].value;
        }
        out << ")";
        if (function_.external) return out.str() + ";\n";

        out << " {\n";
        for (SymbolId slot : slots_) {
            out << "    " << cType(symbolType(module_, slot)) << " "
                << slotName(slot) << " = {0};\n";
        }
        for (const auto& item : valueTypes_) {
            if (item.second.kind == TypeKind::Pointer ||
                item.second.kind == TypeKind::Iterator ||
                item.second.kind == TypeKind::Aggregate) {
                error("IR value type '" + item.second.name +
                      "' is not supported by the scalar C backend", {});
                continue;
            }
            out << "    " << cType(item.second) << " " << valueName(item.first)
                << " = {0};\n";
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

    void emitInstruction(std::ostringstream& out, const Instruction& in) {
        const std::string result = valueName(in.result);
        switch (in.opcode) {
        case Opcode::Constant:
            out << "    " << result << " = " << literal(in) << ";\n";
            return;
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
            out << "    " << result << " = " << slotName(in.symbol) << ";\n";
            return;
        case Opcode::Store:
            if (in.symbol == InvalidSymbol) {
                error("Store has no symbol-backed stack slot", in.location);
                return;
            }
            out << "    " << slotName(in.symbol) << " = "
                << operand(in, 1) << ";\n";
            return;
        case Opcode::Unary:
            if (in.operands.size() != 1) break;
            if (in.text == "!" || in.text == "-" || in.text == "+" ||
                in.text == "~") {
                out << "    " << result << " = (" << in.text
                    << operand(in, 0) << ");\n";
                return;
            }
            error("Unsupported unary operator '" + in.text + "'", in.location);
            return;
        case Opcode::Binary:
            if (in.operands.size() != 2) break;
            {
                std::string op = in.text;
                if (op == "and") op = "&&";
                if (op == "or") op = "||";
                static const std::unordered_set<std::string> supported = {
                    "+", "-", "*", "/", "%", "==", "!=", "<", "<=", ">",
                    ">=", "&&", "||", "&", "|", "^", "<<", ">>"
                };
                if (!supported.count(op)) {
                    error("Unsupported binary operator '" + in.text + "'", in.location);
                    return;
                }
                out << "    " << result << " = (" << operand(in, 0) << " "
                    << op << " " << operand(in, 1) << ");\n";
                return;
            }
        case Opcode::Call: {
            const Function* callee = functionForSymbol(module_, in.symbol);
            if (callee) {
                out << "    ";
                if (effectiveReturnType(*callee).kind != TypeKind::Void)
                    out << result << " = ";
                out << fnName(callee->symbol) << "(";
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    if (i) out << ", ";
                    out << operand(in, i);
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
        case Opcode::FunctionReference:
        case Opcode::IndirectCall:
            error("Function values and indirect calls are not yet supported by "
                  "the C backend", in.location);
            return;
        case Opcode::GetMember:
        case Opcode::SetMember:
        case Opcode::GetIndex:
        case Opcode::SetIndex:
        case Opcode::IteratorBegin:
        case Opcode::IteratorHasNext:
        case Opcode::IteratorNext:
            error("Opcode '" + std::string(opcodeName(in.opcode)) +
                  "' requires aggregate/collection lowering before C code generation",
                  in.location);
            return;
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

    std::ostringstream out;
    out << "/* Generated by Swan C backend. Do not edit. */\n"
        << "#include <stdbool.h>\n#include <stdint.h>\n"
        << "#include <stddef.h>\n#include <stdio.h>\n\n";

    for (const ir::Function& function : module.functions) {
        out << cType(effectiveReturnType(function)) << " " << fnName(function.symbol) << "(";
        if (function.parameters.empty()) out << "void";
        for (std::size_t i = 0; i < function.parameters.size(); ++i) {
            if (i) out << ", ";
            out << cType(function.parameters[i].type) << " p"
                << function.parameters[i].value;
        }
        out << ");\n";
    }
    out << "\n";
    for (const ir::Function& function : module.functions) {
        if (function.external) continue;
        FunctionEmitter emitter(module, function, result.diagnostics);
        out << emitter.emit() << "\n";
    }

    const ir::Function* mainFunction = nullptr;
    for (const ir::Function& function : module.functions) {
        if (function.name == "main") { mainFunction = &function; break; }
    }
    if (mainFunction) {
        out << "int main(void) {\n";
        if (effectiveReturnType(*mainFunction).kind == ir::TypeKind::Void)
            out << "    " << fnName(mainFunction->symbol) << "();\n    return 0;\n";
        else
            out << "    return (int)" << fnName(mainFunction->symbol) << "();\n";
        out << "}\n";
    } else {
        result.diagnostics.push_back({
            "Executable C output requires a Swan main() function", {}
        });
    }

    if (result.diagnostics.empty()) result.source = out.str();
    return result;
}

} // namespace basicc::codegen
