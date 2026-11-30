#include "basicc/codegen/CodeGenerator.hpp"

#include <cassert>
#include <string>

int main() {
    basicc::ir::Module module;
    basicc::ir::Function function;
    function.symbol = 1;
    function.name = "main";
    function.returnType = {basicc::ir::TypeKind::Void, "void"};

    basicc::ir::BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";

    basicc::ir::Instruction text;
    text.opcode = basicc::ir::Opcode::Constant;
    text.result = 1;
    text.type = {basicc::ir::TypeKind::String, "string"};
    text.text = "\\"Hello, Swan!\\"";
    entry.instructions.push_back(text);

    basicc::ir::Instruction print;
    print.opcode = basicc::ir::Opcode::Call;
    print.result = 2;
    print.type = {basicc::ir::TypeKind::Void, "void"};
    print.operands = {1};
    print.text = "print";
    print.symbol = 99;
    entry.instructions.push_back(print);

    entry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    function.blocks.push_back(entry);
    module.functions.push_back(function);

    // Builtin calls are recognized by their semantic symbol name in normal
    // IR; a hand-built module without the symbol table is intentionally rejected.
    const auto generated = basicc::codegen::CBackend{}.generate(module);
    assert(!generated.ok());
    assert(generated.source.empty());

    basicc::ir::Module empty;
    const auto missingMain = basicc::codegen::CBackend{}.generate(empty);
    assert(!missingMain.ok());
    return 0;
}
