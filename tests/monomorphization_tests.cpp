#include "basicc/pipeline/Stages.hpp"
#include <cassert>
#include <string>

int main() {
    using namespace basicc;
    ir::Module module;
    semantic::SymbolInfo genericSymbol;
    genericSymbol.id = 0;
    genericSymbol.kind = semantic::SymbolKind::Function;
    genericSymbol.name = "identity";
    genericSymbol.returnType = "T";
    genericSymbol.arity = 1;
    module.symbols.push_back(genericSymbol);

    semantic::SymbolInfo parameterSymbol;
    parameterSymbol.id = 1;
    parameterSymbol.kind = semantic::SymbolKind::Parameter;
    parameterSymbol.name = "value";
    parameterSymbol.declaredType = "T";
    module.symbols.push_back(parameterSymbol);
    semantic::SymbolInfo mainSymbol;
    mainSymbol.id = 2;
    mainSymbol.kind = semantic::SymbolKind::Function;
    mainSymbol.name = "main";
    mainSymbol.returnType = "void";
    module.symbols.push_back(mainSymbol);

    ir::Function generic;
    generic.symbol = 0;
    generic.name = "identity";
    generic.returnType = {ir::TypeKind::Aggregate, "T"};
    generic.isGenericTemplate = true;
    generic.genericParameters = {"T"};
    ir::Parameter parameter;
    parameter.value = 1;
    parameter.symbol = 1;
    parameter.name = "value";
    parameter.type = {ir::TypeKind::Aggregate, "T"};
    generic.parameters.push_back(parameter);
    ir::BasicBlock genericEntry;
    genericEntry.id = 1;
    genericEntry.name = "entry";
    ir::Instruction load;
    load.opcode = ir::Opcode::Load;
    load.result = 2;
    load.type = {ir::TypeKind::Unknown, "unknown"};
    load.symbol = 1;
    load.operands = {3};
    genericEntry.instructions.push_back(load);
    ir::Terminator genericReturn;
    genericReturn.kind = ir::Terminator::Kind::Return;
    genericReturn.value = 2;
    genericEntry.terminator = genericReturn;
    generic.blocks.push_back(genericEntry);
    module.functions.push_back(generic);

    ir::Function mainFunction;
    mainFunction.symbol = 2;
    mainFunction.name = "main";
    mainFunction.returnType = {ir::TypeKind::Void, "void"};
    ir::BasicBlock mainEntry;
    mainEntry.id = 1;
    mainEntry.name = "entry";
    ir::Instruction call;
    call.opcode = ir::Opcode::Call;
    call.result = 1;
    call.type = {ir::TypeKind::Int, "i64"};
    call.symbol = 0;
    call.text = "identity";
    call.genericTypeArguments.push_back({"T", "int"});
    mainEntry.instructions.push_back(call);
    ir::Terminator mainReturn;
    mainReturn.kind = ir::Terminator::Kind::Return;
    mainEntry.terminator = mainReturn;
    mainFunction.blocks.push_back(mainEntry);
    module.functions.push_back(mainFunction);

    const auto collected = monomorphization::Collector::run(module);
    assert(collected.state == pipeline::StageState::Implemented);
    const auto specialized = monomorphization::Specializer::run(module);
    assert(specialized.state == pipeline::StageState::Implemented);
    assert(module.functions.size() == 3);
    assert(module.functions[0].isGenericTemplate);
    assert(!module.functions[2].isGenericTemplate);
    assert(module.functions[2].genericSpecializationOf == 0);
    assert(module.functions[2].genericParameters.empty());
    assert(module.functions[2].returnType.kind == ir::TypeKind::Int);
    assert(module.functions[2].parameters[0].type.kind == ir::TypeKind::Int);
    assert(module.functions[2].parameters[0].symbol != 1);
    assert(module.symbols[module.functions[2].parameters[0].symbol].declaredType == "int");
    assert(module.functions[1].blocks[0].instructions[0].symbol == module.functions[2].symbol);
    assert(module.functions[1].blocks[0].instructions[0].genericTypeArguments.empty());

    ir::Module invalid;
    ir::Function invalidCaller;
    invalidCaller.symbol = 0;
    ir::BasicBlock invalidBlock;
    invalidBlock.id = 1;
    ir::Instruction unresolved;
    unresolved.opcode = ir::Opcode::Call;
    unresolved.symbol = 99;
    unresolved.genericTypeArguments.push_back({"T", "unknown"});
    invalidBlock.instructions.push_back(unresolved);
    invalidCaller.blocks.push_back(invalidBlock);
    invalid.functions.push_back(invalidCaller);
    assert(monomorphization::Collector::run(invalid).state == pipeline::StageState::Failed);
    return 0;
}
