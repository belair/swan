#include "argonc/ir/IR.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace argonc::ir {
namespace {

Type makeType(TypeKind kind, const std::string& name) {
    Type type;
    type.kind = kind;
    type.name = name;
    return type;
}

Type typeFromName(
    const std::string& name,
    const semantic::SemanticModel* model = nullptr
) {
    if (name == "Void" || name == "void") {
        return makeType(TypeKind::Void, "void");
    }
    if (name == "Bool" || name == "Boolean" || name == "bool") {
        return makeType(TypeKind::Bool, "bool");
    }
    if (name == "Int" || name == "Integer" || name == "int") {
        return makeType(TypeKind::Int, "i64");
    }
    if (name == "Float" || name == "Double" || name == "float") {
        return makeType(TypeKind::Float, "f64");
    }
    if (name == "String" || name == "Str" || name == "str" ||
        name == "string") {
        return makeType(TypeKind::String, "string");
    }
    if (name.size() > 7 && name.compare(0, 6, "Array<") == 0 &&
        name.back() == '>') {
        return makeType(TypeKind::Array, name.substr(6, name.size() - 7));
    }
    if (name.size() > 6 && name.compare(0, 5, "Task<") == 0 &&
        name.back() == '>') {
        return makeType(TypeKind::Task, name.substr(5, name.size() - 6));
    }
    if (name.size() > 10 && name.compare(0, 9, "Iterator<") == 0 &&
        name.back() == '>') {
        return makeType(TypeKind::Iterator, name.substr(9, name.size() - 10));
    }
    if (!name.empty() && name.back() == '*') {
        return makeType(TypeKind::Pointer, name.substr(0, name.size() - 1));
    }
    if (name == "function" ||
        (name.size() > 10 && name.compare(0, 9, "Function<") == 0 &&
         name.back() == '>') || name.find("->") != std::string::npos) {
        return makeType(TypeKind::Pointer, name);
    }
    if (name == "Null" || name == "null") {
        return makeType(TypeKind::Null, "null");
    }
    if (name.empty()) {
        return makeType(TypeKind::Unknown, "unknown");
    }

    if (model != nullptr) {
        const auto type = model->typeSymbols.find(name);
        if (type != model->typeSymbols.end()) {
            const auto aggregate = model->aggregates.find(type->second);
            if (aggregate != model->aggregates.end() && aggregate->second.isEnum) {
                return makeType(
                    aggregate->second.hasPayload ? TypeKind::Aggregate : TypeKind::Enum,
                    name
                );
            }
        }
    }

    return makeType(TypeKind::Aggregate, name);
}

Type literalType(const ast::Expr& expression) {
    using Kind = ast::Expr::Kind;

    switch (expression.kind) {
    case Kind::Integer:
        return makeType(TypeKind::Int, "i64");
    case Kind::Float:
        return makeType(TypeKind::Float, "f64");
    case Kind::String:
        return makeType(TypeKind::String, "string");
    case Kind::Boolean:
        return makeType(TypeKind::Bool, "bool");
    case Kind::Null:
        return makeType(TypeKind::Null, "null");
    default:
        return makeType(TypeKind::Unknown, "unknown");
    }
}

bool isBooleanResult(const std::string& operation) {
    return operation == "==" ||
           operation == "!=" ||
           operation == "<" ||
           operation == "<=" ||
           operation == ">" ||
           operation == ">=" ||
           operation == "&&" ||
           operation == "||" ||
           operation == "and" ||
           operation == "or" ||
           operation == "^^";
}

} // namespace

struct IRGenerator::FunctionBuilder {
    Function function;
    std::vector<Diagnostic>& diagnostics;
    const semantic::SemanticModel& semanticModel;
    ValueId nextValue{1};
    BlockId nextBlock{1};
    BlockId currentBlock{InvalidBlock};
    std::unordered_map<SymbolId, ValueId> localStorage;
    std::vector<BlockId> breakTargets;
    std::vector<BlockId> continueTargets;

    FunctionBuilder(
        const std::string& name,
        Type returnType,
        bool external,
        bool isAsync,
        std::vector<Diagnostic>& output,
        const semantic::SemanticModel& model
    )
        : diagnostics(output),
          semanticModel(model) {
        function.name = name;
        function.returnType = std::move(returnType);
        function.external = external;
        function.isAsync = isAsync;

        if (!external) {
            currentBlock = createBlock("entry");
        }
    }

    ValueId newValue(SourceLocation location = {}) {
        if (nextValue == InvalidValue) {
            diagnostics.push_back({
                "IR value ID space is exhausted",
                location
            });
            return InvalidValue;
        }

        return nextValue++;
    }

    BlockId createBlock(const std::string& name) {
        if (nextBlock == InvalidBlock) {
            diagnostics.push_back({
                "IR basic-block ID space is exhausted",
                {}
            });
            return InvalidBlock;
        }

        BasicBlock block;
        block.id = nextBlock++;
        block.name = name;
        function.blocks.push_back(std::move(block));
        return function.blocks.back().id;
    }

    BasicBlock* findBlock(BlockId id) {
        // Blocks created by this builder receive dense, monotonically increasing
        // IDs starting at one. Keep the vector as the canonical storage and use
        // that invariant instead of scanning every block for each emitted IR op.
        if (id == InvalidBlock || id > function.blocks.size()) {
            return nullptr;
        }

        BasicBlock& block = function.blocks[static_cast<std::size_t>(id - 1)];

        if (block.id != id) {
            return nullptr;
        }

        return &block;
    }

    bool isTerminated() const {
        if (currentBlock == InvalidBlock ||
            currentBlock > function.blocks.size()) {
            return true;
        }

        const BasicBlock& block =
            function.blocks[static_cast<std::size_t>(currentBlock - 1)];

        return block.id != currentBlock ||
               block.terminator.kind != Terminator::Kind::None;
    }

    void emit(
        Opcode opcode,
        ValueId result,
        Type type,
        std::vector<ValueId> operands,
        const std::string& text,
        SourceLocation location,
        SymbolId symbol = InvalidSymbol,
        std::vector<std::pair<std::string, std::string>> genericTypeArguments = {}
    ) {
        if (isTerminated()) {
            return;
        }

        BasicBlock* block = findBlock(currentBlock);

        if (block == nullptr) {
            diagnostics.push_back({
                "IR builder cannot find its current basic block",
                location
            });
            return;
        }

        Instruction instruction;
        instruction.opcode = opcode;
        instruction.result = result;
        instruction.type = std::move(type);
        instruction.operands = std::move(operands);
        instruction.text = text;
        instruction.location = location;
        instruction.symbol = symbol;
        instruction.genericTypeArguments = std::move(genericTypeArguments);
        block->instructions.push_back(std::move(instruction));
    }

    ValueId emitValue(
        Opcode opcode,
        Type type,
        std::vector<ValueId> operands,
        const std::string& text,
        SourceLocation location,
        SymbolId symbol = InvalidSymbol,
        std::vector<std::pair<std::string, std::string>> genericTypeArguments = {}
    ) {
        if (isTerminated()) {
            diagnostics.push_back({
                "IR builder cannot emit a value into a terminated or missing block",
                location
            });
            return InvalidValue;
        }

        const ValueId result = newValue(location);

        if (result == InvalidValue) {
            return InvalidValue;
        }

        emit(
            opcode,
            result,
            std::move(type),
            std::move(operands),
            text,
            location,
            symbol,
            std::move(genericTypeArguments)
        );

        return result;
    }

    void terminate(const Terminator& terminator) {
        if (isTerminated()) {
            return;
        }

        BasicBlock* block = findBlock(currentBlock);

        if (block == nullptr) {
            diagnostics.push_back({
                "IR builder cannot terminate a missing basic block",
                terminator.location
            });
            return;
        }

        block->terminator = terminator;
    }

    void branch(BlockId target, SourceLocation location) {
        Terminator terminator;
        terminator.kind = Terminator::Kind::Branch;
        terminator.first = target;
        terminator.location = location;
        terminate(terminator);
    }

    SymbolId declarationId(const ast::Stmt& statement) const {
        auto found = semanticModel.declarations.find(&statement);

        if (found == semanticModel.declarations.end()) {
            return InvalidSymbol;
        }

        return found->second;
    }

    SymbolId referenceId(const ast::Expr& expression) const {
        auto found = semanticModel.resolvedReferences.find(&expression);

        if (found == semanticModel.resolvedReferences.end()) {
            return InvalidSymbol;
        }

        return found->second;
    }

    Type expressionType(const ast::Expr& expression, Type fallback) const {
        const std::string* inferred = semanticModel.typeOf(expression);
        if (inferred == nullptr || inferred->empty()) {
            return fallback;
        }

        return typeFromName(*inferred, &semanticModel);
    }

