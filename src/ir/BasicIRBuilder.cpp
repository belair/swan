#include "basicc/ir/BasicIR.hpp"

#include <cstdlib>
#include <utility>

namespace basicc::ir {

struct BasicIRBuilder::FunctionContext {
    Function* function{nullptr};
    BlockId insertionBlock{InvalidBlock};
    std::unordered_map<SymbolId, ValueId> addresses;
    std::unordered_map<std::string, SymbolId> localNames;
    Type returnType{Type::voidType()};
    BlockId returnBlock{InvalidBlock};
};

BasicIRBuilder::BasicIRBuilder(LoweringOptions options)
    : options_(std::move(options)) {
}

void BasicIRBuilder::report(std::string message, SourceLocation location) {
    diagnostics_.push_back({std::move(message), location});
}

Type BasicIRBuilder::typeFromName(const std::string& name) const {
    if (name == "Void" || name == "void") {
        return Type::voidType();
    }
    if (name == "Bool" || name == "bool") {
        return Type::boolean();
    }
    if (name == "Int" || name == "int" || name == "i32") {
        return Type::integer(32, true);
    }
    if (name == "UInt" || name == "uint" || name == "u32") {
        return Type::integer(32, false);
    }
    if (name == "Int64" || name == "i64") {
        return Type::integer(64, true);
    }
    if (name == "Float" || name == "float" || name == "f32") {
        return Type::floating(32);
    }
    if (name == "Double" || name == "double" || name == "f64") {
        return Type::floating(64);
    }
    if (name == "String" || name == "string") {
        return Type::string();
    }
    return Type::unknown(name);
}

ValueId BasicIRBuilder::emit(
    Opcode opcode,
    Type type,
    std::vector<ValueId> operands,
    SourceLocation location,
    std::string text) {
    if (context_ == nullptr || currentBlock() == nullptr) {
        report("Cannot emit an instruction outside a function block", location);
        return InvalidValue;
    }

    if (currentBlock()->terminated()) {
        report("Cannot emit an instruction after a block terminator", location);
        return InvalidValue;
    }

    Instruction instruction;
    instruction.opcode = opcode;
    instruction.type = std::move(type);
    instruction.operands = std::move(operands);
    instruction.location = location;
    instruction.text = std::move(text);

    if (!instruction.type.isVoid()
        && opcode != Opcode::Store
        && opcode != Opcode::Branch
        && opcode != Opcode::ConditionalBranch
        && opcode != Opcode::Return
        && opcode != Opcode::Unreachable) {
        instruction.result = module_.nextValueId++;
    }

    const ValueId result = instruction.result;
    currentBlock()->instructions.push_back(std::move(instruction));
    return result;
}

ValueId BasicIRBuilder::emitInteger(std::int64_t value, SourceLocation location) {
    const ValueId result = emit(Opcode::ConstantInteger, Type::integer(64), {}, location);
    if (result != InvalidValue) {
        currentBlock()->instructions.back().integerValue = value;
    }
    return result;
}

ValueId BasicIRBuilder::emitFloat(double value, SourceLocation location) {
    const ValueId result = emit(Opcode::ConstantFloat, Type::floating(64), {}, location);
    if (result != InvalidValue) {
        currentBlock()->instructions.back().floatValue = value;
    }
    return result;
}

ValueId BasicIRBuilder::emitBoolean(bool value, SourceLocation location) {
    const ValueId result = emit(Opcode::ConstantBoolean, Type::boolean(), {}, location);
    if (result != InvalidValue) {
        currentBlock()->instructions.back().booleanValue = value;
    }
    return result;
}

ValueId BasicIRBuilder::emitString(std::string value, SourceLocation location) {
    const ValueId result = emit(Opcode::ConstantString, Type::string(), {}, location, std::move(value));
    return result;
}

BlockId BasicIRBuilder::createBlock(std::string name) {
    if (context_ == nullptr || context_->function == nullptr) {
        return InvalidBlock;
    }

    BasicBlock block;
    block.id = module_.nextBlockId++;
    block.name = std::move(name);
    context_->function->blocks.push_back(std::move(block));
    return context_->function->blocks.back().id;
}

BasicBlock* BasicIRBuilder::currentBlock() noexcept {
    if (context_ == nullptr || context_->function == nullptr) {
        return nullptr;
    }
    return context_->function->findBlock(context_->insertionBlock);
}

void BasicIRBuilder::setInsertionPoint(BlockId block) {
    if (context_ == nullptr || context_->function == nullptr) {
        return;
    }
    if (context_->function->findBlock(block) == nullptr) {
        report("Attempted to select a block that does not belong to the current function", {});
        return;
    }
    context_->insertionBlock = block;
}

void BasicIRBuilder::branch(BlockId destination, SourceLocation location) {
    emit(Opcode::Branch, Type::voidType(), {destination}, location);
}

void BasicIRBuilder::conditionalBranch(
    ValueId condition,
    BlockId thenBlock,
    BlockId elseBlock,
    SourceLocation location) {
    emit(
        Opcode::ConditionalBranch,
        Type::voidType(),
        {condition, thenBlock, elseBlock},
        location);
}

void BasicIRBuilder::emitReturn(ValueId value, SourceLocation location) {
    std::vector<ValueId> operands;
    if (value != InvalidValue) {
        operands.push_back(value);
    }
    emit(Opcode::Return, Type::voidType(), std::move(operands), location);
}

void BasicIRBuilder::ensureTerminated(SourceLocation location) {
    if (currentBlock() != nullptr && !currentBlock()->terminated()) {
        if (context_->returnType.isVoid()) {
            emitReturn(InvalidValue, location);
        } else {
            report("Control reaches the end of a non-void function", location);
            emit(Opcode::Unreachable, Type::voidType(), {}, location);
        }
    }
}

ValueId BasicIRBuilder::addressOfSymbol(SymbolId symbol, SourceLocation location) {
    if (context_ == nullptr) {
        return InvalidValue;
    }
    const auto found = context_->addresses.find(symbol);
    if (found != context_->addresses.end()) {
        return found->second;
    }
    report("No storage location exists for semantic symbol " + std::to_string(symbol), location);
    return InvalidValue;
}

ValueId BasicIRBuilder::loadSymbol(SymbolId symbol, SourceLocation location) {
    const ValueId address = addressOfSymbol(symbol, location);
    if (address == InvalidValue) {
        return InvalidValue;
    }

    const semantic::SymbolInfo* info = semantics_->find(symbol);
    const Type type = info == nullptr ? Type::unknown() : typeFromName(info->declaredType);
    return emit(Opcode::Load, type, {address}, location);
}

ValueId BasicIRBuilder::lowerCall(const ast::Expr& expression) {
    std::vector<ValueId> operands;
    for (const auto& argument : expression.arguments) {
        operands.push_back(lowerExpression(*argument));
    }

    std::string calleeName = "<indirect>";
    Type returnType = Type::unknown();

    if (expression.left != nullptr && expression.left->kind == ast::Expr::Kind::Identifier) {
        const auto resolved = semantics_->resolvedReferences.find(expression.left.get());
        if (resolved != semantics_->resolvedReferences.end()) {
            const auto* symbol = semantics_->find(resolved->second);
            if (symbol != nullptr) {
                calleeName = symbol->name;
                returnType = typeFromName(symbol->returnType);
            }
        } else {
            calleeName = expression.left->value;
        }
    } else if (expression.left != nullptr) {
        report("Only direct function calls are currently supported by Basic IR", expression.location);
    }

    return emit(Opcode::Call, returnType, std::move(operands), expression.location, "@" + calleeName);
}

ValueId BasicIRBuilder::lowerExpression(const ast::Expr& expression) {
    switch (expression.kind) {
        case ast::Expr::Kind::Integer: {
            char* end = nullptr;
            const long long value = std::strtoll(expression.value.c_str(), &end, 0);
            if (end == expression.value.c_str()) {
                report("Invalid integer literal '" + expression.value + "'", expression.location);
                return emitInteger(0, expression.location);
            }
            return emitInteger(value, expression.location);
        }
        case ast::Expr::Kind::Float: {
            char* end = nullptr;
            const double value = std::strtod(expression.value.c_str(), &end);
            if (end == expression.value.c_str()) {
                report("Invalid floating-point literal '" + expression.value + "'", expression.location);
                return emitFloat(0.0, expression.location);
            }
            return emitFloat(value, expression.location);
        }
        case ast::Expr::Kind::String:
            return emitString(expression.value, expression.location);
        case ast::Expr::Kind::Boolean:
            return emitBoolean(expression.value == "true", expression.location);
        case ast::Expr::Kind::Null:
            return emitInteger(0, expression.location);
        case ast::Expr::Kind::Identifier: {
            const auto found = semantics_->resolvedReferences.find(&expression);
            if (found == semantics_->resolvedReferences.end()) {
                report("Identifier has no resolved semantic symbol: " + expression.value, expression.location);
                return InvalidValue;
            }
            return loadSymbol(found->second, expression.location);
        }
        case ast::Expr::Kind::Group:
            return expression.left == nullptr ? InvalidValue : lowerExpression(*expression.left);
        case ast::Expr::Kind::Call:
            return lowerCall(expression);
        case ast::Expr::Kind::Unary: {
            if (expression.right == nullptr) {
                report("Malformed unary expression", expression.location);
                return InvalidValue;
            }
            const ValueId operand = lowerExpression(*expression.right);
            if (expression.value == "-") {
                return emit(Opcode::Negate, Type::integer(64), {operand}, expression.location);
            }
            return emit(Opcode::LogicalNot, Type::boolean(), {operand}, expression.location);
        }
        case ast::Expr::Kind::Assignment: {
            if (expression.left == nullptr || expression.right == nullptr) {
                report("Malformed assignment expression", expression.location);
                return InvalidValue;
            }
            if (expression.left->kind != ast::Expr::Kind::Identifier) {
                report("Only identifier assignment targets are currently supported", expression.location);
                return lowerExpression(*expression.right);
            }
            const auto found = semantics_->resolvedReferences.find(expression.left.get());
            if (found == semantics_->resolvedReferences.end()) {
                report("Assignment target has no resolved semantic symbol", expression.location);
                return InvalidValue;
            }
            const ValueId address = addressOfSymbol(found->second, expression.location);
            const ValueId value = lowerExpression(*expression.right);
            emit(Opcode::Store, Type::voidType(), {address, value}, expression.location);
            return value;
        }
        case ast::Expr::Kind::Binary: {
            if (expression.left == nullptr || expression.right == nullptr) {
                report("Malformed binary expression", expression.location);
                return InvalidValue;
            }
            const ValueId left = lowerExpression(*expression.left);
            const ValueId right = lowerExpression(*expression.right);
            Opcode opcode = Opcode::Add;
            Type resultType = Type::integer(64);

            if (expression.value == "+") opcode = Opcode::Add;
            else if (expression.value == "-") opcode = Opcode::Subtract;
            else if (expression.value == "*") opcode = Opcode::Multiply;
            else if (expression.value == "/") opcode = Opcode::Divide;
            else if (expression.value == "%") opcode = Opcode::Remainder;
            else if (expression.value == "==") { opcode = Opcode::Equal; resultType = Type::boolean(); }
            else if (expression.value == "!=") { opcode = Opcode::NotEqual; resultType = Type::boolean(); }
            else if (expression.value == "<") { opcode = Opcode::LessThan; resultType = Type::boolean(); }
            else if (expression.value == "<=") { opcode = Opcode::LessEqual; resultType = Type::boolean(); }
            else if (expression.value == ">") { opcode = Opcode::GreaterThan; resultType = Type::boolean(); }
            else if (expression.value == ">=") { opcode = Opcode::GreaterEqual; resultType = Type::boolean(); }
            else if (expression.value == "&&") { opcode = Opcode::LogicalAnd; resultType = Type::boolean(); }
            else if (expression.value == "||") { opcode = Opcode::LogicalOr; resultType = Type::boolean(); }
            else {
                report("Unsupported binary operator '" + expression.value + "'", expression.location);
            }
            return emit(opcode, resultType, {left, right}, expression.location);
        }
        case ast::Expr::Kind::Member:
        case ast::Expr::Kind::Index:
            report("Member and index expressions are not yet lowered by Basic IR", expression.location);
            return InvalidValue;
    }

    report("Unknown expression kind during Basic IR lowering", expression.location);
    return InvalidValue;
}

void BasicIRBuilder::lowerStatement(const ast::Stmt& statement) {
    if (currentBlock() == nullptr || currentBlock()->terminated()) {
        return;
    }

    switch (statement.kind) {
        case ast::Stmt::Kind::Variable: {
            const auto declaration = semantics_->declarations.find(&statement);
            if (declaration == semantics_->declarations.end()) {
                report("Variable declaration is missing its semantic symbol", statement.location);
                return;
            }
            const auto* symbol = semantics_->find(declaration->second);
            const Type type = symbol == nullptr ? typeFromName(statement.annotation) : typeFromName(symbol->declaredType);
            const ValueId address = emit(Opcode::Alloca, Type::pointer(type), {}, statement.location, type.toString());
            context_->addresses[declaration->second] = address;
            context_->localNames[statement.name] = declaration->second;
            if (statement.expression != nullptr) {
                const ValueId value = lowerExpression(*statement.expression);
                emit(Opcode::Store, Type::voidType(), {address, value}, statement.location);
            }
            return;
        }
        case ast::Stmt::Kind::Expression:
            if (statement.expression != nullptr) {
                lowerExpression(*statement.expression);
            }
            return;
        case ast::Stmt::Kind::Return: {
            const ValueId value = statement.expression == nullptr
                ? InvalidValue
                : lowerExpression(*statement.expression);
            if (statement.expression == nullptr && !context_->returnType.isVoid()) {
                report("A non-void function must return a value", statement.location);
            }
            emitReturn(value, statement.location);
            return;
        }
        case ast::Stmt::Kind::If: {
            const ValueId condition = statement.condition == nullptr
                ? emitBoolean(false, statement.location)
                : lowerExpression(*statement.condition);
            const BlockId thenBlock = createBlock("if.then");
            const BlockId elseBlock = createBlock("if.else");
            const BlockId mergeBlock = createBlock("if.end");
            conditionalBranch(condition, thenBlock, elseBlock, statement.location);

            setInsertionPoint(thenBlock);
            for (const auto& child : statement.body) {
                lowerStatement(*child);
            }
            if (!currentBlock()->terminated()) {
                branch(mergeBlock, statement.location);
            }

            setInsertionPoint(elseBlock);
            for (const auto& child : statement.alternative) {
                lowerStatement(*child);
            }
            if (!currentBlock()->terminated()) {
                branch(mergeBlock, statement.location);
            }

            setInsertionPoint(mergeBlock);
            return;
        }
        case ast::Stmt::Kind::While:
        case ast::Stmt::Kind::Loop: {
            const BlockId conditionBlock = createBlock("loop.condition");
            const BlockId bodyBlock = createBlock("loop.body");
            const BlockId exitBlock = createBlock("loop.exit");
            branch(conditionBlock, statement.location);

            setInsertionPoint(conditionBlock);
            if (statement.kind == ast::Stmt::Kind::Loop) {
                branch(bodyBlock, statement.location);
            } else {
                const ValueId condition = statement.condition == nullptr
                    ? emitBoolean(false, statement.location)
                    : lowerExpression(*statement.condition);
                conditionalBranch(condition, bodyBlock, exitBlock, statement.location);
            }

            setInsertionPoint(bodyBlock);
            for (const auto& child : statement.body) {
                lowerStatement(*child);
            }
            if (!currentBlock()->terminated()) {
                branch(conditionBlock, statement.location);
            }

            setInsertionPoint(exitBlock);
            return;
        }
        case ast::Stmt::Kind::Block:
            for (const auto& child : statement.body) {
                lowerStatement(*child);
            }
            return;
        case ast::Stmt::Kind::For:
            report("For-loop lowering requires iterable and range runtime semantics that are not yet defined", statement.location);
            return;
        case ast::Stmt::Kind::Guard:
            report("Guard lowering is not yet implemented", statement.location);
            return;
        case ast::Stmt::Kind::Match:
            report("Match lowering is not yet implemented", statement.location);
            return;
        case ast::Stmt::Kind::Function:
        case ast::Stmt::Kind::Import:
        case ast::Stmt::Kind::Export:
        case ast::Stmt::Kind::Type:
        case ast::Stmt::Kind::Struct:
        case ast::Stmt::Kind::Enum:
        case ast::Stmt::Kind::Field:
        case ast::Stmt::Kind::Variant:
        case ast::Stmt::Kind::MatchArm:
            return;
    }
}

void BasicIRBuilder::lowerFunction(const ast::Stmt& statement) {
    const auto declaration = semantics_->declarations.find(&statement);
    if (declaration == semantics_->declarations.end()) {
        report("Function declaration is missing its semantic symbol", statement.location);
        return;
    }

    const SymbolId symbolId = declaration->second;
    const auto* symbol = semantics_->find(symbolId);
    if (symbol == nullptr) {
        report("Function declaration references an invalid semantic symbol", statement.location);
        return;
    }

    Function* function = module_.findFunctionBySymbol(symbolId);
    if (function == nullptr) {
        report("Function prototype was not registered before lowering", statement.location);
        return;
    }

    if (function->isExternal) {
        return;
    }

    FunctionContext functionContext;
    functionContext.function = function;
    functionContext.returnType = function->returnType;
    context_ = &functionContext;

    const BlockId entry = createBlock("entry");
    setInsertionPoint(entry);

    const auto parameters = semantics_->functionParameters.find(&statement);
    if (parameters != semantics_->functionParameters.end()) {
        const std::size_t count = std::min(parameters->second.size(), function->parameters.size());
        for (std::size_t index = 0; index < count; ++index) {
            const SymbolId parameterSymbol = parameters->second[index];
            const auto& parameter = function->parameters[index];
            const ValueId address = emit(
                Opcode::Alloca,
                Type::pointer(parameter.type),
                {},
                statement.location,
                parameter.type.toString());
            functionContext.addresses[parameterSymbol] = address;
            emit(Opcode::Store, Type::voidType(), {address, parameter.value}, statement.location);
        }
    }

    for (const auto& child : statement.body) {
        lowerStatement(*child);
    }

    ensureTerminated(statement.location);
    context_ = nullptr;
}

void BasicIRBuilder::lowerTopLevel(const ast::Stmt& statement) {
    if (statement.kind == ast::Stmt::Kind::Function) {
        const auto declaration = semantics_->declarations.find(&statement);
        if (declaration == semantics_->declarations.end()) {
            report("Function declaration is missing its semantic symbol", statement.location);
            return;
        }

        const SymbolId symbolId = declaration->second;
        if (module_.findFunctionBySymbol(symbolId) != nullptr) {
            return;
        }

        const auto* symbol = semantics_->find(symbolId);
        if (symbol == nullptr) {
            report("Invalid semantic symbol for function declaration", statement.location);
            return;
        }

        Function function;
        function.id = static_cast<FunctionId>(module_.functions.size() + 1);
        function.symbol = symbolId;
        function.name = symbol->name;
        function.returnType = typeFromName(symbol->returnType);
        function.isExternal = statement.isExtern;
        function.location = statement.location;

        const auto parameters = semantics_->functionParameters.find(&statement);
        if (parameters != semantics_->functionParameters.end()) {
            for (std::size_t index = 0; index < parameters->second.size(); ++index) {
                const SymbolId parameterSymbol = parameters->second[index];
                const auto* parameterInfo = semantics_->find(parameterSymbol);
                Parameter parameter;
                parameter.value = module_.nextValueId++;
                parameter.symbol = parameterSymbol;
                parameter.name = parameterInfo == nullptr ? "arg" + std::to_string(index) : parameterInfo->name;
                parameter.type = parameterInfo == nullptr ? Type::unknown() : typeFromName(parameterInfo->declaredType);
                function.parameters.push_back(std::move(parameter));
            }
        }

        const FunctionId functionId = function.id;
        module_.functions.push_back(std::move(function));
        module_.functionSymbols[symbolId] = functionId;
        return;
    }

    if (statement.kind == ast::Stmt::Kind::Variable) {
        const auto declaration = semantics_->declarations.find(&statement);
        if (declaration == semantics_->declarations.end()) {
            report("Global variable declaration is missing its semantic symbol", statement.location);
            return;
        }

        const auto* symbol = semantics_->find(declaration->second);
        Global global;
        global.id = static_cast<GlobalId>(module_.globals.size() + 1);
        global.symbol = declaration->second;
        global.name = symbol == nullptr ? statement.name : symbol->name;
        global.type = symbol == nullptr ? typeFromName(statement.annotation) : typeFromName(symbol->declaredType);
        global.isConstant = false;
        global.location = statement.location;

        if (statement.expression != nullptr) {
            if (statement.expression->kind == ast::Expr::Kind::Integer) {
                global.integerInitializer = std::strtoll(statement.expression->value.c_str(), nullptr, 0);
            } else if (statement.expression->kind == ast::Expr::Kind::Float) {
                global.floatInitializer = std::strtod(statement.expression->value.c_str(), nullptr);
            } else if (statement.expression->kind == ast::Expr::Kind::String) {
                global.stringInitializer = statement.expression->value;
            }
        }

        module_.globalSymbols[global.symbol] = global.id;
        module_.globals.push_back(std::move(global));
    }
}

LoweringResult BasicIRBuilder::lower(
    const ast::Program& program,
    const semantic::SemanticModel& semantics) {
    module_ = Module{};
    module_.name = options_.moduleName;
    semantics_ = &semantics;
    context_ = nullptr;
    diagnostics_.clear();

    // Register all function signatures before lowering any body. This permits
    // forward calls and mutual recursion without source-order dependence.
    for (const auto& statement : program.statements) {
        if (statement->kind == ast::Stmt::Kind::Function) {
            lowerTopLevel(*statement);
        }
    }

    for (const auto& statement : program.statements) {
        if (statement->kind != ast::Stmt::Kind::Function) {
            lowerTopLevel(*statement);
        }
    }

    for (const auto& statement : program.statements) {
        if (statement->kind == ast::Stmt::Kind::Function && !statement->isExtern) {
            lowerFunction(*statement);
        }
    }

    LoweringResult result;
    result.module = std::move(module_);
    result.diagnostics = std::move(diagnostics_);
    return result;
}

} // namespace basicc::ir
