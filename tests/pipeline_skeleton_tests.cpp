#include "argonc/pipeline/Stages.hpp"
#include "argonc/pipeline/PipelinePlan.hpp"
#include "argonc/cmm/SourcePipeline.hpp"
#include "argonc/hir/HIR.hpp"
#include "argonc/semantic/SemanticAnalyzer.hpp"
#include "argonc/thir/THIR.hpp"
#include <algorithm>
#include <cassert>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "argonc/driver/PassManager.hpp"

int main() {
    using namespace argonc;

    assert(pipeline::TargetPipeline.size() == 27);
    assert(pipeline::targetOptimizationPassBudget() == 250);
    static_assert(pipeline::TargetOptimizationOverflowPolicy ==
                  pipeline::OptimizationOverflowPolicy::PreserveAndCarryForward,
                  "optimizer overflow must preserve passes and carry forward");
    assert(pipeline::TargetPipeline.front().stage ==
           pipeline::PlannedStage::CMMOperationPlanning);
    assert(pipeline::TargetPipeline[4].optimizationPassBudget == 10);
    assert(pipeline::TargetPipeline[10].optimizationPassBudget == 20);
    assert(pipeline::TargetPipeline[13].optimizationPassBudget == 25);
    assert(pipeline::TargetPipeline[18].optimizationPassBudget == 30);
    assert(pipeline::TargetPipeline[20].optimizationPassBudget == 55);
    assert(pipeline::TargetPipeline[22].optimizationPassBudget == 40);
    assert(pipeline::TargetPipeline[24].optimizationPassBudget == 70);
    assert(pipeline::TargetPipeline.back().stage == pipeline::PlannedStage::Emitter);

    // The CMM source phase is entered before lexing and must preserve source
    // exactly until its structural analysis/lowering stages are implemented.
    const std::string rawSource = R"(func main():
    println("hello")
)";
    const auto cmmSource = cmm::source::Pipeline::run(rawSource);
    assert(cmmSource.ok());
    assert(cmmSource.source == rawSource);
    assert(cmmSource.plannedOperations == 0);
    assert(cmmSource.insertedKeywords == 0);
    assert(!cmmSource.tokens.empty());
    assert(cmmSource.tokens.front().kind == cmm::source::TokenKind::Identifier);

    const std::string lifetimeSource =
        "func main():\n"
        "    let answer: Int = 42\n"
        "    println(answer)\n"
        "    return answer\n"
        "func next():\n"
        "    let answer = 1\n";
    const auto lifetimePlan = cmm::source::Pipeline::run(lifetimeSource);
    assert(lifetimePlan.ok());
    assert(lifetimePlan.lifetimes.size() == 2);
    assert(lifetimePlan.lifetimes[0].name == "answer");
    assert(lifetimePlan.lifetimes[0].useCount == 2);
    assert(lifetimePlan.lifetimes[0].escapes);
    assert(lifetimePlan.lifetimes[0].storageClass == cmm::source::StorageClass::Heap);
    assert(lifetimePlan.lifetimes[0].scopeEndOffset ==
           lifetimeSource.find("func next"));
    assert(lifetimePlan.lifetimes[1].useCount == 0);
    assert(lifetimePlan.lifetimes[1].storageClass == cmm::source::StorageClass::Stack);
    assert(lifetimePlan.insertedKeywords == 2);
    assert(lifetimePlan.internalKeywords.size() == 2);
    assert(lifetimePlan.internalKeywords[0].kind ==
           cmm::source::InternalKeywordKind::HeapStorage);
    assert(lifetimePlan.internalKeywords[1].kind ==
           cmm::source::InternalKeywordKind::StackStorage);
    assert(lifetimePlan.internalKeywords[0].bindingIndex == 0);
    assert(lifetimePlan.internalKeywords[1].bindingIndex == 1);
    assert(lifetimePlan.plannedOperations == lifetimePlan.operations.size());
    bool plannedEscape = false;
    for (const auto& operation : lifetimePlan.operations)
        plannedEscape = plannedEscape ||
            operation.kind == cmm::source::OperationKind::EscapeBinding;
    assert(plannedEscape);

    // CMM distinguishes assignment targets from reads so writes do not
    // inflate value-use counts or get mistaken for escaping arguments.
    const auto writesAndReads = cmm::source::Pipeline::run(
        "fn main():\n"
        "    var count = 0\n"
        "    count = 1\n"
        "    count += 2\n"
        "    let total = count + 1\n"
        "    return total\n");
    assert(writesAndReads.ok());
    assert(writesAndReads.lifetimes.size() == 2);
    assert(writesAndReads.lifetimes.front().name == "count");
    assert(writesAndReads.lifetimes.front().mutableBinding);
    assert(writesAndReads.lifetimes.front().writeCount == 2);
    assert(writesAndReads.lifetimes.front().useCount == 2);
    assert(!writesAndReads.lifetimes.front().escapes);
    assert(writesAndReads.lifetimes.front().storageClass == cmm::source::StorageClass::Stack);
    std::size_t plannedWrites = 0;
    for (const auto& operation : writesAndReads.operations)
        plannedWrites += operation.kind == cmm::source::OperationKind::WriteBinding;
    assert(plannedWrites == 2);

    // Returning an aggregate promotes its contained local values as well;
    // promotion also flows through chains of local aliases.
    const auto aggregateEscape = cmm::source::Pipeline::run(
        "fn build():\n"
        "    let payload = 7\n"
        "    let items = [payload]\n"
        "    let result = items\n"
        "    return result\n");
    assert(aggregateEscape.ok());
    assert(aggregateEscape.lifetimes.size() == 3);
    assert(aggregateEscape.lifetimes[0].name == "payload");
    assert(aggregateEscape.lifetimes[1].name == "items");
    assert(aggregateEscape.lifetimes[2].name == "result");
    assert(aggregateEscape.lifetimes[1].aggregateMember);
    assert(aggregateEscape.lifetimes[0].escapes);
    assert(aggregateEscape.lifetimes[1].escapes);
    assert(aggregateEscape.lifetimes[2].escapes);
    assert(aggregateEscape.lifetimes[0].storageClass == cmm::source::StorageClass::Heap);
    assert(aggregateEscape.lifetimes[1].storageClass == cmm::source::StorageClass::Heap);

    // Aggregate dependencies must bind to the nearest lexical declaration
    // when an inner scope shadows an outer local with the same spelling.
    const auto shadowedAggregateEscape = cmm::source::Pipeline::run(
        "fn build() {\n"
        "    let payload = 1\n"
        "    {\n"
        "        let payload = 2\n"
        "        let items = [payload]\n"
        "        return items\n"
        "    }\n"
        "}\n");
    assert(shadowedAggregateEscape.ok());
    assert(shadowedAggregateEscape.lifetimes.size() == 3);
    assert(shadowedAggregateEscape.lifetimes[0].name == "payload");
    assert(shadowedAggregateEscape.lifetimes[1].name == "payload");
    assert(shadowedAggregateEscape.lifetimes[2].name == "items");
    assert(!shadowedAggregateEscape.lifetimes[0].escapes);
    assert(shadowedAggregateEscape.lifetimes[1].escapes);
    assert(shadowedAggregateEscape.lifetimes[2].escapes);

    // Identifiers participating in computed aggregate elements are reads,
    // not stored aliases whose lifetimes must be extended with the container.
    const auto computedAggregateElement = cmm::source::Pipeline::run(
        "fn build():\n"
        "    let payload = 1\n"
        "    let index = 2\n"
        "    let items = [payload + index]\n"
        "    return items\n");
    assert(computedAggregateElement.ok());
    assert(computedAggregateElement.lifetimes.size() == 3);
    assert(!computedAggregateElement.lifetimes[0].escapes);
    assert(!computedAggregateElement.lifetimes[1].escapes);
    assert(computedAggregateElement.lifetimes[2].escapes);
    assert(!computedAggregateElement.lifetimes[2].aggregateMember);

    const auto indexedAggregateElement = cmm::source::Pipeline::run(
        "fn build():\n"
        "    let payload = [1, 2, 3]\n"
        "    let index = 1\n"
        "    let items = [payload[index]]\n"
        "    return items\n");
    assert(indexedAggregateElement.ok());
    assert(indexedAggregateElement.lifetimes.size() == 3);
    assert(!indexedAggregateElement.lifetimes[0].escapes);
    assert(!indexedAggregateElement.lifetimes[1].escapes);
    assert(indexedAggregateElement.lifetimes[2].escapes);
    assert(!indexedAggregateElement.lifetimes[2].aggregateMember);

    const auto multilineAggregateEscape = cmm::source::Pipeline::run(
        "fn build():\n"
        "    let payload = 11\n"
        "    let items = [\n"
        "        payload\n"
        "    ]\n"
        "    return items\n");
    assert(multilineAggregateEscape.ok());
    assert(multilineAggregateEscape.lifetimes.size() == 2);
    assert(multilineAggregateEscape.lifetimes.front().escapes);
    assert(multilineAggregateEscape.lifetimes.back().aggregateMember);
    assert(multilineAggregateEscape.lifetimes.front().storageClass ==
           cmm::source::StorageClass::Heap);

    const auto heapFieldStore = cmm::source::Pipeline::run(
        "fn save(self):\n"
        "    let payload = 9\n"
        "    self.value = payload\n");
    assert(heapFieldStore.ok());
    assert(heapFieldStore.lifetimes.size() == 1);
    assert(heapFieldStore.lifetimes.front().escapes);
    assert(heapFieldStore.lifetimes.front().storageClass == cmm::source::StorageClass::Heap);


    const auto globalStoreEscape = cmm::source::Pipeline::run(
        "fn main():\n"
        "    let value = 1\n"
        "    let alias = value\n"
        "    globalCache = alias\n");
    assert(globalStoreEscape.ok());
    assert(globalStoreEscape.lifetimes.size() == 2);
    assert(globalStoreEscape.lifetimes[0].escapes);
    assert(globalStoreEscape.lifetimes[1].escapes);
    assert(globalStoreEscape.lifetimes[0].storageClass ==
           cmm::source::StorageClass::Heap);
    assert(globalStoreEscape.lifetimes[1].storageClass ==
           cmm::source::StorageClass::Heap);

    const auto incrementWrites = cmm::source::Pipeline::run(
        "fn main():\n"
        "    var counter = 0\n"
        "    counter++\n"
        "    ++counter\n"
        "    counter--\n"
        "    --counter\n");
    assert(incrementWrites.ok());
    assert(incrementWrites.lifetimes.size() == 1);
    assert(incrementWrites.lifetimes.front().writeCount == 4);
    assert(incrementWrites.lifetimes.front().useCount == 4);

    const std::string bracedScopeSource =
        "fn main() {\n"
        "    let scoped = 1\n"
        "use(scoped)\n"
        "}\n"
        "fn next() {\n"
        "    let scoped = 2\n"
        "}\n";
    const auto bracedScope = cmm::source::Pipeline::run(bracedScopeSource);
    assert(bracedScope.ok());
    assert(bracedScope.lifetimes.size() == 2);
    assert(bracedScope.lifetimes.front().useCount == 1);
    assert(bracedScope.lifetimes.front().scopeEndOffset ==
           bracedScopeSource.find("}"));


    const std::string nestedBracedScopeSource =
        "fn main() {\n"
        "    let outer = 1\n"
        "    {\n"
        "        let inner = 2\n"
        "        use(inner)\n"
        "    }\n"
        "    use(inner)\n"
        "    use(outer)\n"
        "}\n";
    const auto nestedBracedScope =
        cmm::source::Pipeline::run(nestedBracedScopeSource);
    assert(nestedBracedScope.ok());
    assert(nestedBracedScope.lifetimes.size() == 2);
    assert(nestedBracedScope.lifetimes[0].name == "outer");
    assert(nestedBracedScope.lifetimes[1].name == "inner");
    assert(nestedBracedScope.lifetimes[0].useCount == 1);
    assert(nestedBracedScope.lifetimes[1].useCount == 1);
    assert(nestedBracedScope.lifetimes[1].scopeEndOffset ==
           nestedBracedScopeSource.find("}"));

    const auto groupedReturn = cmm::source::Pipeline::run(
        "func main():\n"
        "    let item = 1\n"
        "    return (item + 1)\n");
    assert(groupedReturn.ok());
    assert(groupedReturn.lifetimes.size() == 1);
    assert(groupedReturn.lifetimes.front().escapes);


    const auto multilineReturn = cmm::source::Pipeline::run(
        "fn main():\n"
        "    let item = 1\n"
        "    return (\n"
        "        item + 1\n"
        "    )\n");
    assert(multilineReturn.ok());
    assert(multilineReturn.lifetimes.size() == 1);
    assert(multilineReturn.lifetimes.front().escapes);

    const auto passedToCall = cmm::source::Pipeline::run(
        "func main():\n"
        "    let item = 1\n"
        "    consume(item)\n");
    assert(passedToCall.ok());
    assert(passedToCall.lifetimes.size() == 1);
    assert(passedToCall.lifetimes.front().escapes);

    const auto nestedCallArgument = cmm::source::Pipeline::run(
        "func main():\n"
        "    let item = 1\n"
        "    consume(((item)))\n");
    assert(nestedCallArgument.ok());
    assert(nestedCallArgument.lifetimes.size() == 1);
    assert(nestedCallArgument.lifetimes.front().escapes);


    const auto capturedClosure = cmm::source::Pipeline::run(
        "func main():\n"
        "    let item = 1\n"
        "    let callback = fn() => item\n");
    assert(capturedClosure.ok());
    assert(capturedClosure.lifetimes.size() == 2);
    assert(capturedClosure.lifetimes.front().name == "item");
    assert(capturedClosure.lifetimes.front().escapes);
    bool captureOperationFound = false;
    for (const auto& operation : capturedClosure.operations)
        captureOperationFound = captureOperationFound ||
            operation.kind == cmm::source::OperationKind::CaptureBinding;
    assert(captureOperationFound);
    assert(capturedClosure.lifetimes.front().storageClass ==
           cmm::source::StorageClass::Heap);


    const auto bracedCapturedClosure = cmm::source::Pipeline::run(
        "fn main() {\n"
        "    let item = 1\n"
        "    let callback = fn() {\n"
        "return item\n"
        "}\n"
        "}\n");
    assert(bracedCapturedClosure.ok());
    assert(bracedCapturedClosure.lifetimes.size() == 2);
    assert(bracedCapturedClosure.lifetimes.front().name == "item");
    assert(bracedCapturedClosure.lifetimes.front().escapes);
    assert(bracedCapturedClosure.lifetimes.front().storageClass ==
           cmm::source::StorageClass::Heap);

    const auto shadowedClosureParameter = cmm::source::Pipeline::run(
        "func main():\n"
        "    let item = 1\n"
        "    let callback = fn(item: Int) => item\n");
    assert(shadowedClosureParameter.ok());
    assert(shadowedClosureParameter.lifetimes.size() == 2);
    assert(!shadowedClosureParameter.lifetimes.front().escapes);
    assert(shadowedClosureParameter.lifetimes.front().useCount == 0);




    const auto bracedShadowedClosureParameter = cmm::source::Pipeline::run(
        "fn main() {\n"
        "    let item = 1\n"
        "    let callback = fn(item: Int) { return item }\n"
        "}\n");
    assert(bracedShadowedClosureParameter.ok());
    assert(bracedShadowedClosureParameter.lifetimes.size() == 2);
    assert(bracedShadowedClosureParameter.lifetimes.front().name == "item");
    assert(bracedShadowedClosureParameter.lifetimes.front().useCount == 0);
    assert(!bracedShadowedClosureParameter.lifetimes.front().escapes);

    const auto blockCapturedClosure = cmm::source::Pipeline::run(
        "fn main():\n"
        "    let item = 1\n"
        "    let callback = fn() -> Int\n"
        "        return item\n");
    assert(blockCapturedClosure.ok());
    assert(blockCapturedClosure.lifetimes.size() == 2);
    assert(blockCapturedClosure.lifetimes.front().escapes);
    bool blockCaptureFound = false;
    for (const auto& operation : blockCapturedClosure.operations)
        blockCaptureFound = blockCaptureFound ||
            operation.kind == cmm::source::OperationKind::CaptureBinding;
    assert(blockCaptureFound);

    const auto blockShadowedClosure = cmm::source::Pipeline::run(
        "fn main():\n"
        "    let item = 1\n"
        "    let callback = fn(item: Int) -> Int\n"
        "        return item\n");
    assert(blockShadowedClosure.ok());
    assert(blockShadowedClosure.lifetimes.size() == 2);
    assert(!blockShadowedClosure.lifetimes.front().escapes);
    assert(blockShadowedClosure.lifetimes.front().useCount == 0);

    const auto asyncLifetime = cmm::source::Pipeline::run(
        "async fn main():\n"
        "    let value = 1\n"
        "    await task\n"
        "    let result = value + 1\n");
    assert(asyncLifetime.ok());
    assert(asyncLifetime.lifetimes.size() == 2);
    assert(asyncLifetime.lifetimes.front().storageClass ==
           cmm::source::StorageClass::AsyncFrame);
    assert(asyncLifetime.insertedKeywords == 2);
    assert(asyncLifetime.internalKeywords.front().kind ==
           cmm::source::InternalKeywordKind::AsyncFrameStorage);
    assert(asyncLifetime.internalKeywords.back().kind ==
           cmm::source::InternalKeywordKind::StackStorage);


    const auto bracedAsyncLifetime = cmm::source::Pipeline::run(
        "async fn main() {\n"
        "    let across = 1\n"
        "await task\n"
        "    let after = across + 1\n"
        "}\n");
    assert(bracedAsyncLifetime.ok());
    assert(bracedAsyncLifetime.lifetimes.size() == 2);
    assert(bracedAsyncLifetime.lifetimes.front().name == "across");
    assert(bracedAsyncLifetime.lifetimes.front().storageClass ==
           cmm::source::StorageClass::AsyncFrame);
    assert(bracedAsyncLifetime.lifetimes.back().name == "after");
    assert(bracedAsyncLifetime.lifetimes.back().storageClass ==
           cmm::source::StorageClass::Stack);


    const auto attributedBinding = cmm::source::Pipeline::run(
        "#state var counter = 0\n"
        "use(counter)\n");
    assert(attributedBinding.ok());
    assert(attributedBinding.lifetimes.size() == 1);
    assert(attributedBinding.lifetimes.front().name == "counter");
    assert(attributedBinding.lifetimes.front().useCount == 1);

    const auto nestedComments = cmm::source::Pipeline::run(
        R"(let value = (1 /* outer
 /* nested */ comment */ + 2) // tail
)"
    );
    assert(nestedComments.ok());
    assert(nestedComments.source.find("nested") != std::string::npos);
    std::size_t commentNewlines = 0;
    for (const auto& token : nestedComments.tokens)
        if (token.kind == cmm::source::TokenKind::Newline) ++commentNewlines;
    assert(commentNewlines == 2);

    const auto quotedDelimiters = cmm::source::Pipeline::run(
        R"(let text = "not a ) or } delimiter")"
    );
    assert(quotedDelimiters.ok());

    const auto rawString = cmm::source::Pipeline::run(
        R"(let raw = #"not a ) or } delimiter"#)"
    );
    assert(rawString.ok());
    bool foundRawString = false;
    for (const auto& token : rawString.tokens) {
        if (token.kind != cmm::source::TokenKind::String) continue;
        foundRawString = rawString.source.substr(token.begin, token.end - token.begin) ==
            R"(#"not a ) or } delimiter"#)";
    }
    assert(foundRawString);

    const auto hashComment = cmm::source::Pipeline::run(
        R"(# comments may contain apostrophes like compiler's
let value = "ok"
)"
    );
    assert(hashComment.ok());

    const auto unclosedComment = cmm::source::Pipeline::run("let x = 1 /* never closed");
    assert(!unclosedComment.ok());
    assert(unclosedComment.diagnostics.front().message == "unterminated block comment");

    const auto unclosedString = cmm::source::Pipeline::run("let x = \"never closed");
    assert(!unclosedString.ok());
    assert(unclosedString.diagnostics.front().message == "unterminated string literal");

    const auto unclosedDelimiter = cmm::source::Pipeline::run("let x = (1 + 2");
    assert(!unclosedDelimiter.ok());
    assert(unclosedDelimiter.diagnostics.front().message == "unclosed delimiter");

    assert(std::string(cmm::source::stageName(cmm::source::Stage::OperationPlanning)) ==
           "CMM operation planning");
    assert(std::string(cmm::source::stageName(cmm::source::Stage::Optimization)) ==
           "CMM optimization");
    assert(frontend::SourceManager::run().state == pipeline::StageState::Implemented);
    assert(frontend::ModuleResolver::run().state == pipeline::StageState::Implemented);
    assert(hir::Lowering::run().state == pipeline::StageState::Scaffolded);

    ast::Program astProgram;
    auto function = std::make_unique<ast::Stmt>();
    function->kind = ast::Stmt::Kind::Function;
    function->name = "generic";
    function->visibility = ast::Stmt::Visibility::Public;
    function->isAsync = true;
    function->genericParameters.push_back({"T", {"Printable", "Copy"}});
    function->parameters.push_back("value T");
    function->parameterDefaults.push_back(std::make_unique<ast::Expr>());
    function->parameterDefaults.back()->kind = ast::Expr::Kind::Integer;
    function->parameterDefaults.back()->value = "7";

    auto conditional = std::make_unique<ast::Stmt>();
    conditional->kind = ast::Stmt::Kind::If;
    conditional->condition = std::make_unique<ast::Expr>();
    conditional->condition->kind = ast::Expr::Kind::Boolean;
    conditional->condition->value = "true";

    auto returned = std::make_unique<ast::Stmt>();
    returned->kind = ast::Stmt::Kind::Return;
    returned->expression = std::make_unique<ast::Expr>();
    returned->expression->kind = ast::Expr::Kind::Binary;
    returned->expression->value = "+";
    returned->expression->left = std::make_unique<ast::Expr>();
    returned->expression->left->kind = ast::Expr::Kind::Identifier;
    returned->expression->left->value = "value";
    returned->expression->right = std::make_unique<ast::Expr>();
    returned->expression->right->kind = ast::Expr::Kind::Integer;
    returned->expression->right->value = "1";
    conditional->body.push_back(std::move(returned));

    auto alternative = std::make_unique<ast::Stmt>();
    alternative->kind = ast::Stmt::Kind::Return;
    alternative->expression = std::make_unique<ast::Expr>();
    alternative->expression->kind = ast::Expr::Kind::Integer;
    alternative->expression->value = "0";
    conditional->alternative.push_back(std::move(alternative));
    function->body.push_back(std::move(conditional));
    astProgram.statements.push_back(std::move(function));

    auto trait = std::make_unique<ast::Stmt>();
    trait->kind = ast::Stmt::Kind::Trait;
    trait->name = "Printable";
    astProgram.statements.push_back(std::move(trait));
    auto implementation = std::make_unique<ast::Stmt>();
    implementation->kind = ast::Stmt::Kind::Impl;
    implementation->name = "Printable for Item";
    astProgram.statements.push_back(std::move(implementation));

    auto lowered = hir::Lowering::run(astProgram);
    assert(lowered.ok());
    assert(lowered.module.root != hir::InvalidNode);
    assert(lowered.module.nodes.size() > 8);
    assert(hir::Verifier::verify(lowered.module).empty());

    const hir::Node* loweredFunction = nullptr;
    const hir::Node* loweredBinary = nullptr;
    bool sawTrait = false;
    bool sawImpl = false;
    for (const auto& node : lowered.module.nodes) {
        if (node.kind == hir::NodeKind::Function) loweredFunction = &node;
        if (node.kind == hir::NodeKind::Binary) loweredBinary = &node;
        sawTrait = sawTrait || node.kind == hir::NodeKind::Trait;
        sawImpl = sawImpl || node.kind == hir::NodeKind::Impl;
    }
    assert(loweredFunction);
    assert(loweredFunction->name == "generic");
    assert(loweredFunction->visibility == "public");
    assert(loweredFunction->flag);
    assert(loweredFunction->genericParameters.size() == 1);
    assert(loweredFunction->genericParameters[0].constraints.size() == 2);
    assert(loweredFunction->parameterDefaults.size() == 1);
    assert(loweredBinary);
    assert(lowered.module.get(loweredBinary->left)->value == "value");
    assert(lowered.module.get(loweredBinary->right)->value == "1");
    assert(sawTrait && sawImpl);

    ast::Program groupedProgram;
    auto groupedVariable = std::make_unique<ast::Stmt>();
    groupedVariable->kind = ast::Stmt::Kind::Variable;
    groupedVariable->name = "answer";
    groupedVariable->expression = std::make_unique<ast::Expr>();
    groupedVariable->expression->kind = ast::Expr::Kind::Group;
    groupedVariable->expression->left = std::make_unique<ast::Expr>();
    groupedVariable->expression->left->kind = ast::Expr::Kind::Binary;
    groupedVariable->expression->left->value = "+";
    groupedVariable->expression->left->left = std::make_unique<ast::Expr>();
    groupedVariable->expression->left->left->kind = ast::Expr::Kind::Integer;
    groupedVariable->expression->left->left->value = "20";
    groupedVariable->expression->left->right = std::make_unique<ast::Expr>();
    groupedVariable->expression->left->right->kind = ast::Expr::Kind::Integer;
    groupedVariable->expression->left->right->value = "22";
    groupedProgram.statements.push_back(std::move(groupedVariable));
    auto groupedHIR = hir::Lowering::run(groupedProgram);
    assert(groupedHIR.ok());
    std::size_t groupsBefore = 0;
    for (const auto& node : groupedHIR.module.nodes)
        if (node.kind == hir::NodeKind::Group) ++groupsBefore;
    assert(groupsBefore == 1);
    const auto hirOptimization = hir::Optimizer::run(groupedHIR.module);
    assert(hirOptimization.ok());
    assert(hirOptimization.statistics.passesExecuted == 2);
    assert(hirOptimization.statistics.groupExpressionsEliminated == 1);
    assert(hirOptimization.statistics.integerExpressionsFolded == 1);
    bool foundFoldedAnswer = false;
    for (const auto& node : groupedHIR.module.nodes)
        if (node.kind == hir::NodeKind::Integer && node.value == "42")
            foundFoldedAnswer = true;
    assert(foundFoldedAnswer);

    ast::Program multiplyProgram;
    auto multiplyVariable = std::make_unique<ast::Stmt>();
    multiplyVariable->kind = ast::Stmt::Kind::Variable;
    multiplyVariable->name = "product";
    multiplyVariable->expression = std::make_unique<ast::Expr>();
    multiplyVariable->expression->kind = ast::Expr::Kind::Binary;
    multiplyVariable->expression->value = "*";
    multiplyVariable->expression->left = std::make_unique<ast::Expr>();
    multiplyVariable->expression->left->kind = ast::Expr::Kind::Integer;
    multiplyVariable->expression->left->value = "6";
    multiplyVariable->expression->right = std::make_unique<ast::Expr>();
    multiplyVariable->expression->right->kind = ast::Expr::Kind::Integer;
    multiplyVariable->expression->right->value = "7";
    multiplyProgram.statements.push_back(std::move(multiplyVariable));
    auto multiplyHIR = hir::Lowering::run(multiplyProgram);
    assert(multiplyHIR.ok());
    const auto multiplyOptimization = hir::Optimizer::run(multiplyHIR.module);
    assert(multiplyOptimization.ok());
    assert(multiplyOptimization.statistics.integerExpressionsFolded == 1);
    bool foundProduct = false;
    for (const auto& node : multiplyHIR.module.nodes)
        if (node.kind == hir::NodeKind::Integer && node.value == "42")
            foundProduct = true;
    assert(foundProduct);

    ast::Program multiplyOverflowProgram;
    auto multiplyOverflowVariable = std::make_unique<ast::Stmt>();
    multiplyOverflowVariable->kind = ast::Stmt::Kind::Variable;
    multiplyOverflowVariable->name = "overflow";
    multiplyOverflowVariable->expression = std::make_unique<ast::Expr>();
    multiplyOverflowVariable->expression->kind = ast::Expr::Kind::Binary;
    multiplyOverflowVariable->expression->value = "*";
    multiplyOverflowVariable->expression->left = std::make_unique<ast::Expr>();
    multiplyOverflowVariable->expression->left->kind = ast::Expr::Kind::Integer;
    multiplyOverflowVariable->expression->left->value = "9223372036854775807";
    multiplyOverflowVariable->expression->right = std::make_unique<ast::Expr>();
    multiplyOverflowVariable->expression->right->kind = ast::Expr::Kind::Integer;
    multiplyOverflowVariable->expression->right->value = "2";
    multiplyOverflowProgram.statements.push_back(std::move(multiplyOverflowVariable));
    auto multiplyOverflowHIR = hir::Lowering::run(multiplyOverflowProgram);
    assert(multiplyOverflowHIR.ok());
    const auto multiplyOverflowOptimization =
        hir::Optimizer::run(multiplyOverflowHIR.module);
    assert(multiplyOverflowOptimization.ok());
    bool multiplyOverflowExpressionPreserved = false;
    for (const auto& node : multiplyOverflowHIR.module.nodes)
        if (node.kind == hir::NodeKind::Binary && node.value == "*")
            multiplyOverflowExpressionPreserved = true;
    assert(multiplyOverflowExpressionPreserved);

    ast::Program divisionProgram;
    auto divisionVariable = std::make_unique<ast::Stmt>();
    divisionVariable->kind = ast::Stmt::Kind::Variable;
    divisionVariable->name = "quotient";
    divisionVariable->expression = std::make_unique<ast::Expr>();
    divisionVariable->expression->kind = ast::Expr::Kind::Binary;
    divisionVariable->expression->value = "/";
    divisionVariable->expression->left = std::make_unique<ast::Expr>();
    divisionVariable->expression->left->kind = ast::Expr::Kind::Integer;
    divisionVariable->expression->left->value = "84";
    divisionVariable->expression->right = std::make_unique<ast::Expr>();
    divisionVariable->expression->right->kind = ast::Expr::Kind::Integer;
    divisionVariable->expression->right->value = "2";
    divisionProgram.statements.push_back(std::move(divisionVariable));
    auto divisionHIR = hir::Lowering::run(divisionProgram);
    assert(divisionHIR.ok());
    const auto divisionOptimization = hir::Optimizer::run(divisionHIR.module);
    assert(divisionOptimization.ok());
    bool foundQuotient = false;
    for (const auto& node : divisionHIR.module.nodes)
        if (node.kind == hir::NodeKind::Integer && node.value == "42")
            foundQuotient = true;
    assert(foundQuotient);

    ast::Program divideByZeroProgram;
    auto divideByZeroVariable = std::make_unique<ast::Stmt>();
    divideByZeroVariable->kind = ast::Stmt::Kind::Variable;
    divideByZeroVariable->name = "invalid";
    divideByZeroVariable->expression = std::make_unique<ast::Expr>();
    divideByZeroVariable->expression->kind = ast::Expr::Kind::Binary;
    divideByZeroVariable->expression->value = "/";
    divideByZeroVariable->expression->left = std::make_unique<ast::Expr>();
    divideByZeroVariable->expression->left->kind = ast::Expr::Kind::Integer;
    divideByZeroVariable->expression->left->value = "1";
    divideByZeroVariable->expression->right = std::make_unique<ast::Expr>();
    divideByZeroVariable->expression->right->kind = ast::Expr::Kind::Integer;
    divideByZeroVariable->expression->right->value = "0";
    divideByZeroProgram.statements.push_back(std::move(divideByZeroVariable));
    auto divideByZeroHIR = hir::Lowering::run(divideByZeroProgram);
    assert(divideByZeroHIR.ok());
    const auto divideByZeroOptimization = hir::Optimizer::run(divideByZeroHIR.module);
    assert(divideByZeroOptimization.ok());
    bool divideByZeroPreserved = false;
    for (const auto& node : divideByZeroHIR.module.nodes)
        if (node.kind == hir::NodeKind::Binary && node.value == "/")
            divideByZeroPreserved = true;
    assert(divideByZeroPreserved);

    ast::Program remainderProgram;
    auto remainderVariable = std::make_unique<ast::Stmt>();
    remainderVariable->kind = ast::Stmt::Kind::Variable;
    remainderVariable->name = "remainder";
    remainderVariable->expression = std::make_unique<ast::Expr>();
    remainderVariable->expression->kind = ast::Expr::Kind::Binary;
    remainderVariable->expression->value = "%";
    remainderVariable->expression->left = std::make_unique<ast::Expr>();
    remainderVariable->expression->left->kind = ast::Expr::Kind::Integer;
    remainderVariable->expression->left->value = "17";
    remainderVariable->expression->right = std::make_unique<ast::Expr>();
    remainderVariable->expression->right->kind = ast::Expr::Kind::Integer;
    remainderVariable->expression->right->value = "5";
    remainderProgram.statements.push_back(std::move(remainderVariable));
    auto remainderHIR = hir::Lowering::run(remainderProgram);
    assert(remainderHIR.ok());
    const auto remainderOptimization = hir::Optimizer::run(remainderHIR.module);
    assert(remainderOptimization.ok());
    bool foundRemainder = false;
    for (const auto& node : remainderHIR.module.nodes)
        if (node.kind == hir::NodeKind::Integer && node.value == "2")
            foundRemainder = true;
    assert(foundRemainder);

    ast::Program divisionOverflowProgram;
    auto divisionOverflowVariable = std::make_unique<ast::Stmt>();
    divisionOverflowVariable->kind = ast::Stmt::Kind::Variable;
    divisionOverflowVariable->name = "divisionOverflow";
    divisionOverflowVariable->expression = std::make_unique<ast::Expr>();
    divisionOverflowVariable->expression->kind = ast::Expr::Kind::Binary;
    divisionOverflowVariable->expression->value = "/";
    divisionOverflowVariable->expression->left = std::make_unique<ast::Expr>();
    divisionOverflowVariable->expression->left->kind = ast::Expr::Kind::Integer;
    divisionOverflowVariable->expression->left->value = "-9223372036854775808";
    divisionOverflowVariable->expression->right = std::make_unique<ast::Expr>();
    divisionOverflowVariable->expression->right->kind = ast::Expr::Kind::Integer;
    divisionOverflowVariable->expression->right->value = "-1";
    divisionOverflowProgram.statements.push_back(std::move(divisionOverflowVariable));
    auto divisionOverflowHIR = hir::Lowering::run(divisionOverflowProgram);
    assert(divisionOverflowHIR.ok());
    const auto divisionOverflowOptimization =
        hir::Optimizer::run(divisionOverflowHIR.module);
    assert(divisionOverflowOptimization.ok());
    bool divisionOverflowPreserved = false;
    for (const auto& node : divisionOverflowHIR.module.nodes)
        if (node.kind == hir::NodeKind::Binary && node.value == "/")
            divisionOverflowPreserved = true;
    assert(divisionOverflowPreserved);

    ast::Program unaryProgram;
    auto unaryVariable = std::make_unique<ast::Stmt>();
    unaryVariable->kind = ast::Stmt::Kind::Variable;
    unaryVariable->name = "negative";
    unaryVariable->expression = std::make_unique<ast::Expr>();
    unaryVariable->expression->kind = ast::Expr::Kind::Unary;
    unaryVariable->expression->value = "-";
    unaryVariable->expression->left = std::make_unique<ast::Expr>();
    unaryVariable->expression->left->kind = ast::Expr::Kind::Integer;
    unaryVariable->expression->left->value = "42";
    unaryProgram.statements.push_back(std::move(unaryVariable));
    auto unaryHIR = hir::Lowering::run(unaryProgram);
    assert(unaryHIR.ok());
    const auto unaryOptimization = hir::Optimizer::run(unaryHIR.module);
    assert(unaryOptimization.ok());
    assert(unaryOptimization.statistics.integerExpressionsFolded == 1);
    bool foundNegativeLiteral = false;
    for (const auto& node : unaryHIR.module.nodes)
        if (node.kind == hir::NodeKind::Integer && node.value == "-42")
            foundNegativeLiteral = true;
    assert(foundNegativeLiteral);
    assert(hir::Verifier::verify(unaryHIR.module).empty());

    ast::Program overflowProgram;
    auto overflowVariable = std::make_unique<ast::Stmt>();
    overflowVariable->kind = ast::Stmt::Kind::Variable;
    overflowVariable->name = "overflow";
    overflowVariable->expression = std::make_unique<ast::Expr>();
    overflowVariable->expression->kind = ast::Expr::Kind::Binary;
    overflowVariable->expression->value = "+";
    overflowVariable->expression->left = std::make_unique<ast::Expr>();
    overflowVariable->expression->left->kind = ast::Expr::Kind::Integer;
    overflowVariable->expression->left->value = "9223372036854775807";
    overflowVariable->expression->right = std::make_unique<ast::Expr>();
    overflowVariable->expression->right->kind = ast::Expr::Kind::Integer;
    overflowVariable->expression->right->value = "1";
    overflowProgram.statements.push_back(std::move(overflowVariable));
    auto overflowHIR = hir::Lowering::run(overflowProgram);
    assert(overflowHIR.ok());
    const auto overflowOptimization = hir::Optimizer::run(overflowHIR.module);
    assert(overflowOptimization.ok());
    assert(overflowOptimization.statistics.integerExpressionsFolded == 0);
    bool overflowExpressionPreserved = false;
    for (const auto& node : overflowHIR.module.nodes)
        if (node.kind == hir::NodeKind::Binary && node.value == "+")
            overflowExpressionPreserved = true;
    assert(overflowExpressionPreserved);
    assert(hir::Verifier::verify(overflowHIR.module).empty());

    ast::Program overloadedOperatorProgram;
    auto operatorFunction = std::make_unique<ast::Stmt>();
    operatorFunction->kind = ast::Stmt::Kind::Function;
    operatorFunction->name = "customAdd";
    operatorFunction->isOperator = true;
    operatorFunction->operatorSymbol = "+";
    operatorFunction->annotation = "int";
    operatorFunction->parameters = {"left: int", "right: int"};
    overloadedOperatorProgram.statements.push_back(std::move(operatorFunction));
    auto overloadedVariable = std::make_unique<ast::Stmt>();
    overloadedVariable->kind = ast::Stmt::Kind::Variable;
    overloadedVariable->name = "customResult";
    overloadedVariable->expression = std::make_unique<ast::Expr>();
    overloadedVariable->expression->kind = ast::Expr::Kind::Binary;
    overloadedVariable->expression->value = "+";
    overloadedVariable->expression->left = std::make_unique<ast::Expr>();
    overloadedVariable->expression->left->kind = ast::Expr::Kind::Integer;
    overloadedVariable->expression->left->value = "20";
    overloadedVariable->expression->right = std::make_unique<ast::Expr>();
    overloadedVariable->expression->right->kind = ast::Expr::Kind::Integer;
    overloadedVariable->expression->right->value = "22";
    overloadedOperatorProgram.statements.push_back(std::move(overloadedVariable));
    auto overloadedHIR = hir::Lowering::run(overloadedOperatorProgram);
    assert(overloadedHIR.ok());
    const auto overloadedOptimization = hir::Optimizer::run(overloadedHIR.module);
    assert(overloadedOptimization.ok());
    assert(overloadedOptimization.statistics.integerExpressionsFolded == 0);
    bool overloadedExpressionPreserved = false;
    for (const auto& node : overloadedHIR.module.nodes)
        if (node.kind == hir::NodeKind::Binary && node.value == "+")
            overloadedExpressionPreserved = true;
    assert(overloadedExpressionPreserved);

    ast::Program falseLoopProgram;
    auto falseLoop = std::make_unique<ast::Stmt>();
    falseLoop->kind = ast::Stmt::Kind::While;
    falseLoop->condition = std::make_unique<ast::Expr>();
    falseLoop->condition->kind = ast::Expr::Kind::Boolean;
    falseLoop->condition->value = "false";
    auto unreachableLoopReturn = std::make_unique<ast::Stmt>();
    unreachableLoopReturn->kind = ast::Stmt::Kind::Return;
    unreachableLoopReturn->expression = std::make_unique<ast::Expr>();
    unreachableLoopReturn->expression->kind = ast::Expr::Kind::Integer;
    unreachableLoopReturn->expression->value = "99";
    falseLoop->body.push_back(std::move(unreachableLoopReturn));
    falseLoopProgram.statements.push_back(std::move(falseLoop));
    auto falseLoopHIR = hir::Lowering::run(falseLoopProgram);
    assert(falseLoopHIR.ok());
    const auto falseLoopOptimization = hir::Optimizer::run(falseLoopHIR.module);
    assert(falseLoopOptimization.ok());
    assert(falseLoopOptimization.statistics.constantLoopsEliminated == 1);
    bool retainedWhile = false;
    bool retainedUnreachableReturn = false;
    bool retainedEmptyBlock = false;
    for (const auto& node : falseLoopHIR.module.nodes) {
        retainedWhile = retainedWhile || node.kind == hir::NodeKind::While;
        retainedUnreachableReturn = retainedUnreachableReturn ||
                                    (node.kind == hir::NodeKind::Return);
        retainedEmptyBlock = retainedEmptyBlock ||
                             (node.kind == hir::NodeKind::Block && node.body.empty());
    }
    assert(!retainedWhile && !retainedUnreachableReturn && retainedEmptyBlock);
    assert(hir::Verifier::verify(falseLoopHIR.module).empty());

    ast::Program booleanHIRProgram;
    auto booleanVariable = std::make_unique<ast::Stmt>();
    booleanVariable->kind = ast::Stmt::Kind::Variable;
    booleanVariable->name = "flag";
    booleanVariable->expression = std::make_unique<ast::Expr>();
    booleanVariable->expression->kind = ast::Expr::Kind::Binary;
    booleanVariable->expression->value = "&&";
    booleanVariable->expression->left = std::make_unique<ast::Expr>();
    booleanVariable->expression->left->kind = ast::Expr::Kind::Boolean;
    booleanVariable->expression->left->value = "true";
    booleanVariable->expression->right = std::make_unique<ast::Expr>();
    booleanVariable->expression->right->kind = ast::Expr::Kind::Boolean;
    booleanVariable->expression->right->value = "false";
    booleanHIRProgram.statements.push_back(std::move(booleanVariable));
    auto booleanHIR = hir::Lowering::run(booleanHIRProgram);
    assert(booleanHIR.ok());
    const auto booleanOptimization = hir::Optimizer::run(booleanHIR.module);
    assert(booleanOptimization.ok());
    assert(booleanOptimization.statistics.booleanExpressionsFolded == 1);
    bool foundFalseLiteral = false;
    for (const auto& node : booleanHIR.module.nodes)
        if (node.kind == hir::NodeKind::Boolean && node.value == "false")
            foundFalseLiteral = true;
    assert(foundFalseLiteral && hir::Verifier::verify(booleanHIR.module).empty());

    // HIR folds all six literal integer comparisons, but never bypasses
    // a declared overload before semantic resolution.
    ast::Program integerComparisonProgram;
    const std::vector<std::pair<std::string, std::pair<std::string, std::string>>>
        integerComparisons = {
            {"==", {"1", "1"}}, {"!=", {"1", "2"}},
            {"<", {"1", "2"}}, {"<=", {"2", "2"}},
            {">", {"3", "2"}}, {">=", {"3", "4"}}
        };
    for (std::size_t index = 0; index < integerComparisons.size(); ++index) {
        auto variable = std::make_unique<ast::Stmt>();
        variable->kind = ast::Stmt::Kind::Variable;
        variable->name = "comparison" + std::to_string(index);
        variable->expression = std::make_unique<ast::Expr>();
        variable->expression->kind = ast::Expr::Kind::Binary;
        variable->expression->value = integerComparisons[index].first;
        variable->expression->left = std::make_unique<ast::Expr>();
        variable->expression->left->kind = ast::Expr::Kind::Integer;
        variable->expression->left->value = integerComparisons[index].second.first;
        variable->expression->right = std::make_unique<ast::Expr>();
        variable->expression->right->kind = ast::Expr::Kind::Integer;
        variable->expression->right->value = integerComparisons[index].second.second;
        integerComparisonProgram.statements.push_back(std::move(variable));
    }
    auto integerComparisonHIR = hir::Lowering::run(integerComparisonProgram);
    assert(integerComparisonHIR.ok());
    const auto integerComparisonOptimization =
        hir::Optimizer::run(integerComparisonHIR.module);
    assert(integerComparisonOptimization.ok());
    assert(integerComparisonOptimization.statistics.integerComparisonsFolded == 6);
    std::size_t foldedTrueComparisons = 0;
    std::size_t foldedFalseComparisons = 0;
    for (const auto& node : integerComparisonHIR.module.nodes) {
        if (node.kind != hir::NodeKind::Boolean) continue;
        if (node.value == "true") ++foldedTrueComparisons;
        if (node.value == "false") ++foldedFalseComparisons;
    }
    assert(foldedTrueComparisons == 5 && foldedFalseComparisons == 1);
    assert(hir::Verifier::verify(integerComparisonHIR.module).empty());

    ast::Program overloadedComparisonProgram;
    auto lessOperator = std::make_unique<ast::Stmt>();
    lessOperator->kind = ast::Stmt::Kind::Function;
    lessOperator->name = "custom_less";
    lessOperator->isOperator = true;
    lessOperator->operatorSymbol = "<";
    overloadedComparisonProgram.statements.push_back(std::move(lessOperator));
    auto overloadedComparisonVariable = std::make_unique<ast::Stmt>();
    overloadedComparisonVariable->kind = ast::Stmt::Kind::Variable;
    overloadedComparisonVariable->name = "custom_comparison";
    overloadedComparisonVariable->expression = std::make_unique<ast::Expr>();
    overloadedComparisonVariable->expression->kind = ast::Expr::Kind::Binary;
    overloadedComparisonVariable->expression->value = "<";
    overloadedComparisonVariable->expression->left = std::make_unique<ast::Expr>();
    overloadedComparisonVariable->expression->left->kind = ast::Expr::Kind::Integer;
    overloadedComparisonVariable->expression->left->value = "1";
    overloadedComparisonVariable->expression->right = std::make_unique<ast::Expr>();
    overloadedComparisonVariable->expression->right->kind = ast::Expr::Kind::Integer;
    overloadedComparisonVariable->expression->right->value = "2";
    overloadedComparisonProgram.statements.push_back(std::move(overloadedComparisonVariable));
    auto overloadedComparisonHIR = hir::Lowering::run(overloadedComparisonProgram);
    assert(overloadedComparisonHIR.ok());
    const auto overloadedComparisonOptimization =
        hir::Optimizer::run(overloadedComparisonHIR.module);
    assert(overloadedComparisonOptimization.ok());
    assert(overloadedComparisonOptimization.statistics.integerComparisonsFolded == 0);
    assert(std::any_of(overloadedComparisonHIR.module.nodes.begin(),
        overloadedComparisonHIR.module.nodes.end(), [](const hir::Node& node) {
            return node.kind == hir::NodeKind::Binary && node.value == "<";
        }));
    assert(hir::Verifier::verify(overloadedComparisonHIR.module).empty());

    ast::Program overloadedBooleanProgram;
    auto logicalOperator = std::make_unique<ast::Stmt>();
    logicalOperator->kind = ast::Stmt::Kind::Function;
    logicalOperator->name = "custom_and";
    logicalOperator->isOperator = true;
    logicalOperator->operatorSymbol = "&&";
    overloadedBooleanProgram.statements.push_back(std::move(logicalOperator));
    auto overloadedBooleanVariable = std::make_unique<ast::Stmt>();
    overloadedBooleanVariable->kind = ast::Stmt::Kind::Variable;
    overloadedBooleanVariable->name = "custom_flag";
    overloadedBooleanVariable->expression = std::make_unique<ast::Expr>();
    overloadedBooleanVariable->expression->kind = ast::Expr::Kind::Binary;
    overloadedBooleanVariable->expression->value = "&&";
    overloadedBooleanVariable->expression->left = std::make_unique<ast::Expr>();
    overloadedBooleanVariable->expression->left->kind = ast::Expr::Kind::Boolean;
    overloadedBooleanVariable->expression->left->value = "true";
    overloadedBooleanVariable->expression->right = std::make_unique<ast::Expr>();
    overloadedBooleanVariable->expression->right->kind = ast::Expr::Kind::Boolean;
    overloadedBooleanVariable->expression->right->value = "false";
    overloadedBooleanProgram.statements.push_back(std::move(overloadedBooleanVariable));
    auto overloadedBooleanHIR = hir::Lowering::run(overloadedBooleanProgram);
    assert(overloadedBooleanHIR.ok());
    const auto overloadedBooleanOptimization = hir::Optimizer::run(overloadedBooleanHIR.module);
    assert(overloadedBooleanOptimization.ok());
    assert(overloadedBooleanOptimization.statistics.booleanExpressionsFolded == 0);
    bool overloadedBooleanExpressionPreserved = false;
    for (const auto& node : overloadedBooleanHIR.module.nodes)
        if (node.kind == hir::NodeKind::Binary && node.value == "&&")
            overloadedBooleanExpressionPreserved = true;
    assert(overloadedBooleanExpressionPreserved);

    // Boolean folding precedes branch pruning so a constant expression can
    // select the reachable branch in the same optimizer invocation.
    ast::Program booleanBranchProgram;
    auto booleanConditional = std::make_unique<ast::Stmt>();
    booleanConditional->kind = ast::Stmt::Kind::If;
    booleanConditional->condition = std::make_unique<ast::Expr>();
    booleanConditional->condition->kind = ast::Expr::Kind::Binary;
    booleanConditional->condition->value = "||";
    booleanConditional->condition->left = std::make_unique<ast::Expr>();
    booleanConditional->condition->left->kind = ast::Expr::Kind::Boolean;
    booleanConditional->condition->left->value = "false";
    booleanConditional->condition->right = std::make_unique<ast::Expr>();
    booleanConditional->condition->right->kind = ast::Expr::Kind::Boolean;
    booleanConditional->condition->right->value = "true";
    auto trueBranchReturn = std::make_unique<ast::Stmt>();
    trueBranchReturn->kind = ast::Stmt::Kind::Return;
    trueBranchReturn->expression = std::make_unique<ast::Expr>();
    trueBranchReturn->expression->kind = ast::Expr::Kind::Integer;
    trueBranchReturn->expression->value = "7";
    booleanConditional->body.push_back(std::move(trueBranchReturn));
    auto falseBranchReturn = std::make_unique<ast::Stmt>();
    falseBranchReturn->kind = ast::Stmt::Kind::Return;
    falseBranchReturn->expression = std::make_unique<ast::Expr>();
    falseBranchReturn->expression->kind = ast::Expr::Kind::Integer;
    falseBranchReturn->expression->value = "9";
    booleanConditional->alternative.push_back(std::move(falseBranchReturn));
    booleanBranchProgram.statements.push_back(std::move(booleanConditional));
    auto booleanBranchHIR = hir::Lowering::run(booleanBranchProgram);
    assert(booleanBranchHIR.ok());
    const auto booleanBranchOptimization = hir::Optimizer::run(booleanBranchHIR.module);
    assert(booleanBranchOptimization.ok());
    assert(booleanBranchOptimization.statistics.booleanExpressionsFolded == 1);
    assert(booleanBranchOptimization.statistics.constantBranchesFolded == 1);
    bool booleanBranchSelected = false;
    bool booleanBranchDiscarded = false;
    for (const auto& node : booleanBranchHIR.module.nodes) {
        assert(node.kind != hir::NodeKind::If);
        if (node.kind == hir::NodeKind::Integer && node.value == "7")
            booleanBranchSelected = true;
        if (node.kind == hir::NodeKind::Integer && node.value == "9")
            booleanBranchDiscarded = true;
    }
    assert(booleanBranchSelected && !booleanBranchDiscarded);
    assert(hir::Verifier::verify(booleanBranchHIR.module).empty());

    // Literal integer comparison folding feeds constant-if pruning in
    // the same HIR optimizer run.
    ast::Program integerComparisonBranchProgram;
    auto integerComparisonConditional = std::make_unique<ast::Stmt>();
    integerComparisonConditional->kind = ast::Stmt::Kind::If;
    integerComparisonConditional->condition = std::make_unique<ast::Expr>();
    integerComparisonConditional->condition->kind = ast::Expr::Kind::Binary;
    integerComparisonConditional->condition->value = "<";
    integerComparisonConditional->condition->left = std::make_unique<ast::Expr>();
    integerComparisonConditional->condition->left->kind = ast::Expr::Kind::Integer;
    integerComparisonConditional->condition->left->value = "2";
    integerComparisonConditional->condition->right = std::make_unique<ast::Expr>();
    integerComparisonConditional->condition->right->kind = ast::Expr::Kind::Integer;
    integerComparisonConditional->condition->right->value = "3";
    auto integerSelectedReturn = std::make_unique<ast::Stmt>();
    integerSelectedReturn->kind = ast::Stmt::Kind::Return;
    integerSelectedReturn->expression = std::make_unique<ast::Expr>();
    integerSelectedReturn->expression->kind = ast::Expr::Kind::Integer;
    integerSelectedReturn->expression->value = "7";
    integerComparisonConditional->body.push_back(std::move(integerSelectedReturn));
    auto integerDiscardedReturn = std::make_unique<ast::Stmt>();
    integerDiscardedReturn->kind = ast::Stmt::Kind::Return;
    integerDiscardedReturn->expression = std::make_unique<ast::Expr>();
    integerDiscardedReturn->expression->kind = ast::Expr::Kind::Integer;
    integerDiscardedReturn->expression->value = "9";
    integerComparisonConditional->alternative.push_back(std::move(integerDiscardedReturn));
    integerComparisonBranchProgram.statements.push_back(
        std::move(integerComparisonConditional));
    auto integerComparisonBranchHIR =
        hir::Lowering::run(integerComparisonBranchProgram);
    assert(integerComparisonBranchHIR.ok());
    const auto integerComparisonBranchOptimization =
        hir::Optimizer::run(integerComparisonBranchHIR.module);
    assert(integerComparisonBranchOptimization.ok());
    assert(integerComparisonBranchOptimization.statistics.integerComparisonsFolded == 1);
    assert(integerComparisonBranchOptimization.statistics.constantBranchesFolded == 1);
    bool integerSelectedBranchSurvived = false;
    bool integerDiscardedBranchSurvived = false;
    for (const auto& node : integerComparisonBranchHIR.module.nodes) {
        assert(node.kind != hir::NodeKind::If);
        if (node.kind == hir::NodeKind::Integer && node.value == "7")
            integerSelectedBranchSurvived = true;
        if (node.kind == hir::NodeKind::Integer && node.value == "9")
            integerDiscardedBranchSurvived = true;
    }
    assert(integerSelectedBranchSurvived && !integerDiscardedBranchSurvived);
    assert(hir::Verifier::verify(integerComparisonBranchHIR.module).empty());

    ast::Program branchProgram;
    auto conditionalStatement = std::make_unique<ast::Stmt>();
    conditionalStatement->kind = ast::Stmt::Kind::If;
    conditionalStatement->condition = std::make_unique<ast::Expr>();
    conditionalStatement->condition->kind = ast::Expr::Kind::Boolean;
    conditionalStatement->condition->value = "true";
    auto selectedReturn = std::make_unique<ast::Stmt>();
    selectedReturn->kind = ast::Stmt::Kind::Return;
    selectedReturn->expression = std::make_unique<ast::Expr>();
    selectedReturn->expression->kind = ast::Expr::Kind::Integer;
    selectedReturn->expression->value = "7";
    conditionalStatement->body.push_back(std::move(selectedReturn));
    auto discardedReturn = std::make_unique<ast::Stmt>();
    discardedReturn->kind = ast::Stmt::Kind::Return;
    discardedReturn->expression = std::make_unique<ast::Expr>();
    discardedReturn->expression->kind = ast::Expr::Kind::Integer;
    discardedReturn->expression->value = "9";
    conditionalStatement->alternative.push_back(std::move(discardedReturn));
    branchProgram.statements.push_back(std::move(conditionalStatement));
    auto branchHIR = hir::Lowering::run(branchProgram);
    assert(branchHIR.ok());
    const auto branchOptimization = hir::Optimizer::run(branchHIR.module);
    assert(branchOptimization.ok());
    assert(branchOptimization.statistics.constantBranchesFolded == 1);
    std::size_t survivingReturns = 0;
    bool selectedValueSurvived = false;
    bool discardedValueSurvived = false;
    for (const auto& node : branchHIR.module.nodes) {
        assert(node.kind != hir::NodeKind::If);
        if (node.kind == hir::NodeKind::Return) ++survivingReturns;
        if (node.kind == hir::NodeKind::Integer && node.value == "7")
            selectedValueSurvived = true;
        if (node.kind == hir::NodeKind::Integer && node.value == "9")
            discardedValueSurvived = true;
    }
    assert(survivingReturns == 1 && selectedValueSurvived);
    assert(!discardedValueSurvived);
    assert(hir::Verifier::verify(branchHIR.module).empty());

    for (const auto& node : groupedHIR.module.nodes)
        assert(node.kind != hir::NodeKind::Group);
    assert(hir::Verifier::verify(groupedHIR.module).empty());

    auto malformed = lowered.module;
    malformed.root = hir::InvalidNode;
    assert(!hir::Verifier::verify(malformed).empty());
    malformed = lowered.module;
    malformed.nodes.back().children.push_back(999999);
    assert(!hir::Verifier::verify(malformed).empty());
    malformed = lowered.module;
    malformed.nodes.push_back(hir::Node{});
    assert(!hir::Verifier::verify(malformed).empty());

    assert(thir::Lowering::run().state == pipeline::StageState::Scaffolded);
    assert(sil::Generator::run().state == pipeline::StageState::Scaffolded);
    assert(llvm_backend::Generator::run().state == pipeline::StageState::Scaffolded);
    assert(llvm_backend::Optimizer::run().state == pipeline::StageState::Scaffolded);
    ast::Program semanticProgram;
    auto destructured = std::make_unique<ast::Stmt>();
    destructured->kind = ast::Stmt::Kind::Variable;
    destructured->pattern = std::make_unique<ast::Expr>();
    destructured->pattern->kind = ast::Expr::Kind::Tuple;
    for (const std::string name : {"left", "right"}) {
        auto leaf = std::make_unique<ast::Expr>();
        leaf->kind = ast::Expr::Kind::Identifier;
        leaf->value = name;
        destructured->pattern->arguments.push_back(std::move(leaf));
    }
    destructured->expression = std::make_unique<ast::Expr>();
    destructured->expression->kind = ast::Expr::Kind::Tuple;
    for (const std::string value : {"1", "2"}) {
        auto item = std::make_unique<ast::Expr>();
        item->kind = ast::Expr::Kind::Integer;
        item->value = value;
        destructured->expression->arguments.push_back(std::move(item));
    }
    semanticProgram.statements.push_back(std::move(destructured));

    auto callback = std::make_unique<ast::Stmt>();
    callback->kind = ast::Stmt::Kind::Variable;
    callback->name = "callback";
    callback->expression = std::make_unique<ast::Expr>();
    callback->expression->kind = ast::Expr::Kind::Lambda;
    callback->expression->parameters.push_back("value:int");
    callback->expression->value = "int";
    callback->expression->left = std::make_unique<ast::Expr>();
    callback->expression->left->kind = ast::Expr::Kind::Identifier;
    callback->expression->left->value = "value";
    semanticProgram.statements.push_back(std::move(callback));

    auto typedFunction = std::make_unique<ast::Stmt>();
    typedFunction->kind = ast::Stmt::Kind::Function;
    typedFunction->name = "typedParameter";
    typedFunction->annotation = "int";
    typedFunction->parameters = {"value:int"};
    auto typedReturn = std::make_unique<ast::Stmt>();
    typedReturn->kind = ast::Stmt::Kind::Return;
    typedReturn->expression = std::make_unique<ast::Expr>();
    typedReturn->expression->kind = ast::Expr::Kind::Identifier;
    typedReturn->expression->value = "value";
    typedFunction->body.push_back(std::move(typedReturn));
    semanticProgram.statements.push_back(std::move(typedFunction));

    semantic::SemanticAnalyzer semanticAnalyzer;
    auto semanticResult = semanticAnalyzer.analyze(semanticProgram);
    assert(semanticResult.ok());
    auto typedResult = thir::Lowering::run(semanticProgram, semanticResult.model);
    assert(typedResult.ok());
    std::size_t patternSymbols = 0;
    bool lambdaHasFunctionType = false;
    for (const auto& typedNode : typedResult.module.nodes) {
        if (typedNode.hasSymbol) ++patternSymbols;
        if (typedNode.hasType &&
            typedNode.type.category == thir::TypeCategory::Function)
            lambdaHasFunctionType = true;
    }
    assert(patternSymbols >= 4);
    assert(lambdaHasFunctionType);
    bool functionParameterTypePreserved = false;
    for (std::size_t index = 0; index < typedResult.module.nodes.size(); ++index) {
        const auto& sourceNode = typedResult.module.source.nodes[index];
        const auto& typedNode = typedResult.module.nodes[index];
        if (sourceNode.kind == hir::NodeKind::Function &&
            sourceNode.name == "typedParameter") {
            assert(typedNode.parameters.size() == 1);
            assert(typedNode.parameterTypes.size() == 1);
            assert(typedNode.parameterTypes[0].category == thir::TypeCategory::Integer);
            functionParameterTypePreserved = true;
        }
    }
    assert(functionParameterTypePreserved);

    ast::Program typedConstantsProgram;
    auto typedConstantVariable = std::make_unique<ast::Stmt>();
    typedConstantVariable->kind = ast::Stmt::Kind::Variable;
    typedConstantVariable->name = "answer";
    typedConstantVariable->expression = std::make_unique<ast::Expr>();
    typedConstantVariable->expression->kind = ast::Expr::Kind::Binary;
    typedConstantVariable->expression->value = "+";
    typedConstantVariable->expression->left = std::make_unique<ast::Expr>();
    typedConstantVariable->expression->left->kind = ast::Expr::Kind::Integer;
    typedConstantVariable->expression->left->value = "20";
    typedConstantVariable->expression->right = std::make_unique<ast::Expr>();
    typedConstantVariable->expression->right->kind = ast::Expr::Kind::Integer;
    typedConstantVariable->expression->right->value = "22";
    typedConstantsProgram.statements.push_back(std::move(typedConstantVariable));
    auto typedConstantsSemantics = semanticAnalyzer.analyze(typedConstantsProgram);
    assert(typedConstantsSemantics.ok());
    auto typedConstants = thir::Lowering::run(
        typedConstantsProgram, typedConstantsSemantics.model);
    assert(typedConstants.ok());
    const auto typedOptimization = thir::Optimizer::run(typedConstants.module);
    assert(typedOptimization.ok());
    assert(typedOptimization.statistics.passesExecuted == 25);
    assert(typedOptimization.statistics.integerConstantsDiscovered == 2);
    assert(typedOptimization.statistics.binaryExpressionsFolded == 1);
    bool typedAnswerFolded = false;
    for (const auto& typedNode : typedConstants.module.nodes)
        typedAnswerFolded = typedAnswerFolded ||
            (typedNode.hasConstantValue && typedNode.constantValue == "42");
    assert(typedAnswerFolded);


    const auto appliedTypedFacts = thir::Optimizer::applyToAST(
        typedConstantsProgram, typedConstants.module);
    assert(appliedTypedFacts.empty());
    assert(typedConstantsProgram.statements.front()->expression->kind ==
           ast::Expr::Kind::Integer);
    assert(typedConstantsProgram.statements.front()->expression->value == "42");
    assert(!typedConstantsProgram.statements.front()->expression->left);
    assert(!typedConstantsProgram.statements.front()->expression->right);



    ast::Program immutablePropagationProgram;
    auto immutableBase = std::make_unique<ast::Stmt>();
    immutableBase->kind = ast::Stmt::Kind::Variable;
    immutableBase->name = "base";
    immutableBase->expression = std::make_unique<ast::Expr>();
    immutableBase->expression->kind = ast::Expr::Kind::Integer;
    immutableBase->expression->value = "20";
    immutablePropagationProgram.statements.push_back(std::move(immutableBase));
    auto immutableIntermediate = std::make_unique<ast::Stmt>();
    immutableIntermediate->kind = ast::Stmt::Kind::Variable;
    immutableIntermediate->name = "intermediate";
    immutableIntermediate->expression = std::make_unique<ast::Expr>();
    immutableIntermediate->expression->kind = ast::Expr::Kind::Identifier;
    immutableIntermediate->expression->value = "base";
    immutablePropagationProgram.statements.push_back(std::move(immutableIntermediate));
    auto stringFoldVariable = std::make_unique<ast::Stmt>();
    stringFoldVariable->kind = ast::Stmt::Kind::Variable;
    stringFoldVariable->name = "joinedString";
    stringFoldVariable->expression = std::make_unique<ast::Expr>();
    stringFoldVariable->expression->kind = ast::Expr::Kind::Binary;
    stringFoldVariable->expression->value = "+";
    stringFoldVariable->expression->left = std::make_unique<ast::Expr>();
    stringFoldVariable->expression->left->kind = ast::Expr::Kind::String;
    stringFoldVariable->expression->left->value = "argon";
    stringFoldVariable->expression->right = std::make_unique<ast::Expr>();
    stringFoldVariable->expression->right->kind = ast::Expr::Kind::String;
    stringFoldVariable->expression->right->value = "ui";
    ast::Program stringFoldProgram;
    stringFoldProgram.statements.push_back(std::move(stringFoldVariable));
    auto stringEqualityVariable = std::make_unique<ast::Stmt>();
    stringEqualityVariable->kind = ast::Stmt::Kind::Variable;
    stringEqualityVariable->name = "sameString";
    stringEqualityVariable->expression = std::make_unique<ast::Expr>();
    stringEqualityVariable->expression->kind = ast::Expr::Kind::Binary;
    stringEqualityVariable->expression->value = "==";
    stringEqualityVariable->expression->left = std::make_unique<ast::Expr>();
    stringEqualityVariable->expression->left->kind = ast::Expr::Kind::String;
    stringEqualityVariable->expression->left->value = "argon";
    stringEqualityVariable->expression->right = std::make_unique<ast::Expr>();
    stringEqualityVariable->expression->right->kind = ast::Expr::Kind::String;
    stringEqualityVariable->expression->right->value = "argon";
    stringFoldProgram.statements.push_back(std::move(stringEqualityVariable));
    auto stringAliasVariable = std::make_unique<ast::Stmt>();
    stringAliasVariable->kind = ast::Stmt::Kind::Variable;
    stringAliasVariable->name = "stringAlias";
    stringAliasVariable->expression = std::make_unique<ast::Expr>();
    stringAliasVariable->expression->kind = ast::Expr::Kind::Identifier;
    stringAliasVariable->expression->value = "joinedString";
    stringFoldProgram.statements.push_back(std::move(stringAliasVariable));
    auto stringSuffixVariable = std::make_unique<ast::Stmt>();
    stringSuffixVariable->kind = ast::Stmt::Kind::Variable;
    stringSuffixVariable->name = "stringSuffix";
    stringSuffixVariable->expression = std::make_unique<ast::Expr>();
    stringSuffixVariable->expression->kind = ast::Expr::Kind::Binary;
    stringSuffixVariable->expression->value = "+";
    stringSuffixVariable->expression->left = std::make_unique<ast::Expr>();
    stringSuffixVariable->expression->left->kind = ast::Expr::Kind::Identifier;
    stringSuffixVariable->expression->left->value = "stringAlias";
    stringSuffixVariable->expression->right = std::make_unique<ast::Expr>();
    stringSuffixVariable->expression->right->kind = ast::Expr::Kind::String;
    stringSuffixVariable->expression->right->value = "!";
    stringFoldProgram.statements.push_back(std::move(stringSuffixVariable));
    auto stringFoldSemantics = semanticAnalyzer.analyze(stringFoldProgram);
    assert(stringFoldSemantics.ok());
    auto stringFoldTHIR = thir::Lowering::run(
        stringFoldProgram, stringFoldSemantics.model);
    assert(stringFoldTHIR.ok());
    auto stringFoldOptimization = thir::Optimizer::run(stringFoldTHIR.module);
    assert(stringFoldOptimization.ok());
    assert(stringFoldOptimization.statistics.stringConstantsDiscovered == 5);
    assert(stringFoldOptimization.statistics.stringBindingsPropagated >= 2);
    assert(stringFoldOptimization.statistics.stringExpressionsFolded == 2);
    assert(stringFoldOptimization.statistics.stringComparisonsFolded == 1);
    assert(stringFoldOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        stringFoldProgram, stringFoldTHIR.module).empty());
    assert(stringFoldProgram.statements.front()->expression->kind ==
           ast::Expr::Kind::String);
    assert(stringFoldProgram.statements.front()->expression->value == "argonui");
    assert(stringFoldProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Boolean);
    assert(stringFoldProgram.statements[1]->expression->value == "true");
    assert(stringFoldProgram.statements.back()->expression->kind ==
           ast::Expr::Kind::String);
    assert(stringFoldProgram.statements.back()->expression->value == "argonui!");

    auto immutableAnswer = std::make_unique<ast::Stmt>();
    immutableAnswer->kind = ast::Stmt::Kind::Variable;
    immutableAnswer->name = "answer";
    immutableAnswer->expression = std::make_unique<ast::Expr>();
    immutableAnswer->expression->kind = ast::Expr::Kind::Binary;
    immutableAnswer->expression->value = "+";
    immutableAnswer->expression->left = std::make_unique<ast::Expr>();
    immutableAnswer->expression->left->kind = ast::Expr::Kind::Identifier;
    immutableAnswer->expression->left->value = "intermediate";
    immutableAnswer->expression->right = std::make_unique<ast::Expr>();
    immutableAnswer->expression->right->kind = ast::Expr::Kind::Integer;
    immutableAnswer->expression->right->value = "22";
    immutablePropagationProgram.statements.push_back(std::move(immutableAnswer));
    auto immutableSemantics = semanticAnalyzer.analyze(immutablePropagationProgram);
    assert(immutableSemantics.ok());
    auto immutableTHIR = thir::Lowering::run(
        immutablePropagationProgram, immutableSemantics.model);
    assert(immutableTHIR.ok());
    auto immutableOptimization = thir::Optimizer::run(immutableTHIR.module);
    assert(immutableOptimization.ok());
    assert(immutableOptimization.statistics.immutableBindingsPropagated == 2);
    assert(immutableOptimization.statistics.binaryExpressionsFolded == 1);
    assert(thir::Optimizer::applyToAST(
        immutablePropagationProgram, immutableTHIR.module).empty());
    assert(immutablePropagationProgram.statements[2]->expression->kind ==
           ast::Expr::Kind::Integer);
    assert(immutablePropagationProgram.statements[2]->expression->value == "42");


    ast::Program mutablePropagationProgram;
    auto mutableBase = std::make_unique<ast::Stmt>();
    mutableBase->kind = ast::Stmt::Kind::Variable;
    mutableBase->bindingKind = ast::Stmt::BindingKind::Var;
    mutableBase->name = "mutableBase";
    mutableBase->expression = std::make_unique<ast::Expr>();
    mutableBase->expression->kind = ast::Expr::Kind::Integer;
    mutableBase->expression->value = "20";
    mutablePropagationProgram.statements.push_back(std::move(mutableBase));
    auto mutableAnswer = std::make_unique<ast::Stmt>();
    mutableAnswer->kind = ast::Stmt::Kind::Variable;
    mutableAnswer->name = "mutableAnswer";
    mutableAnswer->expression = std::make_unique<ast::Expr>();
    mutableAnswer->expression->kind = ast::Expr::Kind::Binary;
    mutableAnswer->expression->value = "+";
    mutableAnswer->expression->left = std::make_unique<ast::Expr>();
    mutableAnswer->expression->left->kind = ast::Expr::Kind::Identifier;
    mutableAnswer->expression->left->value = "mutableBase";
    mutableAnswer->expression->right = std::make_unique<ast::Expr>();
    mutableAnswer->expression->right->kind = ast::Expr::Kind::Integer;
    mutableAnswer->expression->right->value = "22";
    mutablePropagationProgram.statements.push_back(std::move(mutableAnswer));
    auto mutableSemantics = semanticAnalyzer.analyze(mutablePropagationProgram);
    assert(mutableSemantics.ok());
    auto mutableTHIR = thir::Lowering::run(
        mutablePropagationProgram, mutableSemantics.model);
    assert(mutableTHIR.ok());
    auto mutableOptimization = thir::Optimizer::run(mutableTHIR.module);
    assert(mutableOptimization.ok());
    assert(mutableOptimization.statistics.immutableBindingsPropagated == 0);
    assert(mutableOptimization.statistics.binaryExpressionsFolded == 0);
    assert(thir::Optimizer::applyToAST(
        mutablePropagationProgram, mutableTHIR.module).empty());
    assert(mutablePropagationProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Binary);

    ast::Program typedBranchProgram;
    auto typedBranch = std::make_unique<ast::Stmt>();
    typedBranch->kind = ast::Stmt::Kind::If;
    typedBranch->condition = std::make_unique<ast::Expr>();
    typedBranch->condition->kind = ast::Expr::Kind::Boolean;
    typedBranch->condition->value = "true";
    auto selectedBranchValue = std::make_unique<ast::Stmt>();
    selectedBranchValue->kind = ast::Stmt::Kind::Variable;
    selectedBranchValue->name = "selected";
    selectedBranchValue->expression = std::make_unique<ast::Expr>();
    selectedBranchValue->expression->kind = ast::Expr::Kind::Integer;
    selectedBranchValue->expression->value = "7";
    typedBranch->body.push_back(std::move(selectedBranchValue));
    auto discardedBranchValue = std::make_unique<ast::Stmt>();
    discardedBranchValue->kind = ast::Stmt::Kind::Variable;
    discardedBranchValue->name = "discarded";
    discardedBranchValue->expression = std::make_unique<ast::Expr>();
    discardedBranchValue->expression->kind = ast::Expr::Kind::Integer;
    discardedBranchValue->expression->value = "9";
    typedBranch->alternative.push_back(std::move(discardedBranchValue));
    typedBranchProgram.statements.push_back(std::move(typedBranch));
    auto typedBranchSemantics = semanticAnalyzer.analyze(typedBranchProgram);
    assert(typedBranchSemantics.ok());
    auto typedBranchHIR = thir::Lowering::run(
        typedBranchProgram, typedBranchSemantics.model);
    assert(typedBranchHIR.ok());
    auto typedBranchOptimization = thir::Optimizer::run(typedBranchHIR.module);
    assert(typedBranchOptimization.ok());
    assert(typedBranchOptimization.statistics.booleanConstantsDiscovered == 1);
    assert(typedBranchOptimization.statistics.constantBranchesIdentified == 1);
    assert(thir::Optimizer::applyToAST(
        typedBranchProgram, typedBranchHIR.module).empty());
    assert(typedBranchProgram.statements.front()->kind == ast::Stmt::Kind::Block);
    assert(typedBranchProgram.statements.front()->body.size() == 1);
    assert(typedBranchProgram.statements.front()->alternative.empty());
    assert(typedBranchProgram.statements.front()->body.front()->name == "selected");

    ast::Program typedOverflowProgram;
    auto typedOverflowVariable = std::make_unique<ast::Stmt>();
    typedOverflowVariable->kind = ast::Stmt::Kind::Variable;
    typedOverflowVariable->name = "overflow";
    typedOverflowVariable->expression = std::make_unique<ast::Expr>();
    typedOverflowVariable->expression->kind = ast::Expr::Kind::Binary;
    typedOverflowVariable->expression->value = "+";
    typedOverflowVariable->expression->left = std::make_unique<ast::Expr>();
    typedOverflowVariable->expression->left->kind = ast::Expr::Kind::Integer;
    typedOverflowVariable->expression->left->value = "9223372036854775807";
    typedOverflowVariable->expression->right = std::make_unique<ast::Expr>();
    typedOverflowVariable->expression->right->kind = ast::Expr::Kind::Integer;
    typedOverflowVariable->expression->right->value = "1";
    typedOverflowProgram.statements.push_back(std::move(typedOverflowVariable));
    auto typedOverflowSemantics = semanticAnalyzer.analyze(typedOverflowProgram);
    assert(typedOverflowSemantics.ok());
    auto typedOverflow = thir::Lowering::run(
        typedOverflowProgram, typedOverflowSemantics.model);
    assert(typedOverflow.ok());
    const auto typedOverflowOptimization = thir::Optimizer::run(typedOverflow.module);
    assert(typedOverflowOptimization.ok());
    assert(typedOverflowOptimization.statistics.binaryExpressionsFolded == 0);



    ast::Program integerIdentityProgram;
    auto integerIdentitySource = std::make_unique<ast::Stmt>();
    integerIdentitySource->kind = ast::Stmt::Kind::Variable;
    integerIdentitySource->bindingKind = ast::Stmt::BindingKind::Var;
    integerIdentitySource->name = "identityInput";
    integerIdentitySource->expression = std::make_unique<ast::Expr>();
    integerIdentitySource->expression->kind = ast::Expr::Kind::Integer;
    integerIdentitySource->expression->value = "5";
    integerIdentityProgram.statements.push_back(std::move(integerIdentitySource));
    auto integerIdentityResult = std::make_unique<ast::Stmt>();
    integerIdentityResult->kind = ast::Stmt::Kind::Variable;
    integerIdentityResult->name = "identityResult";
    integerIdentityResult->expression = std::make_unique<ast::Expr>();
    integerIdentityResult->expression->kind = ast::Expr::Kind::Binary;
    integerIdentityResult->expression->value = "+";
    integerIdentityResult->expression->left = std::make_unique<ast::Expr>();
    integerIdentityResult->expression->left->kind = ast::Expr::Kind::Identifier;
    integerIdentityResult->expression->left->value = "identityInput";
    integerIdentityResult->expression->right = std::make_unique<ast::Expr>();
    integerIdentityResult->expression->right->kind = ast::Expr::Kind::Integer;
    integerIdentityResult->expression->right->value = "0";
    integerIdentityProgram.statements.push_back(std::move(integerIdentityResult));
    auto integerIdentitySemantics = semanticAnalyzer.analyze(integerIdentityProgram);
    assert(integerIdentitySemantics.ok());
    auto integerIdentityTHIR = thir::Lowering::run(
        integerIdentityProgram, integerIdentitySemantics.model);
    assert(integerIdentityTHIR.ok());
    auto integerIdentityOptimization = thir::Optimizer::run(integerIdentityTHIR.module);
    assert(integerIdentityOptimization.ok());
    assert(integerIdentityOptimization.statistics.identityRewrites == 1);
    assert(integerIdentityOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        integerIdentityProgram, integerIdentityTHIR.module).empty());
    assert(integerIdentityProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Identifier);
    assert(integerIdentityProgram.statements[1]->expression->value == "identityInput");

    ast::Program booleanIdentityProgram;
    auto booleanIdentitySource = std::make_unique<ast::Stmt>();
    booleanIdentitySource->kind = ast::Stmt::Kind::Variable;
    booleanIdentitySource->bindingKind = ast::Stmt::BindingKind::Var;
    booleanIdentitySource->name = "identityCondition";
    booleanIdentitySource->expression = std::make_unique<ast::Expr>();
    booleanIdentitySource->expression->kind = ast::Expr::Kind::Boolean;
    booleanIdentitySource->expression->value = "false";
    booleanIdentityProgram.statements.push_back(std::move(booleanIdentitySource));
    auto booleanIdentityResult = std::make_unique<ast::Stmt>();
    booleanIdentityResult->kind = ast::Stmt::Kind::Variable;
    booleanIdentityResult->name = "booleanResult";
    booleanIdentityResult->expression = std::make_unique<ast::Expr>();
    booleanIdentityResult->expression->kind = ast::Expr::Kind::Binary;
    booleanIdentityResult->expression->value = "||";
    booleanIdentityResult->expression->left = std::make_unique<ast::Expr>();
    booleanIdentityResult->expression->left->kind = ast::Expr::Kind::Identifier;
    booleanIdentityResult->expression->left->value = "identityCondition";
    booleanIdentityResult->expression->right = std::make_unique<ast::Expr>();
    booleanIdentityResult->expression->right->kind = ast::Expr::Kind::Boolean;
    booleanIdentityResult->expression->right->value = "false";
    booleanIdentityProgram.statements.push_back(std::move(booleanIdentityResult));
    auto booleanIdentitySemantics = semanticAnalyzer.analyze(booleanIdentityProgram);
    assert(booleanIdentitySemantics.ok());
    auto booleanIdentityTHIR = thir::Lowering::run(
        booleanIdentityProgram, booleanIdentitySemantics.model);
    assert(booleanIdentityTHIR.ok());
    auto booleanIdentityOptimization = thir::Optimizer::run(booleanIdentityTHIR.module);
    assert(booleanIdentityOptimization.ok());
    assert(booleanIdentityOptimization.statistics.identityRewrites == 1);
    assert(thir::Optimizer::applyToAST(
        booleanIdentityProgram, booleanIdentityTHIR.module).empty());
    assert(booleanIdentityProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Identifier);
    assert(booleanIdentityProgram.statements[1]->expression->value == "identityCondition");


    ast::Program booleanNegationProgram;
    auto booleanNegationResult = std::make_unique<ast::Stmt>();
    booleanNegationResult->kind = ast::Stmt::Kind::Variable;
    booleanNegationResult->name = "negated";
    booleanNegationResult->expression = std::make_unique<ast::Expr>();
    booleanNegationResult->expression->kind = ast::Expr::Kind::Unary;
    booleanNegationResult->expression->value = "!";
    booleanNegationResult->expression->left = std::make_unique<ast::Expr>();
    booleanNegationResult->expression->left->kind = ast::Expr::Kind::Boolean;
    booleanNegationResult->expression->left->value = "true";
    booleanNegationProgram.statements.push_back(std::move(booleanNegationResult));
    auto booleanNegationSemantics = semanticAnalyzer.analyze(booleanNegationProgram);
    assert(booleanNegationSemantics.ok());
    auto booleanNegationTHIR = thir::Lowering::run(
        booleanNegationProgram, booleanNegationSemantics.model);
    assert(booleanNegationTHIR.ok());
    auto booleanNegationOptimization = thir::Optimizer::run(booleanNegationTHIR.module);
    assert(booleanNegationOptimization.ok());
    assert(booleanNegationOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        booleanNegationProgram, booleanNegationTHIR.module).empty());
    // The semantic model resolves this operator through a symbol. THIR must
    // preserve that overload rather than replacing it with built-in negation.
    assert(booleanNegationProgram.statements.front()->expression->kind ==
           ast::Expr::Kind::Unary);
    assert(booleanNegationProgram.statements.front()->expression->value == "!");



    ast::Program doubleBooleanNegationProgram;
    auto doubleNegationSource = std::make_unique<ast::Stmt>();
    doubleNegationSource->kind = ast::Stmt::Kind::Variable;
    doubleNegationSource->bindingKind = ast::Stmt::BindingKind::Var;
    doubleNegationSource->name = "doubleNegationInput";
    doubleNegationSource->expression = std::make_unique<ast::Expr>();
    doubleNegationSource->expression->kind = ast::Expr::Kind::Boolean;
    doubleNegationSource->expression->value = "true";
    doubleBooleanNegationProgram.statements.push_back(std::move(doubleNegationSource));
    auto doubleNegationResult = std::make_unique<ast::Stmt>();
    doubleNegationResult->kind = ast::Stmt::Kind::Variable;
    doubleNegationResult->name = "doubleNegationResult";
    doubleNegationResult->expression = std::make_unique<ast::Expr>();
    doubleNegationResult->expression->kind = ast::Expr::Kind::Unary;
    doubleNegationResult->expression->value = "!";
    doubleNegationResult->expression->left = std::make_unique<ast::Expr>();
    doubleNegationResult->expression->left->kind = ast::Expr::Kind::Unary;
    doubleNegationResult->expression->left->value = "!";
    doubleNegationResult->expression->left->left = std::make_unique<ast::Expr>();
    doubleNegationResult->expression->left->left->kind = ast::Expr::Kind::Identifier;
    doubleNegationResult->expression->left->left->value = "doubleNegationInput";
    doubleBooleanNegationProgram.statements.push_back(std::move(doubleNegationResult));
    auto doubleNegationSemantics = semanticAnalyzer.analyze(
        doubleBooleanNegationProgram);
    assert(doubleNegationSemantics.ok());
    auto doubleNegationTHIR = thir::Lowering::run(
        doubleBooleanNegationProgram, doubleNegationSemantics.model);
    assert(doubleNegationTHIR.ok());
    auto doubleNegationOptimization = thir::Optimizer::run(
        doubleNegationTHIR.module);
    assert(doubleNegationOptimization.ok());
    assert(doubleNegationOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        doubleBooleanNegationProgram, doubleNegationTHIR.module).empty());
    // Resolved operator symbols are preserved; the double-negation rewrite is
    // reserved for nodes proven to use the built-in boolean operator.
    assert(doubleBooleanNegationProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Unary);
    assert(doubleBooleanNegationProgram.statements[1]->expression->left->kind ==
           ast::Expr::Kind::Unary);


    ast::Program shortCircuitProgram;
    auto shortCircuitFlag = std::make_unique<ast::Stmt>();
    shortCircuitFlag->kind = ast::Stmt::Kind::Variable;
    shortCircuitFlag->bindingKind = ast::Stmt::BindingKind::Var;
    shortCircuitFlag->name = "shortCircuitFlag";
    shortCircuitFlag->expression = std::make_unique<ast::Expr>();
    shortCircuitFlag->expression->kind = ast::Expr::Kind::Boolean;
    shortCircuitFlag->expression->value = "true";
    shortCircuitProgram.statements.push_back(std::move(shortCircuitFlag));
    auto shortCircuitResult = std::make_unique<ast::Stmt>();
    shortCircuitResult->kind = ast::Stmt::Kind::Variable;
    shortCircuitResult->name = "shortCircuitResult";
    shortCircuitResult->expression = std::make_unique<ast::Expr>();
    shortCircuitResult->expression->kind = ast::Expr::Kind::Binary;
    shortCircuitResult->expression->value = "&&";
    shortCircuitResult->expression->left = std::make_unique<ast::Expr>();
    shortCircuitResult->expression->left->kind = ast::Expr::Kind::Boolean;
    shortCircuitResult->expression->left->value = "false";
    shortCircuitResult->expression->right = std::make_unique<ast::Expr>();
    shortCircuitResult->expression->right->kind = ast::Expr::Kind::Identifier;
    shortCircuitResult->expression->right->value = "shortCircuitFlag";
    shortCircuitProgram.statements.push_back(std::move(shortCircuitResult));
    auto shortCircuitSemantics = semanticAnalyzer.analyze(shortCircuitProgram);
    assert(shortCircuitSemantics.ok());
    auto shortCircuitTHIR = thir::Lowering::run(
        shortCircuitProgram, shortCircuitSemantics.model);
    assert(shortCircuitTHIR.ok());
    auto shortCircuitOptimization = thir::Optimizer::run(shortCircuitTHIR.module);
    assert(shortCircuitOptimization.ok());
    assert(shortCircuitOptimization.statistics.binaryExpressionsFolded == 1);
    assert(shortCircuitOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        shortCircuitProgram, shortCircuitTHIR.module).empty());
    assert(shortCircuitProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Boolean);
    assert(shortCircuitProgram.statements[1]->expression->value == "false");

    ast::Program unaryPlusProgram;
    auto unaryPlusInput = std::make_unique<ast::Stmt>();
    unaryPlusInput->kind = ast::Stmt::Kind::Variable;
    unaryPlusInput->bindingKind = ast::Stmt::BindingKind::Var;
    unaryPlusInput->name = "unaryPlusInput";
    unaryPlusInput->expression = std::make_unique<ast::Expr>();
    unaryPlusInput->expression->kind = ast::Expr::Kind::Integer;
    unaryPlusInput->expression->value = "9";
    unaryPlusProgram.statements.push_back(std::move(unaryPlusInput));
    auto unaryPlusResult = std::make_unique<ast::Stmt>();
    unaryPlusResult->kind = ast::Stmt::Kind::Variable;
    unaryPlusResult->name = "unaryPlusResult";
    unaryPlusResult->expression = std::make_unique<ast::Expr>();
    unaryPlusResult->expression->kind = ast::Expr::Kind::Unary;
    unaryPlusResult->expression->value = "+";
    unaryPlusResult->expression->left = std::make_unique<ast::Expr>();
    unaryPlusResult->expression->left->kind = ast::Expr::Kind::Identifier;
    unaryPlusResult->expression->left->value = "unaryPlusInput";
    unaryPlusProgram.statements.push_back(std::move(unaryPlusResult));
    auto unaryPlusSemantics = semanticAnalyzer.analyze(unaryPlusProgram);
    assert(unaryPlusSemantics.ok());
    auto unaryPlusTHIR = thir::Lowering::run(
        unaryPlusProgram, unaryPlusSemantics.model);
    assert(unaryPlusTHIR.ok());
    auto unaryPlusOptimization = thir::Optimizer::run(unaryPlusTHIR.module);
    assert(unaryPlusOptimization.ok());
    assert(unaryPlusOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        unaryPlusProgram, unaryPlusTHIR.module).empty());
    // Keep a resolved unary operator intact; identity elimination only applies
    // when THIR proves the built-in numeric operator is selected.
    assert(unaryPlusProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Unary);
    assert(unaryPlusProgram.statements[1]->expression->value == "+");


    ast::Program constantDoubleNegationProgram;
    auto constantDoubleNegation = std::make_unique<ast::Stmt>();
    constantDoubleNegation->kind = ast::Stmt::Kind::Variable;
    constantDoubleNegation->name = "constantDoubleNegation";
    constantDoubleNegation->expression = std::make_unique<ast::Expr>();
    constantDoubleNegation->expression->kind = ast::Expr::Kind::Unary;
    constantDoubleNegation->expression->value = "!";
    constantDoubleNegation->expression->left = std::make_unique<ast::Expr>();
    constantDoubleNegation->expression->left->kind = ast::Expr::Kind::Unary;
    constantDoubleNegation->expression->left->value = "!";
    constantDoubleNegation->expression->left->left = std::make_unique<ast::Expr>();
    constantDoubleNegation->expression->left->left->kind = ast::Expr::Kind::Boolean;
    constantDoubleNegation->expression->left->left->value = "true";
    constantDoubleNegationProgram.statements.push_back(
        std::move(constantDoubleNegation));
    auto constantDoubleNegationSemantics = semanticAnalyzer.analyze(
        constantDoubleNegationProgram);
    assert(constantDoubleNegationSemantics.ok());
    auto constantDoubleNegationTHIR = thir::Lowering::run(
        constantDoubleNegationProgram, constantDoubleNegationSemantics.model);
    assert(constantDoubleNegationTHIR.ok());
    auto constantDoubleNegationOptimization = thir::Optimizer::run(
        constantDoubleNegationTHIR.module);
    assert(constantDoubleNegationOptimization.ok());
    assert(constantDoubleNegationOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        constantDoubleNegationProgram, constantDoubleNegationTHIR.module).empty());
    // The resolved operator overload is not rewritten even though its
    // operand is constant; overload dispatch remains semantically observable.
    assert(constantDoubleNegationProgram.statements.front()->expression->kind ==
           ast::Expr::Kind::Unary);
    assert(constantDoubleNegationProgram.statements.front()->expression->value == "!");


    ast::Program booleanComparisonProgram;
    auto booleanComparisonInput = std::make_unique<ast::Stmt>();
    booleanComparisonInput->kind = ast::Stmt::Kind::Variable;
    booleanComparisonInput->bindingKind = ast::Stmt::BindingKind::Var;
    booleanComparisonInput->name = "booleanComparisonInput";
    booleanComparisonInput->expression = std::make_unique<ast::Expr>();
    booleanComparisonInput->expression->kind = ast::Expr::Kind::Boolean;
    booleanComparisonInput->expression->value = "true";
    booleanComparisonProgram.statements.push_back(std::move(booleanComparisonInput));
    auto booleanComparisonResult = std::make_unique<ast::Stmt>();
    booleanComparisonResult->kind = ast::Stmt::Kind::Variable;
    booleanComparisonResult->name = "booleanComparisonResult";
    booleanComparisonResult->expression = std::make_unique<ast::Expr>();
    booleanComparisonResult->expression->kind = ast::Expr::Kind::Binary;
    booleanComparisonResult->expression->value = "==";
    booleanComparisonResult->expression->left = std::make_unique<ast::Expr>();
    booleanComparisonResult->expression->left->kind = ast::Expr::Kind::Identifier;
    booleanComparisonResult->expression->left->value = "booleanComparisonInput";
    booleanComparisonResult->expression->right = std::make_unique<ast::Expr>();
    booleanComparisonResult->expression->right->kind = ast::Expr::Kind::Boolean;
    booleanComparisonResult->expression->right->value = "true";
    booleanComparisonProgram.statements.push_back(std::move(booleanComparisonResult));
    auto booleanComparisonSemantics = semanticAnalyzer.analyze(
        booleanComparisonProgram);
    assert(booleanComparisonSemantics.ok());
    auto booleanComparisonTHIR = thir::Lowering::run(
        booleanComparisonProgram, booleanComparisonSemantics.model);
    assert(booleanComparisonTHIR.ok());
    auto booleanComparisonOptimization = thir::Optimizer::run(
        booleanComparisonTHIR.module);
    assert(booleanComparisonOptimization.ok());
    assert(booleanComparisonOptimization.statistics.identityRewrites == 1);
    assert(booleanComparisonOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        booleanComparisonProgram, booleanComparisonTHIR.module).empty());
    assert(booleanComparisonProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Identifier);
    assert(booleanComparisonProgram.statements[1]->expression->value ==
           "booleanComparisonInput");


    ast::Program booleanNegatedComparisonProgram;
    auto booleanNegatedInput = std::make_unique<ast::Stmt>();
    booleanNegatedInput->kind = ast::Stmt::Kind::Variable;
    booleanNegatedInput->bindingKind = ast::Stmt::BindingKind::Var;
    booleanNegatedInput->name = "booleanNegatedInput";
    booleanNegatedInput->expression = std::make_unique<ast::Expr>();
    booleanNegatedInput->expression->kind = ast::Expr::Kind::Boolean;
    booleanNegatedInput->expression->value = "true";
    booleanNegatedComparisonProgram.statements.push_back(std::move(booleanNegatedInput));
    auto booleanNegatedResult = std::make_unique<ast::Stmt>();
    booleanNegatedResult->kind = ast::Stmt::Kind::Variable;
    booleanNegatedResult->name = "booleanNegatedResult";
    booleanNegatedResult->expression = std::make_unique<ast::Expr>();
    booleanNegatedResult->expression->kind = ast::Expr::Kind::Binary;
    booleanNegatedResult->expression->value = "==";
    booleanNegatedResult->expression->left = std::make_unique<ast::Expr>();
    booleanNegatedResult->expression->left->kind = ast::Expr::Kind::Identifier;
    booleanNegatedResult->expression->left->value = "booleanNegatedInput";
    booleanNegatedResult->expression->right = std::make_unique<ast::Expr>();
    booleanNegatedResult->expression->right->kind = ast::Expr::Kind::Boolean;
    booleanNegatedResult->expression->right->value = "false";
    booleanNegatedComparisonProgram.statements.push_back(std::move(booleanNegatedResult));
    auto booleanNegatedSemantics = semanticAnalyzer.analyze(
        booleanNegatedComparisonProgram);
    assert(booleanNegatedSemantics.ok());
    auto booleanNegatedTHIR = thir::Lowering::run(
        booleanNegatedComparisonProgram, booleanNegatedSemantics.model);
    assert(booleanNegatedTHIR.ok());
    auto booleanNegatedOptimization = thir::Optimizer::run(
        booleanNegatedTHIR.module);
    assert(booleanNegatedOptimization.ok());
    assert(booleanNegatedOptimization.statistics.identityRewrites == 1);
    assert(booleanNegatedOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        booleanNegatedComparisonProgram, booleanNegatedTHIR.module).empty());
    assert(booleanNegatedComparisonProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Unary);
    assert(booleanNegatedComparisonProgram.statements[1]->expression->value == "!");
    assert(booleanNegatedComparisonProgram.statements[1]->expression->left->kind ==
           ast::Expr::Kind::Identifier);
    assert(booleanNegatedComparisonProgram.statements[1]->expression->left->value ==
           "booleanNegatedInput");

    ast::Program floatingFoldProgram;
    auto floatingFoldResult = std::make_unique<ast::Stmt>();
    floatingFoldResult->kind = ast::Stmt::Kind::Variable;
    floatingFoldResult->name = "floatingResult";
    floatingFoldResult->expression = std::make_unique<ast::Expr>();
    floatingFoldResult->expression->kind = ast::Expr::Kind::Binary;
    floatingFoldResult->expression->value = "+";
    floatingFoldResult->expression->left = std::make_unique<ast::Expr>();
    floatingFoldResult->expression->left->kind = ast::Expr::Kind::Float;
    floatingFoldResult->expression->left->value = "1.5";
    floatingFoldResult->expression->right = std::make_unique<ast::Expr>();
    floatingFoldResult->expression->right->kind = ast::Expr::Kind::Float;
    floatingFoldResult->expression->right->value = "2.25";
    floatingFoldProgram.statements.push_back(std::move(floatingFoldResult));
    auto floatingFoldSemantics = semanticAnalyzer.analyze(floatingFoldProgram);
    assert(floatingFoldSemantics.ok());
    auto floatingFoldTHIR = thir::Lowering::run(
        floatingFoldProgram, floatingFoldSemantics.model);
    assert(floatingFoldTHIR.ok());
    auto floatingFoldOptimization = thir::Optimizer::run(floatingFoldTHIR.module);
    assert(floatingFoldOptimization.ok());
    assert(floatingFoldOptimization.statistics.floatingConstantsDiscovered == 2);
    assert(floatingFoldOptimization.statistics.floatingExpressionsFolded == 1);
    assert(floatingFoldOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        floatingFoldProgram, floatingFoldTHIR.module).empty());
    assert(floatingFoldProgram.statements.front()->expression->kind ==
           ast::Expr::Kind::Float);
    assert(floatingFoldProgram.statements.front()->expression->value == "3.75");

    ast::Program floatingDivideByZeroProgram;
    auto floatingDivideByZero = std::make_unique<ast::Stmt>();
    floatingDivideByZero->kind = ast::Stmt::Kind::Variable;
    floatingDivideByZero->name = "notFolded";
    floatingDivideByZero->expression = std::make_unique<ast::Expr>();
    floatingDivideByZero->expression->kind = ast::Expr::Kind::Binary;
    floatingDivideByZero->expression->value = "/";
    floatingDivideByZero->expression->left = std::make_unique<ast::Expr>();
    floatingDivideByZero->expression->left->kind = ast::Expr::Kind::Float;
    floatingDivideByZero->expression->left->value = "1.0";
    floatingDivideByZero->expression->right = std::make_unique<ast::Expr>();
    floatingDivideByZero->expression->right->kind = ast::Expr::Kind::Float;
    floatingDivideByZero->expression->right->value = "0.0";
    floatingDivideByZeroProgram.statements.push_back(std::move(floatingDivideByZero));
    auto floatingDivideByZeroSemantics = semanticAnalyzer.analyze(
        floatingDivideByZeroProgram);
    assert(floatingDivideByZeroSemantics.ok());
    auto floatingDivideByZeroTHIR = thir::Lowering::run(
        floatingDivideByZeroProgram, floatingDivideByZeroSemantics.model);
    assert(floatingDivideByZeroTHIR.ok());
    auto floatingDivideByZeroOptimization = thir::Optimizer::run(
        floatingDivideByZeroTHIR.module);
    assert(floatingDivideByZeroOptimization.ok());
    assert(floatingDivideByZeroOptimization.statistics.floatingExpressionsFolded == 0);
    assert(thir::Optimizer::applyToAST(
        floatingDivideByZeroProgram, floatingDivideByZeroTHIR.module).empty());
    assert(floatingDivideByZeroProgram.statements.front()->expression->kind ==
           ast::Expr::Kind::Binary);


    ast::Program floatingIdentityProgram;
    auto floatingIdentitySource = std::make_unique<ast::Stmt>();
    floatingIdentitySource->kind = ast::Stmt::Kind::Variable;
    floatingIdentitySource->bindingKind = ast::Stmt::BindingKind::Var;
    floatingIdentitySource->name = "floatingInput";
    floatingIdentitySource->expression = std::make_unique<ast::Expr>();
    floatingIdentitySource->expression->kind = ast::Expr::Kind::Float;
    floatingIdentitySource->expression->value = "2.5";
    floatingIdentityProgram.statements.push_back(std::move(floatingIdentitySource));
    auto floatingIdentityResult = std::make_unique<ast::Stmt>();
    floatingIdentityResult->kind = ast::Stmt::Kind::Variable;
    floatingIdentityResult->name = "floatingIdentityResult";
    floatingIdentityResult->expression = std::make_unique<ast::Expr>();
    floatingIdentityResult->expression->kind = ast::Expr::Kind::Binary;
    floatingIdentityResult->expression->value = "*";
    floatingIdentityResult->expression->left = std::make_unique<ast::Expr>();
    floatingIdentityResult->expression->left->kind = ast::Expr::Kind::Identifier;
    floatingIdentityResult->expression->left->value = "floatingInput";
    floatingIdentityResult->expression->right = std::make_unique<ast::Expr>();
    floatingIdentityResult->expression->right->kind = ast::Expr::Kind::Float;
    floatingIdentityResult->expression->right->value = "1.0";
    floatingIdentityProgram.statements.push_back(std::move(floatingIdentityResult));
    auto floatingIdentitySemantics = semanticAnalyzer.analyze(floatingIdentityProgram);
    assert(floatingIdentitySemantics.ok());
    auto floatingIdentityTHIR = thir::Lowering::run(
        floatingIdentityProgram, floatingIdentitySemantics.model);
    assert(floatingIdentityTHIR.ok());
    auto floatingIdentityOptimization = thir::Optimizer::run(
        floatingIdentityTHIR.module);
    assert(floatingIdentityOptimization.ok());
    assert(floatingIdentityOptimization.statistics.identityRewrites == 1);
    assert(floatingIdentityOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        floatingIdentityProgram, floatingIdentityTHIR.module).empty());
    assert(floatingIdentityProgram.statements[1]->expression->kind ==
           ast::Expr::Kind::Identifier);
    assert(floatingIdentityProgram.statements[1]->expression->value ==
           "floatingInput");


    ast::Program constantLoopProgram;
    auto constantLoop = std::make_unique<ast::Stmt>();
    constantLoop->kind = ast::Stmt::Kind::While;
    constantLoop->condition = std::make_unique<ast::Expr>();
    constantLoop->condition->kind = ast::Expr::Kind::Boolean;
    constantLoop->condition->value = "false";
    auto unreachableLoopBinding = std::make_unique<ast::Stmt>();
    unreachableLoopBinding->kind = ast::Stmt::Kind::Variable;
    unreachableLoopBinding->name = "unreachableLoopValue";
    unreachableLoopBinding->expression = std::make_unique<ast::Expr>();
    unreachableLoopBinding->expression->kind = ast::Expr::Kind::Integer;
    unreachableLoopBinding->expression->value = "1";
    constantLoop->body.push_back(std::move(unreachableLoopBinding));
    constantLoopProgram.statements.push_back(std::move(constantLoop));
    auto constantLoopSemantics = semanticAnalyzer.analyze(constantLoopProgram);
    assert(constantLoopSemantics.ok());
    auto constantLoopTHIR = thir::Lowering::run(
        constantLoopProgram, constantLoopSemantics.model);
    assert(constantLoopTHIR.ok());
    auto constantLoopOptimization = thir::Optimizer::run(constantLoopTHIR.module);
    assert(constantLoopOptimization.ok());
    assert(constantLoopOptimization.statistics.constantLoopsEliminated == 1);
    assert(constantLoopOptimization.statistics.passesExecuted == 25);
    assert(thir::Optimizer::applyToAST(
        constantLoopProgram, constantLoopTHIR.module).empty());
    assert(constantLoopProgram.statements.front()->kind == ast::Stmt::Kind::Block);
    assert(constantLoopProgram.statements.front()->body.empty());
    assert(!constantLoopProgram.statements.front()->condition);

    thir::Module genericTHIR;
    genericTHIR.root = 1;
    genericTHIR.source.root = 1;
    hir::Node genericRoot;
    genericRoot.id = 1;
    genericRoot.kind = hir::NodeKind::Program;
    genericRoot.children = {2, 3, 4};
    hir::Node genericFunctionNode;
    genericFunctionNode.id = 2;
    genericFunctionNode.kind = hir::NodeKind::Function;
    genericFunctionNode.name = "identity";
    genericFunctionNode.genericParameters.push_back({"T", {}});
    hir::Node genericCallOne;
    genericCallOne.id = 3;
    genericCallOne.kind = hir::NodeKind::Call;
    hir::Node genericCallTwo;
    genericCallTwo.id = 4;
    genericCallTwo.kind = hir::NodeKind::Call;
    genericTHIR.source.nodes = {
        genericRoot, genericFunctionNode, genericCallOne, genericCallTwo
    };
    thir::TypedNode typedRoot{1};
    thir::TypedNode typedGenericFunction{2};
    typedGenericFunction.hasSymbol = true;
    typedGenericFunction.symbol = 42;
    thir::TypedNode typedGenericCallOne{3};
    typedGenericCallOne.hasSymbol = true;
    typedGenericCallOne.symbol = 42;
    typedGenericCallOne.genericTypeArguments.push_back({"T", "Int"});
    thir::TypedNode typedGenericCallTwo{4};
    typedGenericCallTwo.hasSymbol = true;
    typedGenericCallTwo.symbol = 42;
    typedGenericCallTwo.genericTypeArguments.push_back({"T", "Int"});
    genericTHIR.nodes = {
        typedRoot, typedGenericFunction, typedGenericCallOne, typedGenericCallTwo
    };
    const auto genericPlan = thir::Monomorphizer::collect(genericTHIR);
    assert(genericPlan.ok());
    assert(genericPlan.callSites.size() == 2);
    assert(genericPlan.uniqueSpecializations == 1);
    assert(genericPlan.callSites.front().genericFunction == 42);
    assert(genericPlan.callSites.front().typeArguments.front().second == "Int");

    auto invalidGenericTHIR = genericTHIR;
    invalidGenericTHIR.nodes[2].genericTypeArguments.front().second = "unknown";
    assert(!thir::Monomorphizer::collect(invalidGenericTHIR).ok());

    driver::PassManager manager;
    manager.add(&hir::Lowering::run);
    assert(manager.run().state == pipeline::StageState::Scaffolded);

    const driver::OptimizationBudgets optimizerBudgets{{0, 1, 1, 0, 0, 0, 0}};
    const auto hirOnly = driver::optimizationStageBit(driver::OptimizationStage::HIR);
    const auto hirOrThir = hirOnly |
        driver::optimizationStageBit(driver::OptimizationStage::THIR);
    const std::vector<driver::OptimizationPass> registeredPasses{
        {"hir-constant-fold", driver::OptimizationStage::HIR, hirOrThir,
         static_cast<driver::PassManager::Pass>(&hir::Lowering::run)},
        {"hir-target-specific", driver::OptimizationStage::HIR, hirOnly,
         static_cast<driver::PassManager::Pass>(&hir::Lowering::run)},
        {"hir-scalar-rewrite", driver::OptimizationStage::HIR, hirOrThir,
         static_cast<driver::PassManager::Pass>(&hir::Lowering::run)}
    };
    const auto scheduled = driver::OptimizationPassManager::plan(
        registeredPasses, optimizerBudgets);
    assert(scheduled.ok());
    assert(scheduled.targetBudget == 2);
    assert(scheduled.revisedBudget == 3);
    assert(scheduled.carriedPasses == 1);
    assert(scheduled.overflowPasses == 1);
    assert(scheduled.stages[static_cast<std::size_t>(
        driver::OptimizationStage::HIR)].size() == 2);
    assert(scheduled.stages[static_cast<std::size_t>(
        driver::OptimizationStage::THIR)].size() == 1);
    std::size_t retainedPasses = 0;
    for (const auto& stage : scheduled.stages) retainedPasses += stage.size();
    assert(retainedPasses == registeredPasses.size());
    assert(scheduled.stages[static_cast<std::size_t>(
        driver::OptimizationStage::THIR)].front().carriedForward);
    assert(scheduled.stages[static_cast<std::size_t>(
        driver::OptimizationStage::HIR)].back().exceedsAggregateBudget);

    auto incompatiblePasses = registeredPasses;
    incompatiblePasses.front().compatibleStages =
        driver::optimizationStageBit(driver::OptimizationStage::THIR);
    const auto invalidSchedule = driver::OptimizationPassManager::plan(
        incompatiblePasses, optimizerBudgets);
    assert(!invalidSchedule.ok());

    const auto execution = driver::OptimizationPassManager::run(scheduled);
    assert(execution.state == pipeline::StageState::Scaffolded);
    auto corruptedSchedule = scheduled;
    corruptedSchedule.stages[static_cast<std::size_t>(
        driver::OptimizationStage::THIR)].front().assignedStage =
            driver::OptimizationStage::HIR;
    assert(driver::OptimizationPassManager::run(corruptedSchedule).state ==
           pipeline::StageState::Failed);

    auto duplicatePasses = registeredPasses;
    duplicatePasses.back().name = duplicatePasses.front().name;
    assert(!driver::OptimizationPassManager::plan(
        duplicatePasses, optimizerBudgets).ok());

    std::vector<int> optimizationExecutionOrder;
    const std::vector<driver::OptimizationPass> executablePasses{
        {"captured-hir-a", driver::OptimizationStage::HIR, hirOrThir, [&]() {
            optimizationExecutionOrder.push_back(1);
            pipeline::StageResult result;
            result.state = pipeline::StageState::Implemented;
            return result;
        }},
        {"captured-hir-b", driver::OptimizationStage::HIR, hirOnly, [&]() {
            optimizationExecutionOrder.push_back(2);
            pipeline::StageResult result;
            result.state = pipeline::StageState::Implemented;
            return result;
        }},
        {"captured-thir-carry", driver::OptimizationStage::HIR, hirOrThir, [&]() {
            optimizationExecutionOrder.push_back(3);
            pipeline::StageResult result;
            result.state = pipeline::StageState::Implemented;
            return result;
        }}
    };
    const auto executableSchedule = driver::OptimizationPassManager::plan(
        executablePasses, optimizerBudgets);
    assert(executableSchedule.ok());
    assert(driver::OptimizationPassManager::run(executableSchedule).ready());
    assert((optimizationExecutionOrder == std::vector<int>{1, 2, 3}));
}