    bool enumVariantValue(
        SymbolId variantSymbol,
        Type& enumType,
        std::size_t& ordinal
    ) const {
        for (const auto& entry : semanticModel.aggregates) {
            const semantic::AggregateInfo& aggregate = entry.second;
            if (!aggregate.isEnum) {
                continue;
            }

            for (std::size_t index = 0;
                 index < aggregate.membersInDeclarationOrder.size();
                 ++index) {
                if (aggregate.membersInDeclarationOrder[index] != variantSymbol) {
                    continue;
                }

                const semantic::SymbolInfo* typeInfo =
                    semanticModel.find(aggregate.symbol);
                if (typeInfo == nullptr) {
                    return false;
                }

                enumType = typeFromName(typeInfo->name, &semanticModel);
                ordinal = index;
                return true;
            }
        }

        return false;
    }

    ValueId lowerIdentifier(const ast::Expr& expression) {
        const SymbolId symbol = referenceId(expression);

        if (symbol == InvalidSymbol) {
            diagnostics.push_back({
                "IR cannot resolve identifier '" + expression.value + "'",
                expression.location
            });
            return InvalidValue;
        }

        auto slot = localStorage.find(symbol);

        if (slot != localStorage.end()) {
            return emitValue(
                Opcode::Load,
                makeType(TypeKind::Unknown, "unknown"),
                {slot->second},
                expression.value,
                expression.location,
                symbol
            );
        }

        const semantic::SymbolInfo* info = semanticModel.find(symbol);

        if (info != nullptr && info->kind == semantic::SymbolKind::Variant) {
            Type enumType;
            std::size_t ordinal = 0;
            if (enumVariantValue(symbol, enumType, ordinal)) {
                if (enumType.kind == TypeKind::Aggregate) {
                    return emitValue(
                        Opcode::EnumConstruct,
                        std::move(enumType),
                        {},
                        info->name,
                        expression.location,
                        symbol
                    );
                }
                return emitValue(
                    Opcode::Constant,
                    std::move(enumType),
                    {},
                    std::to_string(ordinal),
                    expression.location,
                    symbol
                );
            }
        }

        if (info != nullptr &&
            (info->kind == semantic::SymbolKind::Function ||
             info->kind == semantic::SymbolKind::Builtin)) {
            return emitValue(
                Opcode::FunctionReference,
                makeType(TypeKind::Pointer, "function"),
                {},
                expression.value,
                expression.location,
                symbol
            );
        }

        diagnostics.push_back({
            "IR has no local storage for identifier '" + expression.value + "'",
            expression.location
        });

        return InvalidValue;
    }

    ValueId lowerCall(const ast::Expr& expression) {
        if (!expression.left) {
            diagnostics.push_back({
                "IR encountered a call without a callee",
                expression.location
            });
            return InvalidValue;
        }

        std::vector<ValueId> arguments;
        std::vector<std::pair<std::string, std::string>> genericTypeArguments;
        const auto genericInstantiation =
            semanticModel.genericInstantiations.find(&expression);
        if (genericInstantiation != semanticModel.genericInstantiations.end()) {
            genericTypeArguments.assign(
                genericInstantiation->second.typeArguments.begin(),
                genericInstantiation->second.typeArguments.end()
            );
            std::sort(
                genericTypeArguments.begin(),
                genericTypeArguments.end(),
                [](const auto& left, const auto& right) {
                    return left.first < right.first;
                }
            );
        }

        for (const auto& argument : expression.arguments) {
            if (argument) {
                arguments.push_back(lowerExpression(*argument));
            }
        }

        const SymbolId calleeSymbol = referenceId(*expression.left);
        const semantic::SymbolInfo* calleeInfo = semanticModel.find(calleeSymbol);
        if (calleeInfo != nullptr &&
            calleeInfo->kind == semantic::SymbolKind::Variant) {
            const Type enumType = typeFromName(
                calleeInfo->declaredType,
                &semanticModel
            );
            if (enumType.kind == TypeKind::Aggregate) {
                return emitValue(
                    Opcode::EnumConstruct,
                    enumType,
                    std::move(arguments),
                    calleeInfo->name,
                    expression.location,
                    calleeSymbol
                );
            }
        }

        if (expression.left->kind == ast::Expr::Kind::Identifier &&
            calleeInfo != nullptr &&
            (calleeInfo->kind == semantic::SymbolKind::Function ||
             calleeInfo->kind == semantic::SymbolKind::Builtin ||
             calleeInfo->kind == semantic::SymbolKind::Type)) {
            const SymbolId symbol = referenceId(*expression.left);

            if (symbol == InvalidSymbol) {
                diagnostics.push_back({
                    "IR cannot resolve the called function",
                    expression.left->location
                });
                return InvalidValue;
            }

            Type callType = expressionType(
                expression,
                makeType(TypeKind::Unknown, "unknown")
            );

            if (callType.kind == TypeKind::Void) {
                emit(
                    Opcode::Call,
                    InvalidValue,
                    std::move(callType),
                    std::move(arguments),
                    expression.left->value,
                    expression.location,
                    symbol,
                    genericTypeArguments
                );
                return InvalidValue;
            }

            return emitValue(
                Opcode::Call,
                std::move(callType),
                std::move(arguments),
                expression.left->value,
                expression.location,
                symbol,
                genericTypeArguments
            );
        }

        const ValueId callee = lowerExpression(*expression.left);
        arguments.insert(arguments.begin(), callee);

        Type callType = expressionType(
            expression,
            makeType(TypeKind::Unknown, "unknown")
        );

        if (callType.kind == TypeKind::Void) {
            emit(
                Opcode::IndirectCall,
                InvalidValue,
                std::move(callType),
                std::move(arguments),
                {},
                expression.location
            );
            return InvalidValue;
        }

        return emitValue(
            Opcode::IndirectCall,
            std::move(callType),
            std::move(arguments),
            {},
            expression.location
        );
    }

    ValueId lowerAssignment(const ast::Expr& expression) {
        if (!expression.left || !expression.right) {
            diagnostics.push_back({
                "IR encountered an incomplete assignment",
                expression.location
            });
            return InvalidValue;
        }

        const ast::Expr& target = *expression.left;
        ValueId value = InvalidValue;

        // Compound assignments must read the previous value before applying
        // the requested operator. Treating "+=", "-=", etc. as plain stores
        // silently replaced the variable with the RHS (for example, i += 1
        // became i = 1), which can make loops non-terminating.
        if (expression.value == "=") {
            value = lowerExpression(*expression.right);
        } else if (target.kind == ast::Expr::Kind::Identifier) {
            const SymbolId symbol = referenceId(target);
            auto slot = localStorage.find(symbol);
            if (slot == localStorage.end()) {
                diagnostics.push_back({
                    "IR cannot find storage for compound assignment target '" + target.value + "'",
                    target.location
                });
                return InvalidValue;
            }

            std::string operation = expression.value;
            if (operation.size() < 2 || operation.back() != '=') {
                diagnostics.push_back({
                    "IR encountered an invalid compound assignment operator '" + operation + "'",
                    expression.location
                });
                return InvalidValue;
            }
            operation.pop_back();
            if (operation == "**" || operation == "//" || operation == "??") {
                diagnostics.push_back({
                    "Compound assignment operator '" + expression.value + "' is not supported by the LLVM backend",
                    expression.location
                });
                return InvalidValue;
            }

            const ValueId previous = lowerIdentifier(target);
            const ValueId right = lowerExpression(*expression.right);
            Type resultType = expressionType(
                target,
                expressionType(*expression.right, makeType(TypeKind::Unknown, "unknown"))
            );
            value = emitValue(
                Opcode::Binary,
                std::move(resultType),
                {previous, right},
                operation,
                expression.location
            );
        } else {
            diagnostics.push_back({
                "Compound assignment currently requires a local identifier target",
                target.location
            });
            return InvalidValue;
        }

        if (target.kind == ast::Expr::Kind::Identifier) {
            const SymbolId symbol = referenceId(target);
            auto slot = localStorage.find(symbol);

            if (slot == localStorage.end()) {
                diagnostics.push_back({
                    "IR cannot find storage for assignment target '" + target.value + "'",
                    target.location
                });
                return value;
            }

            emit(
                Opcode::Store,
                InvalidValue,
                makeType(TypeKind::Void, "void"),
                {slot->second, value},
                target.value,
                expression.location,
                symbol
            );

            return value;
        }

        if (target.kind == ast::Expr::Kind::Member && target.left) {
            const ValueId object = lowerExpression(*target.left);

            emit(
                Opcode::SetMember,
                InvalidValue,
                makeType(TypeKind::Void, "void"),
                {object, value},
                target.value,
                expression.location
            );

            return value;
        }

        if (target.kind == ast::Expr::Kind::Index && target.left && target.right) {
            const ValueId object = lowerExpression(*target.left);
            const ValueId index = lowerExpression(*target.right);

            emit(
                Opcode::SetIndex,
                InvalidValue,
                makeType(TypeKind::Void, "void"),
                {object, index, value},
                {},
                expression.location
            );

            return value;
        }

        diagnostics.push_back({
            "IR encountered an unsupported assignment target",
            target.location
        });

        return value;
    }

