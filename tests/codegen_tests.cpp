#include "argonc/codegen/CodeGenerator.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#ifndef BASIC_C_COMPILER_PATH
#define BASIC_C_COMPILER_PATH "clang"
#endif

int main() {
    argonc::ir::Module module;
    argonc::ir::Function function;
    function.symbol = 1;
    function.name = "main";
    function.returnType = {argonc::ir::TypeKind::Void, "void"};

    argonc::ir::BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";

    argonc::ir::Instruction allocation;
    allocation.opcode = argonc::ir::Opcode::Allocate;
    allocation.result = 1;
    allocation.type = {argonc::ir::TypeKind::Pointer, "ptr"};
    allocation.text = "local";
    allocation.symbol = 0;
    entry.instructions.push_back(allocation);

    argonc::ir::Instruction initial;
    initial.opcode = argonc::ir::Opcode::Constant;
    initial.result = 2;
    initial.type = {argonc::ir::TypeKind::Int, "i64"};
    initial.text = "42";
    entry.instructions.push_back(initial);

    argonc::ir::Instruction store;
    store.opcode = argonc::ir::Opcode::Store;
    store.type = {argonc::ir::TypeKind::Void, "void"};
    store.operands = {1, 2};
    store.symbol = 0;
    entry.instructions.push_back(store);

    argonc::ir::Instruction load;
    load.opcode = argonc::ir::Opcode::Load;
    load.result = 3;
    load.type = {argonc::ir::TypeKind::Unknown, "unknown"};
    load.operands = {1};
    load.symbol = 0;
    entry.instructions.push_back(load);

    argonc::ir::Instruction secondField;
    secondField.opcode = argonc::ir::Opcode::Constant;
    secondField.result = 4;
    secondField.type = {argonc::ir::TypeKind::String, "string"};
    secondField.text = "\"Argon\"";
    entry.instructions.push_back(secondField);

    argonc::ir::Instruction controlString;
    controlString.opcode = argonc::ir::Opcode::Constant;
    controlString.result = 11;
    controlString.type = {argonc::ir::TypeKind::String, "string"};
    controlString.text = std::string("\"") + static_cast<char>(1) + "A\"";
    entry.instructions.push_back(controlString);

    argonc::ir::Instruction concatRight;
    concatRight.opcode = argonc::ir::Opcode::Constant;
    concatRight.result = 13;
    concatRight.type = {argonc::ir::TypeKind::String, "string"};
    concatRight.text = "\"Compiler\"";
    entry.instructions.push_back(concatRight);

    argonc::ir::Instruction concatenate;
    concatenate.opcode = argonc::ir::Opcode::Binary;
    concatenate.result = 14;
    concatenate.type = {argonc::ir::TypeKind::String, "string"};
    concatenate.operands = {4, 13};
    concatenate.text = "+";
    entry.instructions.push_back(concatenate);

    argonc::ir::Instruction compareStrings;
    compareStrings.opcode = argonc::ir::Opcode::Binary;
    compareStrings.result = 15;
    compareStrings.type = {argonc::ir::TypeKind::Bool, "bool"};
    compareStrings.operands = {4, 13};
    compareStrings.text = "==";
    entry.instructions.push_back(compareStrings);

    argonc::ir::Instruction stringIndex;
    stringIndex.opcode = argonc::ir::Opcode::Constant;
    stringIndex.result = 16;
    stringIndex.type = {argonc::ir::TypeKind::Int, "i64"};
    stringIndex.text = "1";
    entry.instructions.push_back(stringIndex);

    argonc::ir::Instruction indexedCharacter;
    indexedCharacter.opcode = argonc::ir::Opcode::GetIndex;
    indexedCharacter.result = 17;
    indexedCharacter.type = {argonc::ir::TypeKind::String, "string"};
    indexedCharacter.operands = {4, 16};
    entry.instructions.push_back(indexedCharacter);

    argonc::ir::TypeDeclaration direction;
    direction.symbol = 40;
    direction.name = "Direction";
    direction.kind = "enum";
    direction.members.push_back({41, "North", {argonc::ir::TypeKind::Unknown, "unknown"}});
    direction.members.push_back({42, "South", {argonc::ir::TypeKind::Unknown, "unknown"}});
    module.types.push_back(direction);

    argonc::ir::Instruction enumValue;
    enumValue.opcode = argonc::ir::Opcode::Constant;
    enumValue.result = 12;
    enumValue.type = {argonc::ir::TypeKind::Enum, "Direction"};
    enumValue.text = "1";
    entry.instructions.push_back(enumValue);

    argonc::ir::TypeDeclaration outcome;
    outcome.symbol = 50;
    outcome.name = "Outcome";
    outcome.kind = "enum";
    argonc::ir::TypeMember someVariant;
    someVariant.symbol = 51;
    someVariant.name = "Some";
    someVariant.payloadNames = {"value"};
    someVariant.payloadTypes = {{argonc::ir::TypeKind::Int, "i64"}};
    outcome.members.push_back(someVariant);
    argonc::ir::TypeMember noneVariant;
    noneVariant.symbol = 52;
    noneVariant.name = "None";
    outcome.members.push_back(noneVariant);
    module.types.push_back(outcome);

    argonc::ir::TypeDeclaration player;
    player.symbol = 20;
    player.name = "Player";
    player.kind = "struct";
    player.members.push_back({21, "score", {argonc::ir::TypeKind::Int, "i64"}});
    player.members.push_back({22, "switch", {argonc::ir::TypeKind::String, "string"}});
    module.types.push_back(player);

    argonc::ir::Instruction construct;
    construct.opcode = argonc::ir::Opcode::Call;
    construct.result = 5;
    construct.type = {argonc::ir::TypeKind::Unknown, "unknown"};
    construct.operands = {2, 4};
    construct.text = "Player";
    construct.symbol = 20;
    entry.instructions.push_back(construct);

    argonc::ir::Instruction getScore;
    getScore.opcode = argonc::ir::Opcode::GetMember;
    getScore.result = 6;
    getScore.type = {argonc::ir::TypeKind::Unknown, "unknown"};
    getScore.operands = {5};
    getScore.text = "score";
    entry.instructions.push_back(getScore);

    argonc::ir::Instruction aggregateAllocation;
    aggregateAllocation.opcode = argonc::ir::Opcode::Allocate;
    aggregateAllocation.result = 9;
    aggregateAllocation.type = {argonc::ir::TypeKind::Pointer, "ptr"};
    aggregateAllocation.symbol = 1;
    entry.instructions.push_back(aggregateAllocation);

    argonc::ir::Instruction aggregateStore;
    aggregateStore.opcode = argonc::ir::Opcode::Store;
    aggregateStore.type = {argonc::ir::TypeKind::Void, "void"};
    aggregateStore.operands = {9, 5};
    aggregateStore.symbol = 1;
    entry.instructions.push_back(aggregateStore);

    argonc::ir::Instruction aggregateLoad;
    aggregateLoad.opcode = argonc::ir::Opcode::Load;
    aggregateLoad.result = 10;
    aggregateLoad.type = {argonc::ir::TypeKind::Unknown, "unknown"};
    aggregateLoad.operands = {9};
    aggregateLoad.symbol = 1;
    entry.instructions.push_back(aggregateLoad);

    argonc::ir::Instruction setScore;
    setScore.opcode = argonc::ir::Opcode::SetMember;
    setScore.type = {argonc::ir::TypeKind::Void, "void"};
    setScore.operands = {10, 2};
    setScore.text = "score";
    entry.instructions.push_back(setScore);

    entry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    function.blocks.push_back(entry);
    argonc::semantic::SymbolInfo local;
    local.id = 0;
    local.name = "local";
    local.declaredType = "Int";
    module.symbols.push_back(local);
    argonc::semantic::SymbolInfo playerLocal;
    playerLocal.id = 1;
    playerLocal.name = "player";
    playerLocal.declaredType = "Player";
    module.symbols.push_back(playerLocal);
    module.functions.push_back(function);

    argonc::ir::Function helper;
    helper.symbol = 30;
    helper.name = "identity";
    helper.returnType = {argonc::ir::TypeKind::Int, "i64"};
    argonc::ir::Parameter parameter;
    parameter.value = 1;
    parameter.name = "value";
    parameter.type = {argonc::ir::TypeKind::Int, "i64"};
    helper.parameters.push_back(parameter);
    argonc::ir::BasicBlock helperEntry;
    helperEntry.id = 1;
    helperEntry.name = "entry";
    helperEntry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    helperEntry.terminator.value = 1;
    helper.blocks.push_back(helperEntry);
    module.functions.push_back(helper);

    argonc::semantic::SymbolInfo callbackSymbol;
    callbackSymbol.id = 2;
    callbackSymbol.name = "callback";
    callbackSymbol.declaredType = "function";
    module.symbols.push_back(callbackSymbol);

    argonc::ir::Function capturingFunction;
    capturingFunction.symbol = 60;
    capturingFunction.name = "capturing";
    capturingFunction.returnType = {argonc::ir::TypeKind::Int, "i64"};
    argonc::ir::Parameter capture;
    capture.symbol = 0;
    capture.name = "local";
    capture.type = {argonc::ir::TypeKind::Int, "i64"};
    capturingFunction.captures.push_back(capture);
    argonc::ir::BasicBlock captureEntry;
    captureEntry.id = 1;
    captureEntry.name = "entry";
    argonc::ir::Instruction captureAllocation;
    captureAllocation.opcode = argonc::ir::Opcode::Allocate;
    captureAllocation.result = 1;
    captureAllocation.type = {argonc::ir::TypeKind::Pointer, "ptr"};
    captureAllocation.symbol = 0;
    captureEntry.instructions.push_back(captureAllocation);
    argonc::ir::Instruction captureLoad;
    captureLoad.opcode = argonc::ir::Opcode::Load;
    captureLoad.result = 2;
    captureLoad.type = {argonc::ir::TypeKind::Int, "i64"};
    captureLoad.operands = {1};
    captureLoad.symbol = 0;
    captureEntry.instructions.push_back(captureLoad);
    captureEntry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    captureEntry.terminator.value = 2;
    capturingFunction.blocks.push_back(captureEntry);
    module.functions.push_back(capturingFunction);

    argonc::semantic::SymbolInfo asyncFunctionSymbol;
    asyncFunctionSymbol.id = 70;
    asyncFunctionSymbol.name = "asyncCompute";
    asyncFunctionSymbol.kind = argonc::semantic::SymbolKind::Function;
    module.symbols.push_back(asyncFunctionSymbol);

    argonc::ir::Function asyncCompute;
    asyncCompute.symbol = 70;
    asyncCompute.name = "asyncCompute";
    asyncCompute.isAsync = true;
    asyncCompute.returnType = {argonc::ir::TypeKind::Task, "int"};
    argonc::ir::BasicBlock asyncEntry;
    asyncEntry.id = 1;
    asyncEntry.name = "entry";
    argonc::ir::Instruction asyncValue;
    asyncValue.opcode = argonc::ir::Opcode::Constant;
    asyncValue.result = 1;
    asyncValue.type = {argonc::ir::TypeKind::Int, "i64"};
    asyncValue.text = "42";
    asyncEntry.instructions.push_back(asyncValue);
    argonc::ir::Instruction taskCreate;
    taskCreate.opcode = argonc::ir::Opcode::TaskConstruct;
    taskCreate.result = 2;
    taskCreate.type = {argonc::ir::TypeKind::Task, "int"};
    taskCreate.operands = {1};
    asyncEntry.instructions.push_back(taskCreate);
    asyncEntry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    asyncEntry.terminator.value = 2;
    asyncCompute.blocks.push_back(asyncEntry);
    module.functions.push_back(asyncCompute);

    argonc::semantic::SymbolInfo dynamicFunctionSymbol;
    dynamicFunctionSymbol.id = 71;
    dynamicFunctionSymbol.name = "dynamicApply";
    dynamicFunctionSymbol.kind = argonc::semantic::SymbolKind::Function;
    module.symbols.push_back(dynamicFunctionSymbol);
    argonc::semantic::SymbolInfo callbackParameterSymbol;
    callbackParameterSymbol.id = 72;
    callbackParameterSymbol.name = "callback";
    callbackParameterSymbol.kind = argonc::semantic::SymbolKind::Parameter;
    callbackParameterSymbol.declaredType = "Function<int,int>";
    module.symbols.push_back(callbackParameterSymbol);
    argonc::semantic::SymbolInfo valueParameterSymbol;
    valueParameterSymbol.id = 73;
    valueParameterSymbol.name = "value";
    valueParameterSymbol.kind = argonc::semantic::SymbolKind::Parameter;
    valueParameterSymbol.declaredType = "int";
    module.symbols.push_back(valueParameterSymbol);

    argonc::ir::Function dynamicApply;
    dynamicApply.symbol = 71;
    dynamicApply.name = "dynamicApply";
    dynamicApply.returnType = {argonc::ir::TypeKind::Int, "i64"};
    argonc::ir::Parameter callbackParameter;
    callbackParameter.value = 1;
    callbackParameter.symbol = 72;
    callbackParameter.name = "callback";
    callbackParameter.type = {
        argonc::ir::TypeKind::Pointer,
        "Function<int,int>"
    };
    dynamicApply.parameters.push_back(callbackParameter);
    argonc::ir::Parameter valueParameter;
    valueParameter.value = 2;
    valueParameter.symbol = 73;
    valueParameter.name = "value";
    valueParameter.type = {argonc::ir::TypeKind::Int, "i64"};
    dynamicApply.parameters.push_back(valueParameter);
    argonc::ir::BasicBlock dynamicEntry;
    dynamicEntry.id = 1;
    dynamicEntry.name = "entry";
    argonc::ir::Instruction dynamicInvoke;
    dynamicInvoke.opcode = argonc::ir::Opcode::IndirectCall;
    dynamicInvoke.result = 3;
    dynamicInvoke.type = {argonc::ir::TypeKind::Int, "i64"};
    dynamicInvoke.operands = {1, 2};
    dynamicEntry.instructions.push_back(dynamicInvoke);
    dynamicEntry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    dynamicEntry.terminator.value = 3;
    dynamicApply.blocks.push_back(dynamicEntry);
    module.functions.push_back(dynamicApply);

    argonc::ir::Instruction functionReference;
    functionReference.opcode = argonc::ir::Opcode::FunctionReference;
    functionReference.result = 7;
    functionReference.type = {argonc::ir::TypeKind::Pointer, "function"};
    functionReference.symbol = 30;
    module.functions.front().blocks.front().instructions.push_back(functionReference);

    argonc::ir::Instruction indirectCall;
    indirectCall.opcode = argonc::ir::Opcode::IndirectCall;
    indirectCall.result = 8;
    indirectCall.type = {argonc::ir::TypeKind::Unknown, "unknown"};
    indirectCall.operands = {7, 2};
    module.functions.front().blocks.front().instructions.push_back(indirectCall);

    argonc::ir::Instruction callbackAllocation;
    callbackAllocation.opcode = argonc::ir::Opcode::Allocate;
    callbackAllocation.result = 38;
    callbackAllocation.type = {argonc::ir::TypeKind::Pointer, "ptr"};
    callbackAllocation.symbol = 2;
    module.functions.front().blocks.front().instructions.push_back(callbackAllocation);

    argonc::ir::Instruction capturingReference;
    capturingReference.opcode = argonc::ir::Opcode::FunctionReference;
    capturingReference.result = 37;
    capturingReference.type = {argonc::ir::TypeKind::Pointer, "function"};
    capturingReference.symbol = 60;
    module.functions.front().blocks.front().instructions.push_back(capturingReference);

    argonc::ir::Instruction callbackStore;
    callbackStore.opcode = argonc::ir::Opcode::Store;
    callbackStore.type = {argonc::ir::TypeKind::Void, "void"};
    callbackStore.operands = {38, 37};
    callbackStore.symbol = 2;
    module.functions.front().blocks.front().instructions.push_back(callbackStore);

    argonc::ir::Instruction callbackLoad;
    callbackLoad.opcode = argonc::ir::Opcode::Load;
    callbackLoad.result = 39;
    callbackLoad.type = {argonc::ir::TypeKind::Unknown, "unknown"};
    callbackLoad.operands = {38};
    callbackLoad.symbol = 2;
    module.functions.front().blocks.front().instructions.push_back(callbackLoad);

    argonc::ir::Instruction capturedIndirectCall;
    capturedIndirectCall.opcode = argonc::ir::Opcode::IndirectCall;
    capturedIndirectCall.result = 40;
    capturedIndirectCall.type = {argonc::ir::TypeKind::Int, "i64"};
    capturedIndirectCall.operands = {39};
    module.functions.front().blocks.front().instructions.push_back(capturedIndirectCall);

    argonc::ir::Instruction capturedDirectCall;
    capturedDirectCall.opcode = argonc::ir::Opcode::Call;
    capturedDirectCall.result = 41;
    capturedDirectCall.type = {argonc::ir::TypeKind::Int, "i64"};
    capturedDirectCall.symbol = 60;
    module.functions.front().blocks.front().instructions.push_back(capturedDirectCall);

    argonc::ir::Instruction asyncCall;
    asyncCall.opcode = argonc::ir::Opcode::Call;
    asyncCall.result = 42;
    asyncCall.type = {argonc::ir::TypeKind::Task, "int"};
    asyncCall.symbol = 70;
    module.functions.front().blocks.front().instructions.push_back(asyncCall);

    argonc::ir::Instruction asyncGet;
    asyncGet.opcode = argonc::ir::Opcode::TaskGet;
    asyncGet.result = 43;
    asyncGet.type = {argonc::ir::TypeKind::Int, "i64"};
    asyncGet.operands = {42};
    module.functions.front().blocks.front().instructions.push_back(asyncGet);

    argonc::ir::Instruction arrayFirst;
    arrayFirst.opcode = argonc::ir::Opcode::Constant;
    arrayFirst.result = 25;
    arrayFirst.type = {argonc::ir::TypeKind::Int, "i64"};
    arrayFirst.text = "1";
    module.functions.front().blocks.front().instructions.push_back(arrayFirst);

    argonc::ir::Instruction arraySecond;
    arraySecond.opcode = argonc::ir::Opcode::Constant;
    arraySecond.result = 26;
    arraySecond.type = {argonc::ir::TypeKind::Int, "i64"};
    arraySecond.text = "2";
    module.functions.front().blocks.front().instructions.push_back(arraySecond);

    argonc::ir::Instruction arrayConstruct;
    arrayConstruct.opcode = argonc::ir::Opcode::ArrayConstruct;
    arrayConstruct.result = 27;
    arrayConstruct.type = {argonc::ir::TypeKind::Array, "i64"};
    arrayConstruct.operands = {25, 26};
    module.functions.front().blocks.front().instructions.push_back(arrayConstruct);

    argonc::ir::Instruction arrayIndex;
    arrayIndex.opcode = argonc::ir::Opcode::Constant;
    arrayIndex.result = 28;
    arrayIndex.type = {argonc::ir::TypeKind::Int, "i64"};
    arrayIndex.text = "1";
    module.functions.front().blocks.front().instructions.push_back(arrayIndex);

    argonc::ir::Instruction arrayRead;
    arrayRead.opcode = argonc::ir::Opcode::GetIndex;
    arrayRead.result = 29;
    arrayRead.type = {argonc::ir::TypeKind::Int, "i64"};
    arrayRead.operands = {27, 28};
    module.functions.front().blocks.front().instructions.push_back(arrayRead);

    argonc::ir::Instruction arrayWrite;
    arrayWrite.opcode = argonc::ir::Opcode::SetIndex;
    arrayWrite.type = {argonc::ir::TypeKind::Void, "void"};
    arrayWrite.operands = {27, 28, 25};
    module.functions.front().blocks.front().instructions.push_back(arrayWrite);

    argonc::ir::Instruction arrayIterator;
    arrayIterator.opcode = argonc::ir::Opcode::IteratorBegin;
    arrayIterator.result = 30;
    arrayIterator.type = {argonc::ir::TypeKind::Iterator, "i64"};
    arrayIterator.operands = {27};
    module.functions.front().blocks.front().instructions.push_back(arrayIterator);

    argonc::ir::Instruction iteratorHasNext;
    iteratorHasNext.opcode = argonc::ir::Opcode::IteratorHasNext;
    iteratorHasNext.result = 31;
    iteratorHasNext.type = {argonc::ir::TypeKind::Bool, "bool"};
    iteratorHasNext.operands = {30};
    module.functions.front().blocks.front().instructions.push_back(iteratorHasNext);

    argonc::ir::Instruction iteratorNext;
    iteratorNext.opcode = argonc::ir::Opcode::IteratorNext;
    iteratorNext.result = 32;
    iteratorNext.type = {argonc::ir::TypeKind::Int, "i64"};
    iteratorNext.operands = {30};
    module.functions.front().blocks.front().instructions.push_back(iteratorNext);

    argonc::ir::Instruction arrayLength;
    arrayLength.opcode = argonc::ir::Opcode::GetMember;
    arrayLength.result = 33;
    arrayLength.type = {argonc::ir::TypeKind::Int, "i64"};
    arrayLength.operands = {27};
    arrayLength.text = "length";
    module.functions.front().blocks.front().instructions.push_back(arrayLength);

    argonc::ir::Instruction enumPayload;
    enumPayload.opcode = argonc::ir::Opcode::EnumConstruct;
    enumPayload.result = 34;
    enumPayload.type = {argonc::ir::TypeKind::Aggregate, "Outcome"};
    enumPayload.operands = {25};
    enumPayload.symbol = 51;
    module.functions.front().blocks.front().instructions.push_back(enumPayload);

    argonc::ir::Instruction enumEmpty;
    enumEmpty.opcode = argonc::ir::Opcode::EnumConstruct;
    enumEmpty.result = 35;
    enumEmpty.type = {argonc::ir::TypeKind::Aggregate, "Outcome"};
    enumEmpty.symbol = 52;
    module.functions.front().blocks.front().instructions.push_back(enumEmpty);

    argonc::ir::Instruction enumCompare;
    enumCompare.opcode = argonc::ir::Opcode::Binary;
    enumCompare.result = 36;
    enumCompare.type = {argonc::ir::TypeKind::Bool, "bool"};
    enumCompare.operands = {34, 35};
    enumCompare.text = "==";
    module.functions.front().blocks.front().instructions.push_back(enumCompare);

    const auto generated = argonc::codegen::CBackend{}.generate(module);
    assert(generated.ok());
    assert(!generated.source.empty());
    assert(generated.source.find("int main(void)") != std::string::npos);
    assert(generated.source.find("argon_fn_1") != std::string::npos);
    assert(generated.source.find("slot_0") != std::string::npos);
    assert(generated.source.find("malloc") == std::string::npos);
    assert(generated.source.find("struct argon_type_Player") != std::string::npos);
    assert(generated.source.find("static const int64_t argon_enum_Direction_North = 0;") != std::string::npos);
    assert(generated.source.find("static const int64_t argon_enum_Direction_South = 1;") != std::string::npos);
    assert(generated.source.find("int64_t v12 = {0};") != std::string::npos);
    assert(generated.source.find("v12 = 1;") != std::string::npos);
    assert(generated.source.find("__builtin_alloca") != std::string::npos);
    assert(generated.source.find("memcpy(v14_storage") != std::string::npos);
    assert(generated.source.find("strcmp(v4, v13) == 0") != std::string::npos);
    assert(generated.source.find("v17_storage[0] = v4[v16]") != std::string::npos);
    assert(generated.source.find("v17_storage[1] = '\\0'") != std::string::npos);
    assert(generated.source.find(".score = v2") != std::string::npos);
    assert(generated.source.find(".argon_switch_a5a87ac5b0b379b1 = v4") != std::string::npos);
    assert(generated.source.find("v11 = \"\\001A\";") != std::string::npos);
    assert(generated.source.find("v6 = v5.score") != std::string::npos);
    assert(generated.source.find("slot_1.score = v2") != std::string::npos);
    assert(generated.source.find("struct argon_closure v7 = {0};") != std::string::npos);
    assert(generated.source.find("((int64_t (*) (void *, int64_t))v7.function)(v7.environment, v2)") != std::string::npos);
    assert(generated.source.find("struct argon_array") != std::string::npos);
    assert(generated.source.find("struct argon_iterator") != std::string::npos);
    assert(generated.source.find("v27 = (struct argon_array)") != std::string::npos);
    assert(generated.source.find("v29 = *((int64_t *)v27.data + v28)") != std::string::npos);
    assert(generated.source.find("v30 = &(struct argon_iterator)") != std::string::npos);
    assert(generated.source.find("v31 = v30->index") != std::string::npos);
    assert(generated.source.find("v32 = *((int64_t *)v30->array.data") != std::string::npos);
    assert(generated.source.find("v33 = v27.length") != std::string::npos);
    assert(generated.source.find("struct argon_type_Outcome") != std::string::npos);
    assert(generated.source.find(".payload.Some = {.value = v25}") != std::string::npos);
    assert(generated.source.find("v36 = (v34.tag == v35.tag)") != std::string::npos);
    assert(generated.source.find("struct argon_closure") != std::string::npos);
    assert(generated.source.find("struct argon_env_60") != std::string::npos);
    assert(generated.source.find("->capture_0") != std::string::npos);
    assert(generated.source.find(".environment = &(struct argon_env_60)") != std::string::npos);
    assert(generated.source.find("v39.function") != std::string::npos);
    assert(generated.source.find("struct argon_task_int") != std::string::npos);
    assert(generated.source.find(".result = v1") != std::string::npos);
    assert(generated.source.find("if (!v42.completed) __builtin_trap()") != std::string::npos);
    assert(generated.source.find("struct argon_closure v1") != std::string::npos);
    assert(generated.source.find("v1.has_environment") != std::string::npos);
    assert(generated.source.find("((int64_t (*) (void *, int64_t))v1.function)") != std::string::npos);


    const std::string generatedPath = "argonc_codegen_generated_test.c";
    {
        std::ofstream generatedFile(generatedPath);
        assert(generatedFile.good());
        generatedFile << generated.source;
    }
    const std::string compileCommand =
        std::string(BASIC_C_COMPILER_PATH) +
        " -std=c11 -Werror -fsyntax-only " + generatedPath;
    const int compileStatus = std::system(compileCommand.c_str());
    std::remove(generatedPath.c_str());
    assert(compileStatus == 0);

    // An empty module cannot become an executable because it has no entry point.
    const argonc::ir::Module empty;
    const auto missingMain = argonc::codegen::CBackend{}.generate(empty);
    assert(!missingMain.ok());
    assert(missingMain.source.empty());

    // A by-value recursive aggregate has no finite C object layout.
    auto recursiveLayout = module;
    recursiveLayout.types[2].members.push_back({
        23, "next", {argonc::ir::TypeKind::Aggregate, "Player"}
    });
    const auto recursiveResult =
        argonc::codegen::CBackend{}.generate(recursiveLayout);
    assert(!recursiveResult.ok());
    assert(recursiveResult.source.empty());
    assert(recursiveResult.diagnostics.front().message.find(
        "Recursive by-value struct layout") != std::string::npos);

    // Aggregate fields must resolve to declarations in the same module.
    auto missingAggregate = module;
    missingAggregate.types[2].members.push_back({
        24, "unknown", {argonc::ir::TypeKind::Aggregate, "MissingType"}
    });
    const auto missingAggregateResult =
        argonc::codegen::CBackend{}.generate(missingAggregate);
    assert(!missingAggregateResult.ok());
    assert(missingAggregateResult.source.empty());
    assert(missingAggregateResult.diagnostics.front().message.find(
        "undeclared aggregate type") != std::string::npos);

    // Stack-backed arrays cannot escape through a function return.
    argonc::ir::Module escapingArray;
    argonc::ir::Function arrayFactory;
    arrayFactory.symbol = 1;
    arrayFactory.name = "main";
    arrayFactory.returnType = {argonc::ir::TypeKind::Array, "int"};
    argonc::ir::BasicBlock arrayEntry;
    arrayEntry.id = 1;
    arrayEntry.name = "entry";
    argonc::ir::Instruction arrayElement;
    arrayElement.opcode = argonc::ir::Opcode::Constant;
    arrayElement.result = 1;
    arrayElement.type = {argonc::ir::TypeKind::Int, "i64"};
    arrayElement.text = "7";
    arrayEntry.instructions.push_back(arrayElement);
    argonc::ir::Instruction arrayValue;
    arrayValue.opcode = argonc::ir::Opcode::ArrayConstruct;
    arrayValue.result = 2;
    arrayValue.type = {argonc::ir::TypeKind::Array, "int"};
    arrayValue.operands = {1};
    arrayEntry.instructions.push_back(arrayValue);
    arrayEntry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    arrayEntry.terminator.value = 2;
    arrayFactory.blocks.push_back(arrayEntry);
    escapingArray.functions.push_back(arrayFactory);
    const auto escapingArrayResult =
        argonc::codegen::CBackend{}.generate(escapingArray);
    assert(!escapingArrayResult.ok());
    assert(escapingArrayResult.source.empty());
    assert(escapingArrayResult.diagnostics.front().message.find(
        "stack-backed") != std::string::npos);

    return 0;
}
