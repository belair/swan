#include "basicc/codegen/CodeGenerator.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#ifndef BASIC_C_COMPILER_PATH
#define BASIC_C_COMPILER_PATH "clang"
#endif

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

    basicc::ir::Instruction secondField;
    secondField.opcode = basicc::ir::Opcode::Constant;
    secondField.result = 4;
    secondField.type = {basicc::ir::TypeKind::String, "string"};
    secondField.text = "\"Swan\"";
    entry.instructions.push_back(secondField);

    basicc::ir::Instruction controlString;
    controlString.opcode = basicc::ir::Opcode::Constant;
    controlString.result = 11;
    controlString.type = {basicc::ir::TypeKind::String, "string"};
    controlString.text = std::string("\"") + static_cast<char>(1) + "A\"";
    entry.instructions.push_back(controlString);

    basicc::ir::Instruction concatRight;
    concatRight.opcode = basicc::ir::Opcode::Constant;
    concatRight.result = 13;
    concatRight.type = {basicc::ir::TypeKind::String, "string"};
    concatRight.text = "\"Compiler\"";
    entry.instructions.push_back(concatRight);

    basicc::ir::Instruction concatenate;
    concatenate.opcode = basicc::ir::Opcode::Binary;
    concatenate.result = 14;
    concatenate.type = {basicc::ir::TypeKind::String, "string"};
    concatenate.operands = {4, 13};
    concatenate.text = "+";
    entry.instructions.push_back(concatenate);

    basicc::ir::Instruction compareStrings;
    compareStrings.opcode = basicc::ir::Opcode::Binary;
    compareStrings.result = 15;
    compareStrings.type = {basicc::ir::TypeKind::Bool, "bool"};
    compareStrings.operands = {4, 13};
    compareStrings.text = "==";
    entry.instructions.push_back(compareStrings);

    basicc::ir::Instruction stringIndex;
    stringIndex.opcode = basicc::ir::Opcode::Constant;
    stringIndex.result = 16;
    stringIndex.type = {basicc::ir::TypeKind::Int, "i64"};
    stringIndex.text = "1";
    entry.instructions.push_back(stringIndex);

    basicc::ir::Instruction indexedCharacter;
    indexedCharacter.opcode = basicc::ir::Opcode::GetIndex;
    indexedCharacter.result = 17;
    indexedCharacter.type = {basicc::ir::TypeKind::String, "string"};
    indexedCharacter.operands = {4, 16};
    entry.instructions.push_back(indexedCharacter);

    basicc::ir::TypeDeclaration direction;
    direction.symbol = 40;
    direction.name = "Direction";
    direction.kind = "enum";
    direction.members.push_back({41, "North", {basicc::ir::TypeKind::Unknown, "unknown"}});
    direction.members.push_back({42, "South", {basicc::ir::TypeKind::Unknown, "unknown"}});
    module.types.push_back(direction);

    basicc::ir::Instruction enumValue;
    enumValue.opcode = basicc::ir::Opcode::Constant;
    enumValue.result = 12;
    enumValue.type = {basicc::ir::TypeKind::Enum, "Direction"};
    enumValue.text = "1";
    entry.instructions.push_back(enumValue);

    basicc::ir::TypeDeclaration outcome;
    outcome.symbol = 50;
    outcome.name = "Outcome";
    outcome.kind = "enum";
    basicc::ir::TypeMember someVariant;
    someVariant.symbol = 51;
    someVariant.name = "Some";
    someVariant.payloadNames = {"value"};
    someVariant.payloadTypes = {{basicc::ir::TypeKind::Int, "i64"}};
    outcome.members.push_back(someVariant);
    basicc::ir::TypeMember noneVariant;
    noneVariant.symbol = 52;
    noneVariant.name = "None";
    outcome.members.push_back(noneVariant);
    module.types.push_back(outcome);

    basicc::ir::TypeDeclaration player;
    player.symbol = 20;
    player.name = "Player";
    player.kind = "struct";
    player.members.push_back({21, "score", {basicc::ir::TypeKind::Int, "i64"}});
    player.members.push_back({22, "switch", {basicc::ir::TypeKind::String, "string"}});
    module.types.push_back(player);

    basicc::ir::Instruction construct;
    construct.opcode = basicc::ir::Opcode::Call;
    construct.result = 5;
    construct.type = {basicc::ir::TypeKind::Unknown, "unknown"};
    construct.operands = {2, 4};
    construct.text = "Player";
    construct.symbol = 20;
    entry.instructions.push_back(construct);

    basicc::ir::Instruction getScore;
    getScore.opcode = basicc::ir::Opcode::GetMember;
    getScore.result = 6;
    getScore.type = {basicc::ir::TypeKind::Unknown, "unknown"};
    getScore.operands = {5};
    getScore.text = "score";
    entry.instructions.push_back(getScore);

    basicc::ir::Instruction aggregateAllocation;
    aggregateAllocation.opcode = basicc::ir::Opcode::Allocate;
    aggregateAllocation.result = 9;
    aggregateAllocation.type = {basicc::ir::TypeKind::Pointer, "ptr"};
    aggregateAllocation.symbol = 1;
    entry.instructions.push_back(aggregateAllocation);

    basicc::ir::Instruction aggregateStore;
    aggregateStore.opcode = basicc::ir::Opcode::Store;
    aggregateStore.type = {basicc::ir::TypeKind::Void, "void"};
    aggregateStore.operands = {9, 5};
    aggregateStore.symbol = 1;
    entry.instructions.push_back(aggregateStore);

    basicc::ir::Instruction aggregateLoad;
    aggregateLoad.opcode = basicc::ir::Opcode::Load;
    aggregateLoad.result = 10;
    aggregateLoad.type = {basicc::ir::TypeKind::Unknown, "unknown"};
    aggregateLoad.operands = {9};
    aggregateLoad.symbol = 1;
    entry.instructions.push_back(aggregateLoad);

    basicc::ir::Instruction setScore;
    setScore.opcode = basicc::ir::Opcode::SetMember;
    setScore.type = {basicc::ir::TypeKind::Void, "void"};
    setScore.operands = {10, 2};
    setScore.text = "score";
    entry.instructions.push_back(setScore);

    entry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    function.blocks.push_back(entry);
    basicc::semantic::SymbolInfo local;
    local.id = 0;
    local.name = "local";
    local.declaredType = "Int";
    module.symbols.push_back(local);
    basicc::semantic::SymbolInfo playerLocal;
    playerLocal.id = 1;
    playerLocal.name = "player";
    playerLocal.declaredType = "Player";
    module.symbols.push_back(playerLocal);
    module.functions.push_back(function);

    basicc::ir::Function helper;
    helper.symbol = 30;
    helper.name = "identity";
    helper.returnType = {basicc::ir::TypeKind::Int, "i64"};
    basicc::ir::Parameter parameter;
    parameter.value = 1;
    parameter.name = "value";
    parameter.type = {basicc::ir::TypeKind::Int, "i64"};
    helper.parameters.push_back(parameter);
    basicc::ir::BasicBlock helperEntry;
    helperEntry.id = 1;
    helperEntry.name = "entry";
    helperEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    helperEntry.terminator.value = 1;
    helper.blocks.push_back(helperEntry);
    module.functions.push_back(helper);

    basicc::semantic::SymbolInfo callbackSymbol;
    callbackSymbol.id = 2;
    callbackSymbol.name = "callback";
    callbackSymbol.declaredType = "function";
    module.symbols.push_back(callbackSymbol);

    basicc::ir::Function capturingFunction;
    capturingFunction.symbol = 60;
    capturingFunction.name = "capturing";
    capturingFunction.returnType = {basicc::ir::TypeKind::Int, "i64"};
    basicc::ir::Parameter capture;
    capture.symbol = 0;
    capture.name = "local";
    capture.type = {basicc::ir::TypeKind::Int, "i64"};
    capturingFunction.captures.push_back(capture);
    basicc::ir::BasicBlock captureEntry;
    captureEntry.id = 1;
    captureEntry.name = "entry";
    basicc::ir::Instruction captureAllocation;
    captureAllocation.opcode = basicc::ir::Opcode::Allocate;
    captureAllocation.result = 1;
    captureAllocation.type = {basicc::ir::TypeKind::Pointer, "ptr"};
    captureAllocation.symbol = 0;
    captureEntry.instructions.push_back(captureAllocation);
    basicc::ir::Instruction captureLoad;
    captureLoad.opcode = basicc::ir::Opcode::Load;
    captureLoad.result = 2;
    captureLoad.type = {basicc::ir::TypeKind::Int, "i64"};
    captureLoad.operands = {1};
    captureLoad.symbol = 0;
    captureEntry.instructions.push_back(captureLoad);
    captureEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    captureEntry.terminator.value = 2;
    capturingFunction.blocks.push_back(captureEntry);
    module.functions.push_back(capturingFunction);

    basicc::semantic::SymbolInfo asyncFunctionSymbol;
    asyncFunctionSymbol.id = 70;
    asyncFunctionSymbol.name = "asyncCompute";
    asyncFunctionSymbol.kind = basicc::semantic::SymbolKind::Function;
    module.symbols.push_back(asyncFunctionSymbol);

    basicc::ir::Function asyncCompute;
    asyncCompute.symbol = 70;
    asyncCompute.name = "asyncCompute";
    asyncCompute.isAsync = true;
    asyncCompute.returnType = {basicc::ir::TypeKind::Task, "int"};
    basicc::ir::BasicBlock asyncEntry;
    asyncEntry.id = 1;
    asyncEntry.name = "entry";
    basicc::ir::Instruction asyncValue;
    asyncValue.opcode = basicc::ir::Opcode::Constant;
    asyncValue.result = 1;
    asyncValue.type = {basicc::ir::TypeKind::Int, "i64"};
    asyncValue.text = "42";
    asyncEntry.instructions.push_back(asyncValue);
    basicc::ir::Instruction taskCreate;
    taskCreate.opcode = basicc::ir::Opcode::TaskConstruct;
    taskCreate.result = 2;
    taskCreate.type = {basicc::ir::TypeKind::Task, "int"};
    taskCreate.operands = {1};
    asyncEntry.instructions.push_back(taskCreate);
    asyncEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    asyncEntry.terminator.value = 2;
    asyncCompute.blocks.push_back(asyncEntry);
    module.functions.push_back(asyncCompute);

    basicc::semantic::SymbolInfo dynamicFunctionSymbol;
    dynamicFunctionSymbol.id = 71;
    dynamicFunctionSymbol.name = "dynamicApply";
    dynamicFunctionSymbol.kind = basicc::semantic::SymbolKind::Function;
    module.symbols.push_back(dynamicFunctionSymbol);
    basicc::semantic::SymbolInfo callbackParameterSymbol;
    callbackParameterSymbol.id = 72;
    callbackParameterSymbol.name = "callback";
    callbackParameterSymbol.kind = basicc::semantic::SymbolKind::Parameter;
    callbackParameterSymbol.declaredType = "Function<int,int>";
    module.symbols.push_back(callbackParameterSymbol);
    basicc::semantic::SymbolInfo valueParameterSymbol;
    valueParameterSymbol.id = 73;
    valueParameterSymbol.name = "value";
    valueParameterSymbol.kind = basicc::semantic::SymbolKind::Parameter;
    valueParameterSymbol.declaredType = "int";
    module.symbols.push_back(valueParameterSymbol);

    basicc::ir::Function dynamicApply;
    dynamicApply.symbol = 71;
    dynamicApply.name = "dynamicApply";
    dynamicApply.returnType = {basicc::ir::TypeKind::Int, "i64"};
    basicc::ir::Parameter callbackParameter;
    callbackParameter.value = 1;
    callbackParameter.symbol = 72;
    callbackParameter.name = "callback";
    callbackParameter.type = {
        basicc::ir::TypeKind::Pointer,
        "Function<int,int>"
    };
    dynamicApply.parameters.push_back(callbackParameter);
    basicc::ir::Parameter valueParameter;
    valueParameter.value = 2;
    valueParameter.symbol = 73;
    valueParameter.name = "value";
    valueParameter.type = {basicc::ir::TypeKind::Int, "i64"};
    dynamicApply.parameters.push_back(valueParameter);
    basicc::ir::BasicBlock dynamicEntry;
    dynamicEntry.id = 1;
    dynamicEntry.name = "entry";
    basicc::ir::Instruction dynamicInvoke;
    dynamicInvoke.opcode = basicc::ir::Opcode::IndirectCall;
    dynamicInvoke.result = 3;
    dynamicInvoke.type = {basicc::ir::TypeKind::Int, "i64"};
    dynamicInvoke.operands = {1, 2};
    dynamicEntry.instructions.push_back(dynamicInvoke);
    dynamicEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    dynamicEntry.terminator.value = 3;
    dynamicApply.blocks.push_back(dynamicEntry);
    module.functions.push_back(dynamicApply);

    basicc::ir::Instruction functionReference;
    functionReference.opcode = basicc::ir::Opcode::FunctionReference;
    functionReference.result = 7;
    functionReference.type = {basicc::ir::TypeKind::Pointer, "function"};
    functionReference.symbol = 30;
    module.functions.front().blocks.front().instructions.push_back(functionReference);

    basicc::ir::Instruction indirectCall;
    indirectCall.opcode = basicc::ir::Opcode::IndirectCall;
    indirectCall.result = 8;
    indirectCall.type = {basicc::ir::TypeKind::Unknown, "unknown"};
    indirectCall.operands = {7, 2};
    module.functions.front().blocks.front().instructions.push_back(indirectCall);

    basicc::ir::Instruction callbackAllocation;
    callbackAllocation.opcode = basicc::ir::Opcode::Allocate;
    callbackAllocation.result = 38;
    callbackAllocation.type = {basicc::ir::TypeKind::Pointer, "ptr"};
    callbackAllocation.symbol = 2;
    module.functions.front().blocks.front().instructions.push_back(callbackAllocation);

    basicc::ir::Instruction capturingReference;
    capturingReference.opcode = basicc::ir::Opcode::FunctionReference;
    capturingReference.result = 37;
    capturingReference.type = {basicc::ir::TypeKind::Pointer, "function"};
    capturingReference.symbol = 60;
    module.functions.front().blocks.front().instructions.push_back(capturingReference);

    basicc::ir::Instruction callbackStore;
    callbackStore.opcode = basicc::ir::Opcode::Store;
    callbackStore.type = {basicc::ir::TypeKind::Void, "void"};
    callbackStore.operands = {38, 37};
    callbackStore.symbol = 2;
    module.functions.front().blocks.front().instructions.push_back(callbackStore);

    basicc::ir::Instruction callbackLoad;
    callbackLoad.opcode = basicc::ir::Opcode::Load;
    callbackLoad.result = 39;
    callbackLoad.type = {basicc::ir::TypeKind::Unknown, "unknown"};
    callbackLoad.operands = {38};
    callbackLoad.symbol = 2;
    module.functions.front().blocks.front().instructions.push_back(callbackLoad);

    basicc::ir::Instruction capturedIndirectCall;
    capturedIndirectCall.opcode = basicc::ir::Opcode::IndirectCall;
    capturedIndirectCall.result = 40;
    capturedIndirectCall.type = {basicc::ir::TypeKind::Int, "i64"};
    capturedIndirectCall.operands = {39};
    module.functions.front().blocks.front().instructions.push_back(capturedIndirectCall);

    basicc::ir::Instruction capturedDirectCall;
    capturedDirectCall.opcode = basicc::ir::Opcode::Call;
    capturedDirectCall.result = 41;
    capturedDirectCall.type = {basicc::ir::TypeKind::Int, "i64"};
    capturedDirectCall.symbol = 60;
    module.functions.front().blocks.front().instructions.push_back(capturedDirectCall);

    basicc::ir::Instruction asyncCall;
    asyncCall.opcode = basicc::ir::Opcode::Call;
    asyncCall.result = 42;
    asyncCall.type = {basicc::ir::TypeKind::Task, "int"};
    asyncCall.symbol = 70;
    module.functions.front().blocks.front().instructions.push_back(asyncCall);

    basicc::ir::Instruction asyncGet;
    asyncGet.opcode = basicc::ir::Opcode::TaskGet;
    asyncGet.result = 43;
    asyncGet.type = {basicc::ir::TypeKind::Int, "i64"};
    asyncGet.operands = {42};
    module.functions.front().blocks.front().instructions.push_back(asyncGet);

    basicc::ir::Instruction arrayFirst;
    arrayFirst.opcode = basicc::ir::Opcode::Constant;
    arrayFirst.result = 25;
    arrayFirst.type = {basicc::ir::TypeKind::Int, "i64"};
    arrayFirst.text = "1";
    module.functions.front().blocks.front().instructions.push_back(arrayFirst);

    basicc::ir::Instruction arraySecond;
    arraySecond.opcode = basicc::ir::Opcode::Constant;
    arraySecond.result = 26;
    arraySecond.type = {basicc::ir::TypeKind::Int, "i64"};
    arraySecond.text = "2";
    module.functions.front().blocks.front().instructions.push_back(arraySecond);

    basicc::ir::Instruction arrayConstruct;
    arrayConstruct.opcode = basicc::ir::Opcode::ArrayConstruct;
    arrayConstruct.result = 27;
    arrayConstruct.type = {basicc::ir::TypeKind::Array, "i64"};
    arrayConstruct.operands = {25, 26};
    module.functions.front().blocks.front().instructions.push_back(arrayConstruct);

    basicc::ir::Instruction arrayIndex;
    arrayIndex.opcode = basicc::ir::Opcode::Constant;
    arrayIndex.result = 28;
    arrayIndex.type = {basicc::ir::TypeKind::Int, "i64"};
    arrayIndex.text = "1";
    module.functions.front().blocks.front().instructions.push_back(arrayIndex);

    basicc::ir::Instruction arrayRead;
    arrayRead.opcode = basicc::ir::Opcode::GetIndex;
    arrayRead.result = 29;
    arrayRead.type = {basicc::ir::TypeKind::Int, "i64"};
    arrayRead.operands = {27, 28};
    module.functions.front().blocks.front().instructions.push_back(arrayRead);

    basicc::ir::Instruction arrayWrite;
    arrayWrite.opcode = basicc::ir::Opcode::SetIndex;
    arrayWrite.type = {basicc::ir::TypeKind::Void, "void"};
    arrayWrite.operands = {27, 28, 25};
    module.functions.front().blocks.front().instructions.push_back(arrayWrite);

    basicc::ir::Instruction arrayIterator;
    arrayIterator.opcode = basicc::ir::Opcode::IteratorBegin;
    arrayIterator.result = 30;
    arrayIterator.type = {basicc::ir::TypeKind::Iterator, "i64"};
    arrayIterator.operands = {27};
    module.functions.front().blocks.front().instructions.push_back(arrayIterator);

    basicc::ir::Instruction iteratorHasNext;
    iteratorHasNext.opcode = basicc::ir::Opcode::IteratorHasNext;
    iteratorHasNext.result = 31;
    iteratorHasNext.type = {basicc::ir::TypeKind::Bool, "bool"};
    iteratorHasNext.operands = {30};
    module.functions.front().blocks.front().instructions.push_back(iteratorHasNext);

    basicc::ir::Instruction iteratorNext;
    iteratorNext.opcode = basicc::ir::Opcode::IteratorNext;
    iteratorNext.result = 32;
    iteratorNext.type = {basicc::ir::TypeKind::Int, "i64"};
    iteratorNext.operands = {30};
    module.functions.front().blocks.front().instructions.push_back(iteratorNext);

    basicc::ir::Instruction arrayLength;
    arrayLength.opcode = basicc::ir::Opcode::GetMember;
    arrayLength.result = 33;
    arrayLength.type = {basicc::ir::TypeKind::Int, "i64"};
    arrayLength.operands = {27};
    arrayLength.text = "length";
    module.functions.front().blocks.front().instructions.push_back(arrayLength);

    basicc::ir::Instruction enumPayload;
    enumPayload.opcode = basicc::ir::Opcode::EnumConstruct;
    enumPayload.result = 34;
    enumPayload.type = {basicc::ir::TypeKind::Aggregate, "Outcome"};
    enumPayload.operands = {25};
    enumPayload.symbol = 51;
    module.functions.front().blocks.front().instructions.push_back(enumPayload);

    basicc::ir::Instruction enumEmpty;
    enumEmpty.opcode = basicc::ir::Opcode::EnumConstruct;
    enumEmpty.result = 35;
    enumEmpty.type = {basicc::ir::TypeKind::Aggregate, "Outcome"};
    enumEmpty.symbol = 52;
    module.functions.front().blocks.front().instructions.push_back(enumEmpty);

    basicc::ir::Instruction enumCompare;
    enumCompare.opcode = basicc::ir::Opcode::Binary;
    enumCompare.result = 36;
    enumCompare.type = {basicc::ir::TypeKind::Bool, "bool"};
    enumCompare.operands = {34, 35};
    enumCompare.text = "==";
    module.functions.front().blocks.front().instructions.push_back(enumCompare);

    const auto generated = basicc::codegen::CBackend{}.generate(module);
    assert(generated.ok());
    assert(!generated.source.empty());
    assert(generated.source.find("int main(void)") != std::string::npos);
    assert(generated.source.find("swan_fn_1") != std::string::npos);
    assert(generated.source.find("slot_0") != std::string::npos);
    assert(generated.source.find("malloc") == std::string::npos);
    assert(generated.source.find("struct swan_type_Player") != std::string::npos);
    assert(generated.source.find("static const int64_t swan_enum_Direction_North = 0;") != std::string::npos);
    assert(generated.source.find("static const int64_t swan_enum_Direction_South = 1;") != std::string::npos);
    assert(generated.source.find("int64_t v12 = {0};") != std::string::npos);
    assert(generated.source.find("v12 = 1;") != std::string::npos);
    assert(generated.source.find("__builtin_alloca") != std::string::npos);
    assert(generated.source.find("memcpy(v14_storage") != std::string::npos);
    assert(generated.source.find("strcmp(v4, v13) == 0") != std::string::npos);
    assert(generated.source.find("v17_storage[0] = v4[v16]") != std::string::npos);
    assert(generated.source.find("v17_storage[1] = '\\0'") != std::string::npos);
    assert(generated.source.find(".score = v2") != std::string::npos);
    assert(generated.source.find(".swan_switch_a5a87ac5b0b379b1 = v4") != std::string::npos);
    assert(generated.source.find("v11 = \"\\001A\";") != std::string::npos);
    assert(generated.source.find("v6 = v5.score") != std::string::npos);
    assert(generated.source.find("slot_1.score = v2") != std::string::npos);
    assert(generated.source.find("struct swan_closure v7 = {0};") != std::string::npos);
    assert(generated.source.find("((int64_t (*) (void *, int64_t))v7.function)(v7.environment, v2)") != std::string::npos);
    assert(generated.source.find("struct swan_array") != std::string::npos);
    assert(generated.source.find("struct swan_iterator") != std::string::npos);
    assert(generated.source.find("v27 = (struct swan_array)") != std::string::npos);
    assert(generated.source.find("v29 = *((int64_t *)v27.data + v28)") != std::string::npos);
    assert(generated.source.find("v30 = &(struct swan_iterator)") != std::string::npos);
    assert(generated.source.find("v31 = v30->index") != std::string::npos);
    assert(generated.source.find("v32 = *((int64_t *)v30->array.data") != std::string::npos);
    assert(generated.source.find("v33 = v27.length") != std::string::npos);
    assert(generated.source.find("struct swan_type_Outcome") != std::string::npos);
    assert(generated.source.find(".payload.Some = {.value = v25}") != std::string::npos);
    assert(generated.source.find("v36 = (v34.tag == v35.tag)") != std::string::npos);
    assert(generated.source.find("struct swan_closure") != std::string::npos);
    assert(generated.source.find("struct swan_env_60") != std::string::npos);
    assert(generated.source.find("->capture_0") != std::string::npos);
    assert(generated.source.find(".environment = &(struct swan_env_60)") != std::string::npos);
    assert(generated.source.find("v39.function") != std::string::npos);
    assert(generated.source.find("struct swan_task_int") != std::string::npos);
    assert(generated.source.find(".result = v1") != std::string::npos);
    assert(generated.source.find("if (!v42.completed) __builtin_trap()") != std::string::npos);
    assert(generated.source.find("struct swan_closure v1") != std::string::npos);
    assert(generated.source.find("v1.has_environment") != std::string::npos);
    assert(generated.source.find("((int64_t (*) (void *, int64_t))v1.function)") != std::string::npos);


    const std::string generatedPath = "basicc_codegen_generated_test.c";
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
    const basicc::ir::Module empty;
    const auto missingMain = basicc::codegen::CBackend{}.generate(empty);
    assert(!missingMain.ok());
    assert(missingMain.source.empty());

    // A by-value recursive aggregate has no finite C object layout.
    auto recursiveLayout = module;
    recursiveLayout.types[2].members.push_back({
        23, "next", {basicc::ir::TypeKind::Aggregate, "Player"}
    });
    const auto recursiveResult =
        basicc::codegen::CBackend{}.generate(recursiveLayout);
    assert(!recursiveResult.ok());
    assert(recursiveResult.source.empty());
    assert(recursiveResult.diagnostics.front().message.find(
        "Recursive by-value struct layout") != std::string::npos);

    // Aggregate fields must resolve to declarations in the same module.
    auto missingAggregate = module;
    missingAggregate.types[2].members.push_back({
        24, "unknown", {basicc::ir::TypeKind::Aggregate, "MissingType"}
    });
    const auto missingAggregateResult =
        basicc::codegen::CBackend{}.generate(missingAggregate);
    assert(!missingAggregateResult.ok());
    assert(missingAggregateResult.source.empty());
    assert(missingAggregateResult.diagnostics.front().message.find(
        "undeclared aggregate type") != std::string::npos);

    // Stack-backed arrays cannot escape through a function return.
    basicc::ir::Module escapingArray;
    basicc::ir::Function arrayFactory;
    arrayFactory.symbol = 1;
    arrayFactory.name = "main";
    arrayFactory.returnType = {basicc::ir::TypeKind::Array, "int"};
    basicc::ir::BasicBlock arrayEntry;
    arrayEntry.id = 1;
    arrayEntry.name = "entry";
    basicc::ir::Instruction arrayElement;
    arrayElement.opcode = basicc::ir::Opcode::Constant;
    arrayElement.result = 1;
    arrayElement.type = {basicc::ir::TypeKind::Int, "i64"};
    arrayElement.text = "7";
    arrayEntry.instructions.push_back(arrayElement);
    basicc::ir::Instruction arrayValue;
    arrayValue.opcode = basicc::ir::Opcode::ArrayConstruct;
    arrayValue.result = 2;
    arrayValue.type = {basicc::ir::TypeKind::Array, "int"};
    arrayValue.operands = {1};
    arrayEntry.instructions.push_back(arrayValue);
    arrayEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    arrayEntry.terminator.value = 2;
    arrayFactory.blocks.push_back(arrayEntry);
    escapingArray.functions.push_back(arrayFactory);
    const auto escapingArrayResult =
        basicc::codegen::CBackend{}.generate(escapingArray);
    assert(!escapingArrayResult.ok());
    assert(escapingArrayResult.source.empty());
    assert(escapingArrayResult.diagnostics.front().message.find(
        "stack-backed") != std::string::npos);

    return 0;
}