    ValueId lowerExpression(const ast::Expr& expression) {
        using Kind = ast::Expr::Kind;

        switch (expression.kind) {
        case Kind::Identifier:
            return lowerIdentifier(expression);

        case Kind::Integer:
        case Kind::Float:
        case Kind::String:
        case Kind::Boolean:
        case Kind::Null:
            return emitValue(
                Opcode::Constant,
                literalType(expression),
                {},
                expression.value,
                expression.location
            );

        case Kind::Lambda:
            diagnostics.push_back({
                "Lambda expressions are parsed but are not yet supported by the IR backend",
                expression.location
            });
            return InvalidValue;

        case Kind::Tuple:
            diagnostics.push_back({
                "Tuple values are parsed and type-checked but are not yet supported by the IR backend",
                expression.location
            });
            return InvalidValue;

        case Kind::Array: {
            std::vector<ValueId> elements;
            for (const auto& element : expression.arguments) {
                if (element) elements.push_back(lowerExpression(*element));
            }
            Type arrayType = expressionType(
                expression,
                makeType(TypeKind::Array, "unknown")
            );
            if (arrayType.kind != TypeKind::Array) {
                diagnostics.push_back({
                    "Array literal has no resolved element type",
                    expression.location
                });
                return InvalidValue;
            }
            return emitValue(
                Opcode::ArrayConstruct,
                std::move(arrayType),
                std::move(elements),
                {},
                expression.location
            );
        }

        case Kind::Group:
            return expression.left
                ? lowerExpression(*expression.left)
                : InvalidValue;

        case Kind::Unary: {
            if (!expression.right) {
                return InvalidValue;
            }

            const ValueId operand = lowerExpression(*expression.right);
            if (expression.value == "await") {
                const Type awaitedType = expressionType(
                    *expression.right,
                    makeType(TypeKind::Unknown, "unknown")
                );
                if (awaitedType.kind != TypeKind::Task) {
                    diagnostics.push_back({
                        "Await operand did not lower to a task value",
                        expression.location
                    });
                    return InvalidValue;
                }
                Type resultType = typeFromName(awaitedType.name, &semanticModel);
                if (resultType.kind == TypeKind::Void) {
                    emit(
                        Opcode::TaskGet,
                        InvalidValue,
                        resultType,
                        {operand},
                        {},
                        expression.location
                    );
                    return InvalidValue;
                }
                return emitValue(
                    Opcode::TaskGet,
                    std::move(resultType),
                    {operand},
                    {},
                    expression.location
                );
            }

            return emitValue(
                Opcode::Unary,
                expressionType(
                    expression,
                    makeType(TypeKind::Unknown, "unknown")
                ),
                {operand},
                expression.value,
                expression.location
            );
        }

        case Kind::Binary: {
            if (!expression.left || !expression.right) {
                diagnostics.push_back({
                    "IR encountered an incomplete binary expression",
                    expression.location
                });
                return InvalidValue;
            }

            const ValueId left = lowerExpression(*expression.left);
            const ValueId right = lowerExpression(*expression.right);

            Type resultType = expressionType(
                expression,
                literalType(*expression.left)
            );

            if (isBooleanResult(expression.value)) {
                resultType = makeType(TypeKind::Bool, "bool");
            }

            return emitValue(
                Opcode::Binary,
                resultType,
                {left, right},
                expression.value,
                expression.location
            );
        }

        case Kind::Assignment:
            return lowerAssignment(expression);

        case Kind::Call:
            return lowerCall(expression);

        case Kind::Member: {
            SymbolId memberSymbol = referenceId(expression);
            const semantic::SymbolInfo* memberInfo = semanticModel.find(memberSymbol);
            // Namespace-qualified references are represented by a Member AST
            // node. If semantic resolution omitted its binding, recover only
            // an unambiguous function member of a resolved module namespace.
            if (!memberInfo && expression.left &&
                expression.left->kind == Kind::Identifier) {
                const auto* owner = semanticModel.resolve(*expression.left);
                if (owner && owner->kind == semantic::SymbolKind::Module) {
                    for (const auto& candidate : semanticModel.symbols) {
                        if (candidate.kind != semantic::SymbolKind::Function ||
                            candidate.name != expression.value) continue;
                        if (memberInfo) {
                            memberInfo = nullptr;
                            memberSymbol = InvalidSymbol;
                            break;
                        }
                        memberInfo = &candidate;
                        memberSymbol = candidate.id;
                    }
                }
            }
            if (memberInfo && memberInfo->kind == semantic::SymbolKind::Function) {
                return emitValue(
                    Opcode::FunctionReference,
                    makeType(TypeKind::Pointer, "function"),
                    {},
                    memberInfo->name,
                    expression.location,
                    memberSymbol
                );
            }
            Type enumType;
            std::size_t ordinal = 0;
            if (memberSymbol != InvalidSymbol &&
                enumVariantValue(memberSymbol, enumType, ordinal)) {
                if (enumType.kind == TypeKind::Aggregate) {
                    const semantic::SymbolInfo* variant =
                        semanticModel.find(memberSymbol);
                    return emitValue(
                        Opcode::EnumConstruct,
                        std::move(enumType),
                        {},
                        variant ? variant->name : expression.value,
                        expression.location,
                        memberSymbol
                    );
                }
                return emitValue(
                    Opcode::Constant,
                    std::move(enumType),
                    {},
                    std::to_string(ordinal),
                    expression.location,
                    memberSymbol
                );
            }

            if (!expression.left) {
                return InvalidValue;
            }

            const ValueId object = lowerExpression(*expression.left);

            return emitValue(
                Opcode::GetMember,
                expressionType(
                    expression,
                    makeType(TypeKind::Unknown, "unknown")
                ),
                {object},
                expression.value,
                expression.location
            );
        }

        case Kind::Index: {
            if (!expression.left || !expression.right) {
                return InvalidValue;
            }

            const ValueId object = lowerExpression(*expression.left);
            const ValueId index = lowerExpression(*expression.right);

            return emitValue(
                Opcode::GetIndex,
                expressionType(
                    expression,
                    makeType(TypeKind::Unknown, "unknown")
                ),
                {object, index},
                {},
                expression.location
            );
        }
        }

        return InvalidValue;
    }

    void lowerVariable(const ast::Stmt& statement) {
        const ValueId slot = emitValue(
            Opcode::Allocate,
            makeType(TypeKind::Pointer, "ptr"),
            {},
            statement.name,
            statement.location,
            declarationId(statement)
        );

        const SymbolId symbol = declarationId(statement);

        if (symbol == InvalidSymbol) {
            diagnostics.push_back({
                "IR cannot find the semantic declaration for '" + statement.name + "'",
                statement.location
            });
            return;
        }

        localStorage[symbol] = slot;

        if (statement.expression) {
            const ValueId initial = lowerExpression(*statement.expression);

            emit(
                Opcode::Store,
                InvalidValue,
                typeFromName(statement.annotation, &semanticModel),
                {slot, initial},
                statement.name,
                statement.location,
                symbol
            );
        }
    }

    void lowerScoped(
        const std::vector<std::unique_ptr<ast::Stmt>>& statements
    ) {
        const auto previousStorage = localStorage;

        lowerStatements(statements);

        localStorage = previousStorage;
    }

    void lowerStatements(
        const std::vector<std::unique_ptr<ast::Stmt>>& statements
    ) {
        for (const auto& statement : statements) {
            if (!statement || isTerminated()) {
                continue;
            }

            lowerStatement(*statement);
        }
    }

    void lowerConditional(const ast::Stmt& statement) {
        if (!statement.condition) {
            diagnostics.push_back({
                "Conditional statement has no condition",
                statement.location
            });
            return;
        }

        const ValueId condition = lowerExpression(*statement.condition);
        const BlockId thenBlock = createBlock("if.then");
        const BlockId elseBlock = createBlock("if.else");
        const BlockId mergeBlock = createBlock("if.end");

        Terminator conditional;
        conditional.kind = Terminator::Kind::ConditionalBranch;
        conditional.condition = condition;
        conditional.first = thenBlock;
        conditional.second = elseBlock;
        conditional.location = statement.location;
        terminate(conditional);

        currentBlock = thenBlock;
        lowerScoped(statement.body);

        if (!isTerminated()) {
            branch(mergeBlock, statement.location);
        }

        currentBlock = elseBlock;
        lowerScoped(statement.alternative);

        if (!isTerminated()) {
            branch(mergeBlock, statement.location);
        }

        currentBlock = mergeBlock;
    }

