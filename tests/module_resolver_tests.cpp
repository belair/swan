#include "argonc/frontend/ModuleResolver.hpp"

#include <cassert>
#include <string>

using namespace argonc;

static ast::Program programWithImports(
    std::initializer_list<std::string> imports
) {
    ast::Program program;
    for (const std::string& name : imports) {
        auto statement = std::make_unique<ast::Stmt>();
        statement->kind = ast::Stmt::Kind::Import;
        statement->name = name;
        statement->location.line = 1;
        statement->location.column = 1;
        program.statements.push_back(std::move(statement));
    }
    return program;
}

int main() {
    frontend::SourceManager sources;
    const auto appSource = sources.addSource("app.argon", "");
    const auto mathSource = sources.addSource("math.argon", "");
    const auto vectorSource = sources.addSource("math/vector.argon", "");

    frontend::ModuleResolver resolver(sources);
    const auto vector = resolver.addModule(
        "math\\vector.argon", vectorSource, ast::Program{}
    );
    const auto mathProgram = programWithImports({"math/vector"});
    const auto math = resolver.addModule("math.argon", mathSource, mathProgram);
    const auto appProgram = programWithImports({"math.argon"});
    const auto app = resolver.addModule("app", appSource, appProgram);

    assert(vector != 0 && math != 0 && app != 0);
    assert(resolver.moduleCount() == 3);
    assert(resolver.findModule("./math") != nullptr);
    assert(resolver.findModule("math.argon")->id == math);
    assert(resolver.getModule(0) == nullptr);
    assert(resolver.getModule(999) == nullptr);
    assert(resolver.addModule("app", appSource, ast::Program{}) == 0);

    const auto resolved = resolver.resolve("app.argon");
    assert(resolved.ok);
    assert(resolved.diagnostics.empty());
    assert(resolved.dependencyOrder.size() == 3);
    assert(resolved.dependencyOrder[0] == vector);
    assert(resolved.dependencyOrder[1] == math);
    assert(resolved.dependencyOrder[2] == app);

    frontend::ModuleResolver missingResolver(sources);
    const auto missingProgram = programWithImports({"does/not/exist"});
    missingResolver.addModule("app", appSource, missingProgram);
    const auto missing = missingResolver.resolve("app");
    assert(!missing.ok);
    assert(missing.dependencyOrder.empty());
    assert(missing.diagnostics.size() == 1);
    assert(missing.diagnostics[0].find("cannot resolve") != std::string::npos);

    frontend::ModuleResolver cycleResolver(sources);
    const auto aProgram = programWithImports({"b"});
    const auto bProgram = programWithImports({"a"});
    cycleResolver.addModule("a", appSource, aProgram);
    cycleResolver.addModule("b", mathSource, bProgram);
    const auto cycle = cycleResolver.resolve("a");
    assert(!cycle.ok);
    assert(cycle.dependencyOrder.empty());
    assert(cycle.diagnostics.size() == 1);
    assert(cycle.diagnostics[0].find("a -> b -> a") != std::string::npos);

    frontend::ModuleResolver duplicateImportResolver(sources);
    const auto duplicateProgram = programWithImports({"math", "math.argon"});
    duplicateImportResolver.addModule("app", appSource, duplicateProgram);
    duplicateImportResolver.addModule("math", mathSource, ast::Program{});
    const auto duplicate = duplicateImportResolver.resolve("app");
    assert(!duplicate.ok);
    assert(duplicate.diagnostics.size() == 1);

    assert(frontend::ModuleResolver::run().state ==
           pipeline::StageState::Implemented);
}
