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

    basicc::ir::Instruction allocation;
    allocation.opcode = basicc::ir::Opcode::Allocate;
    allocation.result = 1;
    allocation.type = {basicc::ir::TypeKind::Pointer, "ptr"};
    allocation.text = "local";
    allocation.symbol = 0;
    entry.instructions.push_back(allocation);

    basicc::ir::Instruction initial;
    initial.opcode = basicc::ir::Opcode::Constant;
    initial.result = 2;
    initial.type = {basicc::ir::TypeKind::Int, "i64"};
    initial.text = "42";
    entry.instructions.push_back(initial);

    basicc::ir::Instruction store;
    store.opcode = basicc::ir::Opcode::Store;
    store.type = {basicc::ir::TypeKind::Void, "void"};
    store.operands = {1, 2};
    store.symbol = 0;
    entry.instructions.push_back(store);

    basicc::ir::Instruction load;
    load.opcode = basicc::ir::Opcode::Load;
    load.result = 3;
    load.type = {basicc::ir::TypeKind::Unknown, "unknown"};
    load.operands = {1};
    load.symbol = 0;
    entry.instructions.push_back(load);

    entry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    function.blocks.push_back(entry);
    basicc::semantic::SymbolInfo local;
    local.id = 0;
    local.name = "local";
    local.declaredType = "Int";
    module.symbols.push_back(local);
    module.functions.push_back(function);

    const auto generated = basicc::codegen::CBackend{}.generate(module);
    assert(generated.ok());
    assert(!generated.source.empty());
    assert(generated.source.find("int main(void)") != std::string::npos);
    assert(generated.source.find("swan_fn_1") != std::string::npos);
    assert(generated.source.find("slot_0") != std::string::npos);
    assert(generated.source.find("malloc") == std::string::npos);

    // An empty module cannot become an executable because it has no entry point.
    const basicc::ir::Module empty;
    const auto missingMain = basicc::codegen::CBackend{}.generate(empty);
    assert(!missingMain.ok());
    assert(missingMain.source.empty());

    return 0;
}