    void lowerWhile(const ast::Stmt& statement) {
        const BlockId conditionBlock = createBlock("while.condition");
        const BlockId bodyBlock = createBlock("while.body");
        const BlockId exitBlock = createBlock("while.exit");

        branch(conditionBlock, statement.location);
        currentBlock = conditionBlock;

        if (!statement.condition) {
            diagnostics.push_back({
                "While loop has no condition",
                statement.location
            });
            branch(exitBlock, statement.location);
            currentBlock = exitBlock;
            return;
        }

        const ValueId condition = lowerExpression(*statement.condition);

        Terminator conditional;
        conditional.kind = Terminator::Kind::ConditionalBranch;
        conditional.condition = condition;
        conditional.first = bodyBlock;
        conditional.second = exitBlock;
        conditional.location = statement.location;
        terminate(conditional);

        breakTargets.push_back(exitBlock);
        continueTargets.push_back(conditionBlock);

        currentBlock = bodyBlock;
        lowerScoped(statement.body);

        if (!isTerminated()) {
            branch(conditionBlock, statement.location);
        }

        breakTargets.pop_back();
        continueTargets.pop_back();

        currentBlock = exitBlock;
    }

    void lowerLoop(const ast::Stmt& statement) {
        const BlockId bodyBlock = createBlock("loop.body");
        const BlockId exitBlock = createBlock("loop.exit");

        branch(bodyBlock, statement.location);

        breakTargets.push_back(exitBlock);
        continueTargets.push_back(bodyBlock);

        currentBlock = bodyBlock;
        lowerScoped(statement.body);

        if (!isTerminated()) {
            branch(bodyBlock, statement.location);
        }

        breakTargets.pop_back();
        continueTargets.pop_back();

        currentBlock = exitBlock;
    }

    void lowerRangeFor(const ast::Stmt& statement) {
        if (!statement.expression || !statement.condition) {
            diagnostics.push_back({
                "Range loop is missing a lower or upper bound",
                statement.location
            });
            return;
        }

        const ValueId lowerBound = lowerExpression(*statement.expression);
        const ValueId upperBound = lowerExpression(*statement.condition);
        const SymbolId loopSymbol = declarationId(statement);

        if (loopSymbol == InvalidSymbol) {
            diagnostics.push_back({
                "Range loop has no semantic loop-variable binding",
                statement.location
            });
            return;
        }

        const auto previousStorage = localStorage;
        const ValueId loopStorage = emitValue(
            Opcode::Allocate,
            makeType(TypeKind::Pointer, "ptr"),
            {},
            statement.name,
            statement.location,
            loopSymbol
        );

        localStorage[loopSymbol] = loopStorage;

        emit(
            Opcode::Store,
            InvalidValue,
            makeType(TypeKind::Int, "i64"),
            {loopStorage, lowerBound},
            statement.name,
            statement.location,
            loopSymbol
        );

        const BlockId conditionBlock = createBlock("for.range.condition");
        const BlockId bodyBlock = createBlock("for.range.body");
        const BlockId incrementBlock = createBlock("for.range.increment");
        const BlockId exitBlock = createBlock("for.range.exit");

        branch(conditionBlock, statement.location);
        currentBlock = conditionBlock;

        const ValueId currentValue = emitValue(
            Opcode::Load,
            makeType(TypeKind::Int, "i64"),
            {loopStorage},
            statement.name,
            statement.location,
            loopSymbol
        );

        const ValueId comparison = emitValue(
            Opcode::Binary,
            makeType(TypeKind::Bool, "bool"),
            {currentValue, upperBound},
            "<=",
            statement.location
        );

        Terminator conditional;
        conditional.kind = Terminator::Kind::ConditionalBranch;
        conditional.condition = comparison;
        conditional.first = bodyBlock;
        conditional.second = exitBlock;
        conditional.location = statement.location;
        terminate(conditional);

        breakTargets.push_back(exitBlock);
        continueTargets.push_back(incrementBlock);

        currentBlock = bodyBlock;
        lowerScoped(statement.body);

        if (!isTerminated()) {
            branch(incrementBlock, statement.location);
        }

        currentBlock = incrementBlock;

        const ValueId previousValue = emitValue(
            Opcode::Load,
            makeType(TypeKind::Int, "i64"),
            {loopStorage},
            statement.name,
            statement.location,
            loopSymbol
        );

        const ValueId one = emitValue(
            Opcode::Constant,
            makeType(TypeKind::Int, "i64"),
            {},
            "1",
            statement.location
        );

        const ValueId nextValue = emitValue(
            Opcode::Binary,
            makeType(TypeKind::Int, "i64"),
            {previousValue, one},
            "+",
            statement.location
        );

        emit(
            Opcode::Store,
            InvalidValue,
            makeType(TypeKind::Int, "i64"),
            {loopStorage, nextValue},
            statement.name,
            statement.location,
            loopSymbol
        );

        branch(conditionBlock, statement.location);

        breakTargets.pop_back();
        continueTargets.pop_back();

        currentBlock = exitBlock;
        localStorage = previousStorage;
    }

    void lowerIterableFor(const ast::Stmt& statement) {
        if (!statement.expression) {
            diagnostics.push_back({
                "Iterable loop has no source expression",
                statement.location
            });
            return;
        }

        const SymbolId loopSymbol = declarationId(statement);

        if (loopSymbol == InvalidSymbol) {
            diagnostics.push_back({
                "Iterable loop has no semantic loop-variable binding",
                statement.location
            });
            return;
        }

        const auto previousStorage = localStorage;
        const ValueId iterable = lowerExpression(*statement.expression);

        const semantic::SymbolInfo* loopInfo = semanticModel.find(loopSymbol);
        const Type elementType = loopInfo
            ? typeFromName(loopInfo->declaredType, &semanticModel)
            : makeType(TypeKind::Unknown, "unknown");
        const ValueId iterator = emitValue(
            Opcode::IteratorBegin,
            makeType(TypeKind::Iterator, elementType.name),
            {iterable},
            {},
            statement.location
        );

        const ValueId elementStorage = emitValue(
            Opcode::Allocate,
            makeType(TypeKind::Pointer, "ptr"),
            {},
            statement.name,
            statement.location,
            loopSymbol
        );

        localStorage[loopSymbol] = elementStorage;

        const BlockId conditionBlock = createBlock("for.each.condition");
        const BlockId bodyBlock = createBlock("for.each.body");
        const BlockId exitBlock = createBlock("for.each.exit");

        branch(conditionBlock, statement.location);
        currentBlock = conditionBlock;

        const ValueId hasNext = emitValue(
            Opcode::IteratorHasNext,
            makeType(TypeKind::Bool, "bool"),
            {iterator},
            {},
            statement.location
        );

        Terminator conditional;
        conditional.kind = Terminator::Kind::ConditionalBranch;
        conditional.condition = hasNext;
        conditional.first = bodyBlock;
        conditional.second = exitBlock;
        conditional.location = statement.location;
        terminate(conditional);

        breakTargets.push_back(exitBlock);
        continueTargets.push_back(conditionBlock);

        currentBlock = bodyBlock;

        const ValueId nextElement = emitValue(
            Opcode::IteratorNext,
            elementType,
            {iterator},
            {},
            statement.location
        );

        emit(
            Opcode::Store,
            InvalidValue,
            makeType(TypeKind::Unknown, "unknown"),
            {elementStorage, nextElement},
            statement.name,
            statement.location,
            loopSymbol
        );

        lowerScoped(statement.body);

        if (!isTerminated()) {
            branch(conditionBlock, statement.location);
        }

        breakTargets.pop_back();
        continueTargets.pop_back();

        currentBlock = exitBlock;
        localStorage = previousStorage;
    }

    void lowerFor(const ast::Stmt& statement) {
        if (statement.annotation == "range") {
            lowerRangeFor(statement);
            return;
        }

        lowerIterableFor(statement);
    }

    void lowerMatch(const ast::Stmt& statement) {
        if (!statement.expression) {
            diagnostics.push_back({
                "Match statement has no subject expression",
                statement.location
            });
            return;
        }

        const ValueId subject = lowerExpression(*statement.expression);
        const BlockId mergeBlock = createBlock("match.end");
        BlockId testBlock = currentBlock;

        for (std::size_t index = 0; index < statement.body.size(); ++index) {
            const auto& arm = statement.body[index];

            if (!arm) {
                continue;
            }

            const bool lastArm = index + 1 == statement.body.size();
            const BlockId armBlock = createBlock("match.arm");
            const BlockId nextTestBlock = lastArm
                ? mergeBlock
                : createBlock("match.next");

            currentBlock = testBlock;

            if (arm->pattern) {
                const ValueId pattern = lowerExpression(*arm->pattern);
                const ValueId comparison = emitValue(
                    Opcode::Binary,
                    makeType(TypeKind::Bool, "bool"),
                    {subject, pattern},
                    "==",
                    arm->location
                );

                Terminator conditional;
                conditional.kind = Terminator::Kind::ConditionalBranch;
                conditional.condition = comparison;
                conditional.first = armBlock;
                conditional.second = nextTestBlock;
                conditional.location = arm->location;
                terminate(conditional);
            } else {
                branch(armBlock, arm->location);
            }

            currentBlock = armBlock;
            lowerScoped(arm->body);

            if (!isTerminated()) {
                branch(mergeBlock, arm->location);
            }

            testBlock = nextTestBlock;
        }

        if (!statement.body.empty()) {
            currentBlock = mergeBlock;
        }
    }

