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
        "fn: add(a: Int, b: Int) -> Int\n"
        "    let: total = a + b\n"
        "    return total\n"
        "let: answer = add(20, 22)\n"
        "if: true\n"
        "    log: ready\n"
        "else:\n"
        "    log: unavailable\n"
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
        "let: sum = 0\n"
        "for: i from 1 upto 3\n"
        "    sum = sum + i\n"
        "while: sum < 10\n"
        "    sum = sum + 1\n"
        "loop:\n"
        "    break\n"
    );

    assert(loopProgram.semantic.ok());

    auto loopIR = generator.generate(loopProgram.program, loopProgram.semantic);

    assert(loopIR.ok());
    assert(loopIR.module.functions.size() == 1);
    assert(loopIR.module.functions.front().blocks.size() >= 8);

    auto aggregateProgram = buildFrontend(
        "struct: User\n"
        "    id: Int\n"
        "enum: State\n"
        "    Ready\n"
        "type: UserId = Int\n"
    );

    assert(aggregateProgram.semantic.ok());

    auto aggregateIR = generator.generate(
        aggregateProgram.program,
        aggregateProgram.semantic
    );

    assert(aggregateIR.ok());
    assert(aggregateIR.module.types.size() == 2);
    assert(aggregateIR.module.types.front().members.size() == 1);

    auto invalidProgram = buildFrontend(
        "let: value = missing\n"
    );

    assert(!invalidProgram.semantic.ok());

    auto rejectedIR = generator.generate(
        invalidProgram.program,
        invalidProgram.semantic
    );

    assert(!rejectedIR.ok());
    assert(rejectedIR.module.functions.empty());

    auto verifierProgram = buildFrontend(
        "let: value = 10\n"
    );

    auto verifierIR = generator.generate(
        verifierProgram.program,
        verifierProgram.semantic
    );

    assert(verifierIR.ok());

    basicc::ir::Verifier verifier;
    const auto verifierDiagnostics = verifier.verify(verifierIR.module);

    assert(verifierDiagnostics.empty());

    return 0;
}
