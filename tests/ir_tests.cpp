#include "basicc/Lexer.hpp"
#include "basicc/ir/IR.hpp"
#include "basicc/parser/Parser.hpp"
#include "basicc/semantic/SemanticAnalyzer.hpp"

#include <cassert>
#include <string>
#include <utility>

struct FrontendResult {
    basicc::ast::Program program;
    basicc::semantic::AnalysisResult semantic;
};

static FrontendResult buildFrontend(const std::string& source) {
    basicc::Lexer lexer(source, "ir-test.bac");
    auto lexed = lexer.tokenize();

    assert(lexed.ok());

    basicc::parser::Parser parser(std::move(lexed.tokens));
    auto parsed = parser.parse();

    assert(parsed.ok());

    basicc::semantic::SemanticAnalyzer analyzer;
    auto semantic = analyzer.analyze(parsed);

    return {
        std::move(parsed.program),
        std::move(semantic)
    };
}

int main() {
    auto program = buildFrontend(
        "fn add(a int, b int) -> int\n"
        "    let total = a + b\n"
        "    return total\n"
        "let answer = add(20, 22)\n"
        "if true\n"
        "    print(\"ready\")\n"
        "else\n"
        "    print(\"unavailable\")\n"
    );

    assert(program.semantic.ok());

    basicc::ir::IRGenerator generator;
    auto generated = generator.generate(program.program, program.semantic);

    assert(generated.ok());
    assert(generated.module.functions.size() == 2);
    assert(generated.module.functions.front().name == "add");
    assert(generated.module.functions.front().symbol != basicc::ir::InvalidSymbol);
    assert(generated.module.functions.front().parameters.size() == 2);
    assert(!generated.module.symbols.empty());

    auto loopProgram = buildFrontend(
        "var sum int = 0\n"
        "for i in 1 upto 3\n"
        "    sum = sum + i\n"
        "while sum < 10\n"
        "    sum = sum + 1\n"
        "loop\n"
        "    break\n"
    );

    assert(loopProgram.semantic.ok());

    auto loopIR = generator.generate(loopProgram.program, loopProgram.semantic);

    assert(loopIR.ok());
    assert(loopIR.module.functions.size() == 1);
    assert(loopIR.module.functions.front().blocks.size() >= 8);

    auto arrayAndIteratorProgram = buildFrontend(
        "var total int = 0\n"
        "let values = [1, 2, 3]\n"
        "values[1] = 5\n"
        "for item in values\n"
        "    total = total + item\n"
        "let first = values[0]\n"
        "let count = values.length\n"
    );

    assert(arrayAndIteratorProgram.semantic.ok());
    auto arrayAndIteratorIR = generator.generate(
        arrayAndIteratorProgram.program,
        arrayAndIteratorProgram.semantic
    );
    assert(arrayAndIteratorIR.ok());

    bool sawArrayConstruction = false;
    bool sawIndexedRead = false;
    bool sawIndexedWrite = false;
    bool sawIteratorBegin = false;
    bool sawIteratorHasNext = false;
    bool sawIteratorNext = false;
    for (const auto& function : arrayAndIteratorIR.module.functions) {
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                sawArrayConstruction |= instruction.opcode ==
                    basicc::ir::Opcode::ArrayConstruct;
                sawIndexedRead |= instruction.opcode ==
                    basicc::ir::Opcode::GetIndex;
                sawIndexedWrite |= instruction.opcode ==
                    basicc::ir::Opcode::SetIndex;
                sawIteratorBegin |= instruction.opcode ==
                    basicc::ir::Opcode::IteratorBegin;
                sawIteratorHasNext |= instruction.opcode ==
                    basicc::ir::Opcode::IteratorHasNext;
                sawIteratorNext |= instruction.opcode ==
                    basicc::ir::Opcode::IteratorNext;
            }
        }
    }
    assert(sawArrayConstruction);
    assert(sawIndexedRead);
    assert(sawIndexedWrite);
    assert(sawIteratorBegin);
    assert(sawIteratorHasNext);
    assert(sawIteratorNext);

    auto dynamicFunctionProgram = buildFrontend(
        "fn apply(callback Function<int,int>, value int) -> int\n"
        "    return callback(value)\n"
        "fn increment(value int) -> int\n"
        "    return value + 1\n"
        "fn main() -> int\n"
        "    return apply(increment, 41)\n"
    );
    assert(dynamicFunctionProgram.semantic.ok());
    auto dynamicFunctionIR = generator.generate(
        dynamicFunctionProgram.program,
        dynamicFunctionProgram.semantic
    );
    assert(dynamicFunctionIR.ok());
    bool sawDynamicIndirectCall = false;
    for (const auto& function : dynamicFunctionIR.module.functions) {
        if (function.name != "apply") continue;
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                sawDynamicIndirectCall |= instruction.opcode ==
                    basicc::ir::Opcode::IndirectCall;
            }
        }
    }
    assert(sawDynamicIndirectCall);

    auto asyncAwaitProgram = buildFrontend(
        "async fn compute(value int) -> int\n"
        "    return value + 1\n"
        "async fn caller() -> int\n"
        "    return await compute(41)\n"
    );
    assert(asyncAwaitProgram.semantic.ok());
    auto asyncAwaitIR = generator.generate(
        asyncAwaitProgram.program,
        asyncAwaitProgram.semantic
    );
    assert(asyncAwaitIR.ok());
    bool sawTaskConstruction = false;
    bool sawTaskExtraction = false;
    bool sawAsyncFunctionType = false;
    for (const auto& function : asyncAwaitIR.module.functions) {
        sawAsyncFunctionType |= function.name == "compute" &&
            function.returnType.kind == basicc::ir::TypeKind::Task;
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                sawTaskConstruction |= instruction.opcode ==
                    basicc::ir::Opcode::TaskConstruct;
                sawTaskExtraction |= instruction.opcode ==
                    basicc::ir::Opcode::TaskGet;
            }
        }
    }
    assert(sawAsyncFunctionType);
    assert(sawTaskConstruction);
    assert(sawTaskExtraction);

    auto nestedClosureProgram = buildFrontend(
        "fn outer(value int) -> int\n"
        "    var offset int = 5\n"
        "    fn inner() -> int\n"
        "        return value + offset\n"
        "    let callback = inner\n"
        "    return callback()\n"
    );
    assert(nestedClosureProgram.semantic.ok());
    auto nestedClosureIR = generator.generate(
        nestedClosureProgram.program,
        nestedClosureProgram.semantic
    );
    assert(nestedClosureIR.ok());
    bool sawClosureReference = false;
    bool sawClosureIndirectCall = false;
    bool sawCapturedLoad = false;
    bool sawNestedCaptures = false;
    for (const auto& function : nestedClosureIR.module.functions) {
        if (function.name == "inner" || function.name == "outer.inner") {
            sawNestedCaptures = function.captures.size() == 2;
        }
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                sawClosureReference |= instruction.opcode ==
                    basicc::ir::Opcode::FunctionReference;
                sawClosureIndirectCall |= instruction.opcode ==
                    basicc::ir::Opcode::IndirectCall;
                sawCapturedLoad |= instruction.opcode == basicc::ir::Opcode::Load &&
                    instruction.symbol != basicc::ir::InvalidSymbol;
            }
        }
    }
    assert(sawNestedCaptures);
    assert(sawClosureReference);
    assert(sawClosureIndirectCall);
    assert(sawCapturedLoad);

    auto payloadEnumProgram = buildFrontend(
        "enum Result\n"
        "    Ok(value int)\n"
        "    Failed\n"
        "let success = Result.Ok(42)\n"
        "let failed = Result.Failed\n"
        "match success\n"
        "    case Result.Ok\n"
        "        pass\n"
        "    case Result.Failed\n"
        "        pass\n"
    );
    assert(payloadEnumProgram.semantic.ok());
    auto payloadEnumIR = generator.generate(
        payloadEnumProgram.program,
        payloadEnumProgram.semantic
    );
    assert(payloadEnumIR.ok());
    assert(payloadEnumIR.module.types.size() == 1);
    assert(payloadEnumIR.module.types.front().kind == "enum");
    assert(payloadEnumIR.module.types.front().members.front().payloadNames.size() == 1);
    bool sawPayloadConstruction = false;
    for (const auto& function : payloadEnumIR.module.functions) {
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                sawPayloadConstruction |= instruction.opcode ==
                    basicc::ir::Opcode::EnumConstruct;
            }
        }
    }
    assert(sawPayloadConstruction);

    auto aggregateProgram = buildFrontend(
        "struct User\n"
        "    id int\n"
        "enum State\n"
        "    Ready\n"
        "type UserId = int\n"
    );

    assert(aggregateProgram.semantic.ok());

    auto aggregateIR = generator.generate(
        aggregateProgram.program,
        aggregateProgram.semantic
    );

    assert(aggregateIR.ok());
    assert(aggregateIR.module.types.size() == 2);
    assert(aggregateIR.module.types.front().members.size() == 1);

    auto enumAndStringProgram = buildFrontend(
        "enum Direction\n"
        "    North\n"
        "    South\n"
        "fn direction() -> Direction\n"
        "    return Direction.South\n"
        "fn greeting() -> string\n"
        "    return \"Swan\" + \"Lang\"\n"
        "let initialDirection = Direction.North\n"
    );

    assert(enumAndStringProgram.semantic.ok());

    auto enumAndStringIR = generator.generate(
        enumAndStringProgram.program,
        enumAndStringProgram.semantic
    );

    assert(enumAndStringIR.ok());

    bool sawEnumVariant = false;
    bool sawStringConcatenation = false;

    for (const auto& function : enumAndStringIR.module.functions) {
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                if (instruction.opcode == basicc::ir::Opcode::Constant &&
                    instruction.type.kind == basicc::ir::TypeKind::Enum &&
                    instruction.text == "1") {
                    sawEnumVariant = true;
                }

                if (instruction.opcode == basicc::ir::Opcode::Binary &&
                    instruction.text == "+" &&
                    instruction.type.kind == basicc::ir::TypeKind::String) {
                    sawStringConcatenation = true;
                }
            }
        }
    }

    assert(sawEnumVariant);
    assert(sawStringConcatenation);

    auto invalidProgram = buildFrontend(
        "let value = missing\n"
    );

    assert(!invalidProgram.semantic.ok());

    auto rejectedIR = generator.generate(
        invalidProgram.program,
        invalidProgram.semantic
    );

    assert(!rejectedIR.ok());
    assert(rejectedIR.module.functions.empty());

    auto verifierProgram = buildFrontend(
        "let value = 10\n"
    );

    auto verifierIR = generator.generate(
        verifierProgram.program,
        verifierProgram.semantic
    );

    assert(verifierIR.ok());

    basicc::ir::Verifier verifier;
    const auto verifierDiagnostics = verifier.verify(verifierIR.module);

    assert(verifierDiagnostics.empty());

    basicc::ir::Module malformedModule;
    basicc::ir::Function malformedFunction;
    malformedFunction.name = "malformed";
    basicc::ir::BasicBlock malformedBlock;
    malformedBlock.id = 1;
    malformedBlock.name = "entry";

    basicc::ir::Instruction malformedLoad;
    malformedLoad.opcode = basicc::ir::Opcode::Load;
    malformedLoad.result = 1;
    malformedLoad.operands = {999};
    malformedBlock.instructions.push_back(malformedLoad);

    basicc::ir::Terminator malformedReturn;
    malformedReturn.kind = basicc::ir::Terminator::Kind::Return;
    malformedReturn.value = 999;
    malformedBlock.terminator = malformedReturn;
    malformedFunction.blocks.push_back(malformedBlock);
    malformedModule.functions.push_back(malformedFunction);

    const auto malformedDiagnostics = verifier.verify(malformedModule);
    assert(malformedDiagnostics.size() >= 2);

    basicc::ir::Module unterminatedModule;
    basicc::ir::Function unterminatedFunction;
    unterminatedFunction.name = "unterminated";
    basicc::ir::BasicBlock unterminatedBlock;
    unterminatedBlock.id = 1;
    unterminatedBlock.name = "entry";
    unterminatedFunction.blocks.push_back(unterminatedBlock);
    unterminatedModule.functions.push_back(unterminatedFunction);

    const auto unterminatedDiagnostics = verifier.verify(unterminatedModule);
    assert(!unterminatedDiagnostics.empty());

    basicc::ir::Module duplicateSymbolModule;
    basicc::ir::Function firstFunction;
    firstFunction.name = "first";
    firstFunction.symbol = 42;
    basicc::ir::BasicBlock firstEntry;
    firstEntry.id = 1;
    firstEntry.name = "entry";
    firstEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    firstFunction.blocks.push_back(firstEntry);

    basicc::ir::Function secondFunction;
    secondFunction.name = "second";
    secondFunction.symbol = 42;
    basicc::ir::BasicBlock secondEntry;
    secondEntry.id = 1;
    secondEntry.name = "entry";
    secondEntry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    secondFunction.blocks.push_back(secondEntry);

    duplicateSymbolModule.functions.push_back(firstFunction);
    duplicateSymbolModule.functions.push_back(secondFunction);

    const auto duplicateSymbolDiagnostics = verifier.verify(duplicateSymbolModule);
    assert(!duplicateSymbolDiagnostics.empty());

    basicc::ir::Module useBeforeDefinitionModule;
    basicc::ir::Function useBeforeDefinitionFunction;
    useBeforeDefinitionFunction.name = "use_before_definition";
    basicc::ir::BasicBlock useBeforeDefinitionBlock;
    useBeforeDefinitionBlock.id = 1;
    useBeforeDefinitionBlock.name = "entry";

    basicc::ir::Instruction earlyUse;
    earlyUse.opcode = basicc::ir::Opcode::Unary;
    earlyUse.result = 1;
    earlyUse.operands = {2};
    earlyUse.text = "-";
    useBeforeDefinitionBlock.instructions.push_back(earlyUse);

    basicc::ir::Instruction lateDefinition;
    lateDefinition.opcode = basicc::ir::Opcode::Constant;
    lateDefinition.result = 2;
    lateDefinition.type = {basicc::ir::TypeKind::Int, "i64"};
    lateDefinition.text = "1";
    useBeforeDefinitionBlock.instructions.push_back(lateDefinition);

    basicc::ir::Terminator useBeforeDefinitionReturn;
    useBeforeDefinitionReturn.kind = basicc::ir::Terminator::Kind::Return;
    useBeforeDefinitionBlock.terminator = useBeforeDefinitionReturn;
    useBeforeDefinitionFunction.blocks.push_back(useBeforeDefinitionBlock);
    useBeforeDefinitionModule.functions.push_back(useBeforeDefinitionFunction);

    const auto useBeforeDefinitionDiagnostics =
        verifier.verify(useBeforeDefinitionModule);
    assert(!useBeforeDefinitionDiagnostics.empty());

    basicc::ir::Module nonDominatingDefinitionModule;
    basicc::ir::Function nonDominatingDefinitionFunction;
    nonDominatingDefinitionFunction.name = "non_dominating_definition";

    basicc::ir::BasicBlock dominanceEntry;
    dominanceEntry.id = 1;
    dominanceEntry.name = "entry";

    basicc::ir::Instruction branchCondition;
    branchCondition.opcode = basicc::ir::Opcode::Constant;
    branchCondition.result = 1;
    branchCondition.type = {basicc::ir::TypeKind::Bool, "bool"};
    branchCondition.text = "true";
    dominanceEntry.instructions.push_back(branchCondition);

    basicc::ir::Terminator split;
    split.kind = basicc::ir::Terminator::Kind::ConditionalBranch;
    split.condition = 1;
    split.first = 2;
    split.second = 3;
    dominanceEntry.terminator = split;

    basicc::ir::BasicBlock definingBranch;
    definingBranch.id = 2;
    definingBranch.name = "defining";
    basicc::ir::Instruction branchLocalValue;
    branchLocalValue.opcode = basicc::ir::Opcode::Constant;
    branchLocalValue.result = 2;
    branchLocalValue.type = {basicc::ir::TypeKind::Int, "i64"};
    branchLocalValue.text = "42";
    definingBranch.instructions.push_back(branchLocalValue);
    basicc::ir::Terminator definingReturn;
    definingReturn.kind = basicc::ir::Terminator::Kind::Return;
    definingBranch.terminator = definingReturn;

    basicc::ir::BasicBlock usingBranch;
    usingBranch.id = 3;
    usingBranch.name = "using";
    basicc::ir::Instruction invalidCrossBlockUse;
    invalidCrossBlockUse.opcode = basicc::ir::Opcode::Unary;
    invalidCrossBlockUse.result = 3;
    invalidCrossBlockUse.operands = {2};
    invalidCrossBlockUse.text = "-";
    usingBranch.instructions.push_back(invalidCrossBlockUse);
    basicc::ir::Terminator usingReturn;
    usingReturn.kind = basicc::ir::Terminator::Kind::Return;
    usingBranch.terminator = usingReturn;

    nonDominatingDefinitionFunction.blocks.push_back(dominanceEntry);
    nonDominatingDefinitionFunction.blocks.push_back(definingBranch);
    nonDominatingDefinitionFunction.blocks.push_back(usingBranch);
    nonDominatingDefinitionModule.functions.push_back(
        nonDominatingDefinitionFunction
    );

    const auto nonDominatingDiagnostics =
        verifier.verify(nonDominatingDefinitionModule);
    assert(!nonDominatingDiagnostics.empty());

    basicc::ir::Module invalidExternalModule;
    basicc::ir::Function invalidExternalFunction;
    invalidExternalFunction.name = "external_duplicate_parameters";
    invalidExternalFunction.external = true;

    basicc::ir::Parameter firstExternalParameter;
    firstExternalParameter.value = 1;
    firstExternalParameter.symbol = 100;
    firstExternalParameter.name = "first";

    basicc::ir::Parameter secondExternalParameter;
    secondExternalParameter.value = 1;
    secondExternalParameter.symbol = 101;
    secondExternalParameter.name = "second";

    invalidExternalFunction.parameters.push_back(firstExternalParameter);
    invalidExternalFunction.parameters.push_back(secondExternalParameter);
    invalidExternalModule.functions.push_back(invalidExternalFunction);

    const auto invalidExternalDiagnostics =
        verifier.verify(invalidExternalModule);
    assert(!invalidExternalDiagnostics.empty());

    basicc::ir::Module invalidInstructionModule;
    basicc::ir::Function invalidInstructionFunction;
    invalidInstructionFunction.name = "invalid_instruction_result";

    basicc::ir::BasicBlock invalidInstructionEntry;
    invalidInstructionEntry.id = 1;
    invalidInstructionEntry.name = "entry";

    basicc::ir::Instruction invalidStore;
    invalidStore.opcode = basicc::ir::Opcode::Store;
    invalidStore.result = 1;
    invalidStore.operands = {2, 3};
    invalidStore.type = {basicc::ir::TypeKind::Void, "void"};
    invalidInstructionEntry.instructions.push_back(invalidStore);

    basicc::ir::Terminator invalidInstructionReturn;
    invalidInstructionReturn.kind = basicc::ir::Terminator::Kind::Return;
    invalidInstructionEntry.terminator = invalidInstructionReturn;
    invalidInstructionFunction.blocks.push_back(invalidInstructionEntry);
    invalidInstructionModule.functions.push_back(invalidInstructionFunction);

    const auto invalidInstructionDiagnostics =
        verifier.verify(invalidInstructionModule);
    assert(!invalidInstructionDiagnostics.empty());

    basicc::ir::Module malformedTerminatorModule;
    basicc::ir::Function malformedTerminatorFunction;
    malformedTerminatorFunction.name = "malformed_terminator";

    basicc::ir::BasicBlock malformedTerminatorEntry;
    malformedTerminatorEntry.id = 1;
    malformedTerminatorEntry.name = "entry";

    basicc::ir::Terminator malformedBranch;
    malformedBranch.kind = basicc::ir::Terminator::Kind::Branch;
    malformedBranch.first = 2;
    malformedBranch.second = 3;
    malformedTerminatorEntry.terminator = malformedBranch;

    basicc::ir::BasicBlock malformedTerminatorTarget;
    malformedTerminatorTarget.id = 2;
    malformedTerminatorTarget.name = "target";
    malformedTerminatorTarget.terminator.kind =
        basicc::ir::Terminator::Kind::Return;

    malformedTerminatorFunction.blocks.push_back(malformedTerminatorEntry);
    malformedTerminatorFunction.blocks.push_back(malformedTerminatorTarget);
    malformedTerminatorModule.functions.push_back(malformedTerminatorFunction);

    const auto malformedTerminatorDiagnostics =
        verifier.verify(malformedTerminatorModule);
    assert(!malformedTerminatorDiagnostics.empty());

    auto compoundAssignmentProgram = buildFrontend(
        "fn main() -> int\n"
        "    var count int = 0\n"
        "    count += 1\n"
        "    count -= 2\n"
        "    return count\n"
    );
    assert(compoundAssignmentProgram.semantic.ok());
    auto compoundAssignmentIR = generator.generate(
        compoundAssignmentProgram.program,
        compoundAssignmentProgram.semantic
    );
    assert(compoundAssignmentIR.ok());
    bool sawCompoundAdd = false;
    bool sawCompoundSubtract = false;
    for (const auto& function : compoundAssignmentIR.module.functions) {
        for (const auto& block : function.blocks) {
            for (const auto& instruction : block.instructions) {
                if (instruction.opcode != basicc::ir::Opcode::Binary) continue;
                sawCompoundAdd |= instruction.text == "+";
                sawCompoundSubtract |= instruction.text == "-";
            }
        }
    }
    assert(sawCompoundAdd);
    assert(sawCompoundSubtract);

    return 0;
}