    void lowerControlTransfer(bool isBreak, SourceLocation location) {
        const auto& targets = isBreak ? breakTargets : continueTargets;

        if (targets.empty()) {
            diagnostics.push_back({
                isBreak
                    ? "Break is not inside an IR loop"
                    : "Continue is not inside an IR loop",
                location
            });
            return;
        }

        branch(targets.back(), location);
    }

    void lowerStatement(const ast::Stmt& statement) {
        using Kind = ast::Stmt::Kind;

        switch (statement.kind) {
        case Kind::Variable:
            lowerVariable(statement);
            return;

        case Kind::Expression:
            if (statement.expression) {
                if (statement.expression->kind == ast::Expr::Kind::Identifier &&
                    statement.expression->value == "break") {
                    lowerControlTransfer(true, statement.location);
                } else if (statement.expression->kind == ast::Expr::Kind::Identifier &&
                           statement.expression->value == "continue") {
                    lowerControlTransfer(false, statement.location);
                } else {
                    static_cast<void>(lowerExpression(*statement.expression));
                }
            }
            return;

        case Kind::If:
        case Kind::Guard:
            lowerConditional(statement);
            return;

        case Kind::While:
            lowerWhile(statement);
            return;

        case Kind::Loop:
            lowerLoop(statement);
            return;

        case Kind::For:
            lowerFor(statement);
            return;

        case Kind::Block:
            lowerScoped(statement.body);
            return;

        case Kind::Return: {
            Terminator terminator;
            terminator.kind = Terminator::Kind::Return;
            terminator.location = statement.location;

            if (statement.expression) {
                ValueId returnedValue = lowerExpression(*statement.expression);
                if (function.isAsync) {
                    returnedValue = emitValue(
                        Opcode::TaskConstruct,
                        function.returnType,
                        {returnedValue},
                        {},
                        statement.location
                    );
                }
                terminator.value = returnedValue;
            } else if (function.isAsync) {
                terminator.value = emitValue(
                    Opcode::TaskConstruct,
                    function.returnType,
                    {},
                    {},
                    statement.location
                );
            }

            terminate(terminator);
            return;
        }

        case Kind::Match:
            lowerMatch(statement);
            return;

        case Kind::Function:
        case Kind::Import:
        case Kind::Export:
        case Kind::Type:
        case Kind::Struct:
        case Kind::Enum:
        case Kind::Field:
        case Kind::Variant:
        case Kind::MatchArm:
            return;
        }
    }
};

namespace {

void collectFunctions(
    const std::vector<std::unique_ptr<ast::Stmt>>& statements,
    std::vector<const ast::Stmt*>& functions
) {
    for (const auto& statement : statements) {
        if (!statement) {
            continue;
        }

        if (statement->kind == ast::Stmt::Kind::Function) {
            functions.push_back(statement.get());
        }
        if (statement->kind == ast::Stmt::Kind::Trait) continue;

        collectFunctions(statement->body, functions);
        collectFunctions(statement->alternative, functions);
    }
}

void collectQualifiedFunctionNames(
    const std::vector<std::unique_ptr<ast::Stmt>>& statements,
    const std::string& prefix,
    std::unordered_map<const ast::Stmt*, std::string>& names
) {
    for (const auto& statement : statements) {
        if (!statement) continue;
        std::string nestedPrefix = prefix;
        if (statement->kind == ast::Stmt::Kind::Namespace) {
            if (!nestedPrefix.empty()) nestedPrefix += ".";
            nestedPrefix += statement->name;
        }
        if (statement->kind == ast::Stmt::Kind::Function) {
            const std::string qualifiedName = nestedPrefix.empty()
                ? statement->name : nestedPrefix + "." + statement->name;
            names.emplace(statement.get(), qualifiedName);
            nestedPrefix = qualifiedName;
        }
        if (statement->kind == ast::Stmt::Kind::Trait) continue;
        collectQualifiedFunctionNames(statement->body, nestedPrefix, names);
        collectQualifiedFunctionNames(statement->alternative, nestedPrefix, names);
    }
}

using FunctionParentMap =
    std::unordered_map<const ast::Stmt*, const ast::Stmt*>;
using SymbolOwnerMap =
    std::unordered_map<SymbolId, const ast::Stmt*>;

void collectSymbolOwners(
    const std::vector<std::unique_ptr<ast::Stmt>>& statements,
    const ast::Stmt* currentFunction,
    const semantic::SemanticModel& model,
    FunctionParentMap& parents,
    SymbolOwnerMap& owners
) {
    for (const auto& statement : statements) {
        if (!statement) continue;
        if (statement->kind == ast::Stmt::Kind::Function) {
            parents[statement.get()] = currentFunction;
            const auto* parameters = model.parametersOf(*statement);
            if (parameters) {
                for (SymbolId symbol : *parameters)
                    owners[symbol] = statement.get();
            }
            collectSymbolOwners(statement->body, statement.get(), model, parents, owners);
            continue;
        }
        if (statement->kind == ast::Stmt::Kind::Variable ||
            statement->kind == ast::Stmt::Kind::For) {
            const auto found = model.declarations.find(statement.get());
            if (found != model.declarations.end())
                owners[found->second] = currentFunction;
        }
        collectSymbolOwners(statement->body, currentFunction, model, parents, owners);
        collectSymbolOwners(statement->alternative, currentFunction, model, parents, owners);
    }
}

void collectExpressionReferences(
    const ast::Expr& expression,
    const semantic::SemanticModel& model,
    std::unordered_set<SymbolId>& references
) {
    const auto resolved = model.resolvedReferences.find(&expression);
    if (resolved != model.resolvedReferences.end()) references.insert(resolved->second);
    if (expression.left) collectExpressionReferences(*expression.left, model, references);
    if (expression.right) collectExpressionReferences(*expression.right, model, references);
    for (const auto& argument : expression.arguments) {
        if (argument) collectExpressionReferences(*argument, model, references);
    }
}

void collectStatementReferences(
    const std::vector<std::unique_ptr<ast::Stmt>>& statements,
    const semantic::SemanticModel& model,
    std::unordered_set<SymbolId>& references
) {
    for (const auto& statement : statements) {
        if (!statement) continue;
        if (statement->kind == ast::Stmt::Kind::Function) {
            collectStatementReferences(statement->body, model, references);
            continue;
        }
        if (statement->expression) collectExpressionReferences(*statement->expression, model, references);
        if (statement->condition) collectExpressionReferences(*statement->condition, model, references);
        if (statement->pattern) collectExpressionReferences(*statement->pattern, model, references);
        collectStatementReferences(statement->body, model, references);
        collectStatementReferences(statement->alternative, model, references);
    }
}

bool isAncestorFunction(
    const ast::Stmt* possibleAncestor,
    const ast::Stmt* function,
    const FunctionParentMap& parents
) {
    auto current = parents.find(function);
    while (current != parents.end() && current->second != nullptr) {
        if (current->second == possibleAncestor) return true;
        current = parents.find(current->second);
    }
    return false;
}

std::vector<SymbolId> capturesForFunction(
    const ast::Stmt& function,
    const semantic::SemanticModel& model,
    const FunctionParentMap& parents,
    const SymbolOwnerMap& owners
) {
    std::unordered_set<SymbolId> references;
    collectStatementReferences(function.body, model, references);
    std::vector<SymbolId> captures;
    captures.reserve(references.size());
    for (SymbolId symbol : references) {
        const auto owner = owners.find(symbol);
        if (owner == owners.end() || owner->second == nullptr ||
            owner->second == &function ||
            !isAncestorFunction(owner->second, &function, parents)) continue;
        const semantic::SymbolInfo* info = model.find(symbol);
        if (!info) continue;
        if (info->kind == semantic::SymbolKind::Variable ||
            info->kind == semantic::SymbolKind::Parameter ||
            info->kind == semantic::SymbolKind::LoopVariable) captures.push_back(symbol);
    }
    std::sort(captures.begin(), captures.end());
    return captures;
}
void collectDeclarations(
    const std::vector<std::unique_ptr<ast::Stmt>>& statements,
    Module& module,
    const semantic::SemanticModel& model
) {
    for (const auto& statement : statements) {
        if (!statement) {
            continue;
        }

        if (statement->kind == ast::Stmt::Kind::Struct ||
            statement->kind == ast::Stmt::Kind::Enum) {
            TypeDeclaration declaration;
            declaration.name = statement->name;
            declaration.kind = statement->kind == ast::Stmt::Kind::Struct
                ? "struct"
                : "enum";

            const semantic::SymbolInfo* typeSymbol = model.declaredBy(*statement);

            if (typeSymbol != nullptr) {
                declaration.symbol = typeSymbol->id;
            }

            const auto* members = model.membersOf(*statement);

            if (members != nullptr) {
                for (const SymbolId memberId : *members) {
                    const semantic::SymbolInfo* member = model.find(memberId);

                    if (member == nullptr) {
                        continue;
                    }

                    TypeMember loweredMember;
                    loweredMember.symbol = memberId;
                    loweredMember.name = member->name;
                    loweredMember.type = typeFromName(member->declaredType, &model);
                    if (member->kind == semantic::SymbolKind::Variant) {
                        for (const auto& astMember : statement->body) {
                            if (!astMember || astMember->name != member->name ||
                                astMember->kind != ast::Stmt::Kind::Variant) continue;
                            for (const std::string& payload : astMember->parameters) {
                                const std::size_t separator = payload.find(':');
                                if (separator == std::string::npos) continue;
                                loweredMember.payloadNames.push_back(
                                    payload.substr(0, separator)
                                );
                                loweredMember.payloadTypes.push_back(
                                    typeFromName(payload.substr(separator + 1), &model)
                                );
                            }
                            break;
                        }
                    }
                    declaration.members.push_back(std::move(loweredMember));
                }
            }

            module.types.push_back(std::move(declaration));
        }

        if (statement->kind == ast::Stmt::Kind::Import) {
            module.imports.push_back(statement->name);
        }

        if (statement->kind == ast::Stmt::Kind::Export) {
            if (statement->expression &&
                statement->expression->kind == ast::Expr::Kind::Identifier) {
                module.exports.push_back(statement->expression->value);
            } else if (!statement->name.empty()) {
                module.exports.push_back(statement->name);
            }
        }

        collectDeclarations(statement->body, module, model);
        collectDeclarations(statement->alternative, module, model);
    }
}

} // namespace

