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
    entry.terminator.kind = basicc::ir::Terminator::Kind::Return;
    function.blocks.push_back(entry);
    module.functions.push_back(function);

    const auto generated = basicc::codegen::CBackend{}.generate(module);
    assert(generated.ok());
    assert(!generated.source.empty());
    assert(generated.source.find("int main(void)") != std::string::npos);
    assert(generated.source.find("swan_fn_1") != std::string::npos);

    // An empty module cannot become an executable because it has no entry point.
    const basicc::ir::Module empty;
    const auto missingMain = basicc::codegen::CBackend{}.generate(empty);
    assert(!missingMain.ok());
    assert(missingMain.source.empty());

    return 0;
}
