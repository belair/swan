#include "basicc/llvm/LLVMIR.hpp"\n#include "basicc/pipeline/Stages.hpp"
#include <cassert>

int main() {
    using namespace basicc;
    ir::Module source;
    source.name = "llvm.ir.test";

    ir::Function main;
    main.name = "main";
    main.returnType = {ir::TypeKind::Int, "i64"};
    main.parameters.push_back({1, ir::InvalidSymbol, "input", {ir::TypeKind::Int, "i64"}});

    ir::BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";

    ir::Instruction two;
    two.opcode = ir::Opcode::Constant;
    two.result = 2;
    two.type = {ir::TypeKind::Int, "i64"};
    two.text = "2";
    entry.instructions.push_back(two);

    ir::Instruction sum;
    sum.opcode = ir::Opcode::Binary;
    sum.result = 3;
    sum.type = {ir::TypeKind::Int, "i64"};
    sum.operands = {1, 2};
    sum.text = "+";
    entry.instructions.push_back(sum);

    entry.terminator.kind = ir::Terminator::Kind::Return;
    entry.terminator.value = 3;
    main.blocks.push_back(entry);
    source.functions.push_back(main);

    auto generated = llvm_backend::IRGenerator{}.generate(source);
    assert(generated.ok());
    assert(generated.module);
    assert(generated.module->getFunction("main"));
    assert(generated.module->getFunction("main")->getEntryBlock().getTerminator());\n\n    llvm_backend::LLVMModuleResult staged;\n    const auto generationStage = llvm_backend::Generator::run(source, staged);\n    assert(generationStage.ready());\n    assert(llvm_backend::Verifier::run(staged).ready());
    return 0;
}