GenerationResult IRGenerator::generate(
    const ast::Program& program,
    const semantic::AnalysisResult& semanticResult
) {
    GenerationResult result;

    if (!semanticResult.ok()) {
        result.diagnostics.push_back({
            "IR generation requires successful semantic analysis",
            {}
        });
        return result;
    }

    result.module.symbols = semanticResult.model.symbols;

    collectDeclarations(program.statements, result.module, semanticResult.model);

    std::vector<const ast::Stmt*> functions;
    collectFunctions(program.statements, functions);
    std::unordered_map<const ast::Stmt*, std::string> qualifiedFunctionNames;
    collectQualifiedFunctionNames(program.statements, "", qualifiedFunctionNames);
    std::unordered_map<std::string, std::size_t> qualifiedNameCounts;
    for (const auto& entry : qualifiedFunctionNames)
        ++qualifiedNameCounts[entry.second];

    FunctionParentMap functionParents;
    SymbolOwnerMap symbolOwners;
    collectSymbolOwners(
        program.statements,
        nullptr,
        semanticResult.model,
        functionParents,
        symbolOwners
    );

    for (const ast::Stmt* declaration : functions) {
        if (declaration == nullptr) {
            continue;
        }

        const semantic::SymbolInfo* functionSymbol =
            semanticResult.model.declaredBy(*declaration);

        if (functionSymbol == nullptr) {
            result.diagnostics.push_back({
                "Function has no semantic symbol binding",
                declaration->location
            });
            continue;
        }

        const auto qualifiedName = qualifiedFunctionNames.find(declaration);
        if (qualifiedName == qualifiedFunctionNames.end()) {
            result.diagnostics.push_back({
                "Function has no qualified namespace binding",
                declaration->location
            });
            continue;
        }
        // extern declarations name symbols in the host ABI. Do not namespace-mangle
        // them: an imported module's C declarations must link to their exact C names.
        std::string generatedFunctionName = declaration->isExtern
            ? declaration->name : qualifiedName->second;
        if (!declaration->isExtern && qualifiedNameCounts[generatedFunctionName] > 1)
            generatedFunctionName += "$" + std::to_string(functionSymbol->id);
        FunctionBuilder builder(
            generatedFunctionName,
            declaration->isAsync
                ? makeType(
                    TypeKind::Task,
                    declaration->annotation.empty() ? "void" : declaration->annotation
                )
                : typeFromName(declaration->annotation, &semanticResult.model),
            declaration->isExtern,
            declaration->isAsync,
            result.diagnostics,
            semanticResult.model
        );

        builder.function.symbol = functionSymbol->id;
        builder.function.genericParameters = functionSymbol->genericParameters;
        builder.function.isGenericTemplate =
            !functionSymbol->genericParameters.empty();

        const std::vector<SymbolId> capturedSymbols = capturesForFunction(
            *declaration,
            semanticResult.model,
            functionParents,
            symbolOwners
        );
        for (SymbolId capturedSymbol : capturedSymbols) {
            const semantic::SymbolInfo* capturedInfo =
                semanticResult.model.find(capturedSymbol);
            if (!capturedInfo) continue;

            Parameter capture;
            capture.symbol = capturedSymbol;
            capture.name = capturedInfo->name;
            capture.type = typeFromName(
                capturedInfo->declaredType,
                &semanticResult.model
            );
            builder.function.captures.push_back(capture);

            const ValueId captureStorage = builder.emitValue(
                Opcode::Allocate,
                makeType(TypeKind::Pointer, "ptr"),
                {},
                capturedInfo->name + ".capture",
                declaration->location,
                capturedSymbol
            );
            builder.localStorage[capturedSymbol] = captureStorage;
        }

        const auto* parameterIds =
            semanticResult.model.parametersOf(*declaration);

        if (parameterIds != nullptr) {
            for (std::size_t index = 0;
                 index < declaration->parameters.size();
                 ++index) {
                const std::string& parameterText = declaration->parameters[index];
                const std::size_t separator = parameterText.find(':');
                const std::string parameterName = parameterText.substr(0, separator);
                std::string parameterType;

                if (separator != std::string::npos) {
                    parameterType = parameterText.substr(separator + 1);
                }
                if (parameterType.empty() &&
                    index < functionSymbol->parameterTypes.size()) {
                    parameterType = functionSymbol->parameterTypes[index];
                }

                SymbolId parameterSymbol = InvalidSymbol;

                if (index < parameterIds->size()) {
                    parameterSymbol = (*parameterIds)[index];
                }

                Parameter parameter;
                parameter.value = builder.newValue();
                parameter.symbol = parameterSymbol;
                parameter.name = parameterName;
                parameter.type = typeFromName(parameterType, &semanticResult.model);
                builder.function.parameters.push_back(parameter);

                if (!declaration->isExtern && parameterSymbol != InvalidSymbol) {
                    const ValueId slot = builder.emitValue(
                        Opcode::Allocate,
                        makeType(TypeKind::Pointer, "ptr"),
                        {},
                        parameterName,
                        declaration->location,
                        parameterSymbol
                    );

                    builder.localStorage[parameterSymbol] = slot;

                    builder.emit(
                        Opcode::Store,
                        InvalidValue,
                        typeFromName(parameterType, &semanticResult.model),
                        {slot, parameter.value},
                        parameterName,
                        declaration->location,
                        parameterSymbol
                    );
                }
            }
        }

        if (!declaration->isExtern) {
            builder.lowerStatements(declaration->body);

            if (!builder.isTerminated()) {
                Terminator implicitReturn;
                implicitReturn.kind = Terminator::Kind::Return;
                implicitReturn.location = declaration->location;
                if (declaration->isAsync) {
                    implicitReturn.value = builder.emitValue(
                        Opcode::TaskConstruct,
                        builder.function.returnType,
                        {},
                        {},
                        declaration->location
                    );
                }
                builder.terminate(implicitReturn);
            }
        }

        result.module.functions.push_back(std::move(builder.function));
    }

    FunctionBuilder initializer(
        "__argon_module_init",
        makeType(TypeKind::Void, "void"),
        false,
        false,
        result.diagnostics,
        semanticResult.model
    );

    bool hasInitializer = false;

    for (const auto& statement : program.statements) {
        if (!statement) {
            continue;
        }

        if (statement->kind == ast::Stmt::Kind::Function ||
            statement->kind == ast::Stmt::Kind::Struct ||
            statement->kind == ast::Stmt::Kind::Enum ||
            statement->kind == ast::Stmt::Kind::Type ||
            statement->kind == ast::Stmt::Kind::Import ||
            statement->kind == ast::Stmt::Kind::Export) {
            continue;
        }

        hasInitializer = true;
        initializer.lowerStatement(*statement);
    }

    if (hasInitializer) {
        if (!initializer.isTerminated()) {
            Terminator implicitReturn;
            implicitReturn.kind = Terminator::Kind::Return;
            initializer.terminate(implicitReturn);
        }

        result.module.functions.push_back(std::move(initializer.function));
    }

    Verifier verifier;
    const auto verificationDiagnostics = verifier.verify(result.module);

    result.diagnostics.insert(
        result.diagnostics.end(),
        verificationDiagnostics.begin(),
        verificationDiagnostics.end()
    );

    return result;
}

std::vector<Diagnostic> Verifier::verify(const Module& module) const {
    std::vector<Diagnostic> diagnostics;
    std::unordered_set<SymbolId> declaredFunctionSymbols;

    auto report = [&diagnostics](
        const std::string& message,
        SourceLocation location = {}
    ) {
        diagnostics.push_back({message, location});
    };

    for (const Function& function : module.functions) {
        if (function.symbol != InvalidSymbol &&
            !declaredFunctionSymbols.insert(function.symbol).second) {
            report(
                "Module contains multiple functions with the same semantic symbol ID"
            );
        }

        const std::string functionPrefix = "Function '" + function.name + "' ";

        if (function.name.empty()) {
            report("Module contains a function with an empty name");
        }

        std::unordered_set<ValueId> valueIds;
        std::unordered_set<SymbolId> parameterSymbols;

        for (const Parameter& parameter : function.parameters) {
            if (parameter.value == InvalidValue) {
                report(
                    functionPrefix + "has a parameter with an invalid value ID"
                );
                continue;
            }

            if (!valueIds.insert(parameter.value).second) {
                report(
                    functionPrefix + "has duplicate parameter or instruction value IDs"
                );
            }

            if (parameter.symbol != InvalidSymbol &&
                !parameterSymbols.insert(parameter.symbol).second) {
                report(
                    functionPrefix + "has duplicate semantic parameter symbol IDs"
                );
            }
        }

        if (function.external) {
            if (!function.blocks.empty()) {
                report(
                    functionPrefix + "is external but contains executable blocks"
                );
            }

            continue;
        }

        if (function.blocks.empty()) {
            report(functionPrefix + "has no entry block");
            continue;
        }

        std::unordered_set<BlockId> blockIds;

        for (std::size_t blockIndex = 0;
             blockIndex < function.blocks.size();
             ++blockIndex) {
            const BasicBlock& block = function.blocks[blockIndex];

            if (block.id == InvalidBlock || !blockIds.insert(block.id).second) {
                report(
                    functionPrefix + "has an invalid or duplicate basic-block ID"
                );
            }

            if (blockIndex == 0 && block.name.empty()) {
                report(functionPrefix + "has an unnamed entry block");
            }

            for (const Instruction& instruction : block.instructions) {
                const bool producesValue =
                    instruction.opcode == Opcode::Constant ||
                    instruction.opcode == Opcode::ArrayConstruct ||
                    instruction.opcode == Opcode::EnumConstruct ||
                    instruction.opcode == Opcode::TaskConstruct ||
                    instruction.opcode == Opcode::FunctionReference ||
                    instruction.opcode == Opcode::Allocate ||
                    instruction.opcode == Opcode::Load ||
                    instruction.opcode == Opcode::Unary ||
                    instruction.opcode == Opcode::Binary ||
                    ((instruction.opcode == Opcode::Call ||
                      instruction.opcode == Opcode::IndirectCall) &&
                     instruction.type.kind != TypeKind::Void) ||
                    instruction.opcode == Opcode::GetMember ||
                    instruction.opcode == Opcode::GetIndex ||
                    instruction.opcode == Opcode::IteratorBegin ||
                    instruction.opcode == Opcode::IteratorHasNext ||
                    instruction.opcode == Opcode::IteratorNext ||
                    (instruction.opcode == Opcode::TaskGet &&
                     instruction.type.kind != TypeKind::Void);

                if (producesValue && instruction.result == InvalidValue) {
                    report(
                        "Value-producing instruction in block '" +
                            block.name + "' has no result ID",
                        instruction.location
                    );
                } else if (!producesValue && instruction.result != InvalidValue) {
                    report(
                        "Side-effect instruction in block '" + block.name +
                            "' must not define a result ID",
                        instruction.location
                    );
                } else if (instruction.result != InvalidValue &&
                           !valueIds.insert(instruction.result).second) {
                    report(
                        functionPrefix + "has duplicate parameter or instruction value IDs",
                        instruction.location
                    );
                }

                if (producesValue && instruction.type.kind == TypeKind::Void) {
                    report(
                        "Value-producing instruction in block '" + block.name +
                            "' has void type",
                        instruction.location
                    );
                }

                const std::size_t operandCount = instruction.operands.size();
                bool validArity = true;

                switch (instruction.opcode) {
                case Opcode::Constant:
                case Opcode::FunctionReference:
                case Opcode::Allocate:
                    validArity = operandCount == 0;
                    break;

                case Opcode::ArrayConstruct:
                case Opcode::EnumConstruct:
                    validArity = true;
                    break;

                case Opcode::TaskConstruct:
                    validArity = operandCount <= 1;
                    break;

                case Opcode::TaskGet:
                    validArity = operandCount == 1;
                    break;

                case Opcode::Load:
                case Opcode::Unary:
                case Opcode::IteratorBegin:
                case Opcode::IteratorHasNext:
                case Opcode::IteratorNext:
                case Opcode::GetMember:
                    validArity = operandCount == 1;
                    break;

                case Opcode::Store:
                case Opcode::Binary:
                case Opcode::GetIndex:
                case Opcode::SetMember:
                    validArity = operandCount == 2;
                    break;

                case Opcode::SetIndex:
                    validArity = operandCount == 3;
                    break;

                case Opcode::Call:
                    validArity = true;
                    break;

                case Opcode::IndirectCall:
                    validArity = operandCount >= 1;
                    break;
                }

                if (!validArity) {
                    report(
                        "Instruction '" + std::string(opcodeName(instruction.opcode)) +
                            "' in block '" + block.name +
                            "' has an invalid operand count",
                        instruction.location
                    );
                }
            }

            if (block.terminator.kind == Terminator::Kind::None) {
                report(
                    "Basic block '" + block.name + "' in " +
                        functionPrefix + "has no terminator"
                );
            } else if (
                block.terminator.kind != Terminator::Kind::Branch &&
                block.terminator.kind != Terminator::Kind::ConditionalBranch &&
                block.terminator.kind != Terminator::Kind::Return &&
                block.terminator.kind != Terminator::Kind::Unreachable
            ) {
                report(
                    "Basic block '" + block.name +
                        "' has an invalid terminator kind",
                    block.terminator.location
                );
            }
        }

        for (const BasicBlock& block : function.blocks) {
            for (const Instruction& instruction : block.instructions) {
                for (const ValueId operand : instruction.operands) {
                    if (operand == InvalidValue || valueIds.find(operand) == valueIds.end()) {
                        report(
                            "Instruction in block '" + block.name +
                                "' references an undefined value ID",
                            instruction.location
                        );
                    }
                }
            }

            const Terminator& terminator = block.terminator;

            if (terminator.kind == Terminator::Kind::Branch &&
                (terminator.second != InvalidBlock ||
                 terminator.condition != InvalidValue ||
                 terminator.value != InvalidValue)) {
                report(
                    "Branch terminator in block '" + block.name +
                        "' contains fields that are not valid for an unconditional branch",
                    terminator.location
                );
            }

            if (terminator.kind == Terminator::Kind::ConditionalBranch &&
                terminator.value != InvalidValue) {
                report(
                    "Conditional branch in block '" + block.name +
                        "' contains an unexpected return value",
                    terminator.location
                );
            }

            if (terminator.kind == Terminator::Kind::Return &&
                (terminator.first != InvalidBlock ||
                 terminator.second != InvalidBlock ||
                 terminator.condition != InvalidValue)) {
                report(
                    "Return terminator in block '" + block.name +
                        "' contains unexpected control-flow fields",
                    terminator.location
                );
            }

            if (terminator.kind == Terminator::Kind::Unreachable &&
                (terminator.first != InvalidBlock ||
                 terminator.second != InvalidBlock ||
                 terminator.condition != InvalidValue ||
                 terminator.value != InvalidValue)) {
                report(
                    "Unreachable terminator in block '" + block.name +
                        "' must not contain operands or branch targets",
                    terminator.location
                );
            }

            if (terminator.kind == Terminator::Kind::Branch ||
                terminator.kind == Terminator::Kind::ConditionalBranch) {
                if (terminator.first == InvalidBlock ||
                    blockIds.find(terminator.first) == blockIds.end()) {
                    report(
                        "Basic block '" + block.name +
                            "' branches to a missing or invalid block",
                        terminator.location
                    );
                }
            }

            if (terminator.kind == Terminator::Kind::ConditionalBranch) {
                if (terminator.second == InvalidBlock ||
                    blockIds.find(terminator.second) == blockIds.end()) {
                    report(
                        "Basic block '" + block.name +
                            "' has a conditional edge to a missing or invalid block",
                        terminator.location
                    );
                }

                if (terminator.condition == InvalidValue ||
                    valueIds.find(terminator.condition) == valueIds.end()) {
                    report(
                        "Conditional branch in block '" + block.name +
                            "' references an undefined condition value",
                        terminator.location
                    );
                }
            }

            if (terminator.kind == Terminator::Kind::Return &&
                terminator.value != InvalidValue &&
                valueIds.find(terminator.value) == valueIds.end()) {
                report(
                    "Return in block '" + block.name +
                        "' references an undefined value",
                    terminator.location
                );
            }
        }

        struct DefinitionSite {
            BlockId block{InvalidBlock};
            std::size_t instructionIndex{0};
            bool parameter{false};
        };

        std::unordered_map<ValueId, DefinitionSite> definitions;
        std::unordered_map<BlockId, std::size_t> blockIndices;

        for (std::size_t index = 0; index < function.blocks.size(); ++index) {
            blockIndices.emplace(function.blocks[index].id, index);
        }

        for (const Parameter& parameter : function.parameters) {
            if (parameter.value != InvalidValue) {
                definitions.emplace(parameter.value, DefinitionSite{InvalidBlock, 0, true});
            }
        }

        for (const BasicBlock& block : function.blocks) {
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const Instruction& instruction = block.instructions[index];
                if (instruction.result != InvalidValue) {
                    definitions.emplace(
                        instruction.result,
                        DefinitionSite{block.id, index, false}
                    );
                }
            }
        }

        std::unordered_map<BlockId, std::unordered_set<BlockId>> predecessors;
        for (const BasicBlock& block : function.blocks) {
            const Terminator& terminator = block.terminator;
            if (terminator.kind == Terminator::Kind::Branch ||
                terminator.kind == Terminator::Kind::ConditionalBranch) {
                if (blockIndices.find(terminator.first) != blockIndices.end()) {
                    predecessors[terminator.first].insert(block.id);
                }
            }
            if (terminator.kind == Terminator::Kind::ConditionalBranch &&
                blockIndices.find(terminator.second) != blockIndices.end()) {
                predecessors[terminator.second].insert(block.id);
            }
        }

        const BlockId entryBlock = function.blocks.front().id;
        std::unordered_set<BlockId> reachableBlocks;
        std::vector<BlockId> pendingBlocks{entryBlock};

        while (!pendingBlocks.empty()) {
            const BlockId current = pendingBlocks.back();
            pendingBlocks.pop_back();
            if (!reachableBlocks.insert(current).second) {
                continue;
            }

            const auto blockIndex = blockIndices.find(current);
            if (blockIndex == blockIndices.end()) {
                continue;
            }

            const Terminator& terminator =
                function.blocks[blockIndex->second].terminator;
            if (terminator.kind == Terminator::Kind::Branch ||
                terminator.kind == Terminator::Kind::ConditionalBranch) {
                if (blockIndices.find(terminator.first) != blockIndices.end()) {
                    pendingBlocks.push_back(terminator.first);
                }
            }
            if (terminator.kind == Terminator::Kind::ConditionalBranch &&
                blockIndices.find(terminator.second) != blockIndices.end()) {
                pendingBlocks.push_back(terminator.second);
            }
        }

        std::unordered_map<BlockId, std::unordered_set<BlockId>> dominators;
        for (const BlockId blockId : reachableBlocks) {
            if (blockId == entryBlock) {
                dominators[blockId].insert(entryBlock);
            } else {
                dominators[blockId] = reachableBlocks;
            }
        }

        bool dominatorsChanged = true;
        while (dominatorsChanged) {
            dominatorsChanged = false;
            for (const BlockId blockId : reachableBlocks) {
                if (blockId == entryBlock) {
                    continue;
                }

                std::unordered_set<BlockId> nextDominators;
                bool hasReachablePredecessor = false;
                const auto predecessorSet = predecessors.find(blockId);
                if (predecessorSet != predecessors.end()) {
                    for (const BlockId predecessor : predecessorSet->second) {
                        if (reachableBlocks.find(predecessor) == reachableBlocks.end()) {
                            continue;
                        }
                        if (!hasReachablePredecessor) {
                            nextDominators = dominators[predecessor];
                            hasReachablePredecessor = true;
                        } else {
                            for (auto iterator = nextDominators.begin();
                                 iterator != nextDominators.end();) {
                                if (dominators[predecessor].find(*iterator) ==
                                    dominators[predecessor].end()) {
                                    iterator = nextDominators.erase(iterator);
                                } else {
                                    ++iterator;
                                }
                            }
                        }
                    }
                }
                if (!hasReachablePredecessor) {
                    nextDominators.clear();
                }
                nextDominators.insert(blockId);
                if (nextDominators != dominators[blockId]) {
                    dominators[blockId] = std::move(nextDominators);
                    dominatorsChanged = true;
                }
            }
        }

        auto verifyUse = [&](
            ValueId value,
            BlockId useBlock,
            std::size_t useIndex,
            SourceLocation location,
            const std::string& description
        ) {
            const auto definition = definitions.find(value);
            if (value == InvalidValue || definition == definitions.end() ||
                definition->second.parameter) {
                return;
            }
            if (definition->second.block == useBlock) {
                if (definition->second.instructionIndex >= useIndex) {
                    report(description + " uses a value before its definition", location);
                }
                return;
            }
            if (reachableBlocks.find(useBlock) == reachableBlocks.end()) {
                return;
            }
            const auto useDominators = dominators.find(useBlock);
            if (useDominators == dominators.end() ||
                useDominators->second.find(definition->second.block) ==
                    useDominators->second.end()) {
                report(
                    description + " uses a value that does not dominate this block",
                    location
                );
            }
        };

        for (const BasicBlock& block : function.blocks) {
            for (std::size_t index = 0; index < block.instructions.size(); ++index) {
                const Instruction& instruction = block.instructions[index];
                for (const ValueId operand : instruction.operands) {
                    verifyUse(
                        operand,
                        block.id,
                        index,
                        instruction.location,
                        "Instruction in block '" + block.name + "'"
                    );
                }
            }

            const Terminator& terminator = block.terminator;
            if (terminator.kind == Terminator::Kind::ConditionalBranch) {
                verifyUse(
                    terminator.condition,
                    block.id,
                    block.instructions.size(),
                    terminator.location,
                    "Conditional branch in block '" + block.name + "'"
                );
            }
            if (terminator.kind == Terminator::Kind::Return &&
                terminator.value != InvalidValue) {
                verifyUse(
                    terminator.value,
                    block.id,
                    block.instructions.size(),
                    terminator.location,
                    "Return in block '" + block.name + "'"
                );
            }
        }
    }

    return diagnostics;
}

const char* opcodeName(Opcode opcode) noexcept {
    switch (opcode) {
    case Opcode::Constant:
        return "constant";
    case Opcode::ArrayConstruct:
        return "array_construct";
    case Opcode::EnumConstruct:
        return "enum_construct";
    case Opcode::TaskConstruct:
        return "task_construct";
    case Opcode::TaskGet:
        return "task_get";
    case Opcode::FunctionReference:
        return "function_ref";
    case Opcode::Allocate:
        return "alloca";
    case Opcode::Load:
        return "load";
    case Opcode::Store:
        return "store";
    case Opcode::Unary:
        return "unary";
    case Opcode::Binary:
        return "binary";
    case Opcode::Call:
        return "call";
    case Opcode::IndirectCall:
        return "call_indirect";
    case Opcode::GetMember:
        return "get_member";
    case Opcode::SetMember:
        return "set_member";
    case Opcode::GetIndex:
        return "get_index";
    case Opcode::SetIndex:
        return "set_index";
    case Opcode::IteratorBegin:
        return "iterator_begin";
    case Opcode::IteratorHasNext:
        return "iterator_has_next";
    case Opcode::IteratorNext:
        return "iterator_next";
    }

    return "unknown";
}

const char* typeKindName(TypeKind kind) noexcept {
    switch (kind) {
    case TypeKind::Void:
        return "void";
    case TypeKind::Bool:
        return "bool";
    case TypeKind::Int:
        return "integer";
    case TypeKind::Float:
        return "floating";
    case TypeKind::String:
        return "string";
    case TypeKind::Array:
        return "array";
    case TypeKind::Null:
        return "null";
    case TypeKind::Pointer:
        return "pointer";
    case TypeKind::Iterator:
        return "iterator";
    case TypeKind::Task:
        return "task";
    case TypeKind::Aggregate:
        return "aggregate";
    case TypeKind::Enum:
        return "enum";
    case TypeKind::Unknown:
        return "unknown";
    }

    return "unknown";
}

} // namespace argonc::ir
