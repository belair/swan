#include "basicc/thir/THIR.hpp"
#include "basicc/driver/PassManager.hpp"
#include "basicc/pipeline/PipelinePlan.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace basicc::thir {
namespace {
bool parseInteger(const std::string& text, std::int64_t& value) {
    if (text.empty()) return false;
    const char* begin = text.data();
    const auto parsed = std::from_chars(begin, begin + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == begin + text.size();
}

bool parseFloating(const std::string& text, double& value) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), value,
        std::chars_format::general);
    return parsed.ec == std::errc{} &&
           parsed.ptr == text.data() + text.size() &&
           std::isfinite(value);
}

bool formatFloating(double value, std::string& text) {
    if (!std::isfinite(value)) return false;
    char buffer[64];
    const auto formatted = std::to_chars(
        buffer, buffer + sizeof(buffer), value, std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (formatted.ec != std::errc{}) return false;
    text.assign(buffer, formatted.ptr);
    return true;
}

bool foldInteger(const std::string& op, std::int64_t lhs,
                 std::int64_t rhs, std::int64_t& out) {
    if (op == "+") {
        if ((rhs > 0 && lhs > INT64_MAX - rhs) ||
            (rhs < 0 && lhs < INT64_MIN - rhs)) return false;
        out = lhs + rhs; return true;
    }
    if (op == "-") {
        if ((rhs < 0 && lhs > INT64_MAX + rhs) ||
            (rhs > 0 && lhs < INT64_MIN + rhs)) return false;
        out = lhs - rhs; return true;
    }
    if (op == "*") return !__builtin_mul_overflow(lhs, rhs, &out);
    if (op == "/" || op == "%") {
        if (rhs == 0 || (lhs == INT64_MIN && rhs == -1)) return false;
        out = op == "/" ? lhs / rhs : lhs % rhs; return true;
    }
    return false;
}

bool compareInteger(const std::string& op, std::int64_t lhs,
                    std::int64_t rhs, bool& out) {
    if (op == "==") out = lhs == rhs;
    else if (op == "!=") out = lhs != rhs;
    else if (op == "<") out = lhs < rhs;
    else if (op == "<=") out = lhs <= rhs;
    else if (op == ">") out = lhs > rhs;
    else if (op == ">=") out = lhs >= rhs;
    else return false;
    return true;
}

bool foldBoolean(const std::string& op, bool lhs, bool rhs, bool& out) {
    if (op == "&&") out = lhs && rhs;
    else if (op == "||") out = lhs || rhs;
    else if (op == "==") out = lhs == rhs;
    else if (op == "!=") out = lhs != rhs;
    else return false;
    return true;
}

pipeline::StageResult completedPass(const char* name) {
    pipeline::StageResult result;
    result.state = pipeline::StageState::Implemented;
    result.stage = name;
    return result;
}

std::vector<Diagnostic> verifyStructure(const Module& module) {
    std::vector<Diagnostic> errors;
    if (module.root == hir::InvalidNode || module.root != module.source.root)
        errors.push_back({"THIR root does not match source HIR", {}});
    for (const auto& error : hir::Verifier::verify(module.source))
        errors.push_back({error.message, error.location});
    if (module.nodes.size() != module.source.nodes.size()) {
        errors.push_back({"THIR node count does not match source HIR", {}});
        return errors;
    }
    for (std::size_t i = 0; i < module.nodes.size(); ++i) {
        const auto& typed = module.nodes[i];
        const auto& source = module.source.nodes[i];
        if (typed.id != source.id || typed.id != static_cast<hir::NodeId>(i + 1))
            errors.push_back({"THIR node identity does not match source HIR", source.location});
        if (typed.hasType && typed.type.spelling.empty())
            errors.push_back({"THIR typed node has an empty type spelling", source.location});
        if (typed.hasConstantValue && !typed.hasType)
            errors.push_back({"THIR constant fact has no resolved type", source.location});
        if (typed.hasConstantValue && typed.hasType) {
            bool validConstant = false;
            if (typed.type.category == TypeCategory::Integer) {
                std::int64_t value = 0;
                validConstant = parseInteger(typed.constantValue, value);
            } else if (typed.type.category == TypeCategory::Boolean) {
                validConstant = typed.constantValue == "true" ||
                                typed.constantValue == "false";
            } else if (typed.type.category == TypeCategory::Floating) {
                double value = 0.0;
                validConstant = parseFloating(typed.constantValue, value);
            } else if (typed.type.category == TypeCategory::String) {
                validConstant = true;
            }
            if (!validConstant)
                errors.push_back({"THIR constant fact is invalid for its resolved type",
                                  source.location});
        }
        if (typed.hasConstantLoopCondition) {
            if (source.kind != hir::NodeKind::While ||
                source.condition == hir::InvalidNode ||
                static_cast<std::size_t>(source.condition) > module.nodes.size()) {
                errors.push_back({"THIR constant-loop fact is attached to an invalid loop",
                                  source.location});
            } else {
                const TypedNode& condition = module.nodes[
                    static_cast<std::size_t>(source.condition) - 1];
                if (!condition.hasConstantValue || !condition.hasType ||
                    condition.type.category != TypeCategory::Boolean ||
                    typed.constantLoopCondition != (condition.constantValue == "true")) {
                    errors.push_back({"THIR constant-loop fact disagrees with its condition",
                                      source.location});
                }
            }
        }
        if (typed.hasConstantBranch) {
            if (source.kind != hir::NodeKind::If ||
                source.condition == hir::InvalidNode ||
                static_cast<std::size_t>(source.condition) > module.nodes.size()) {
                errors.push_back({"THIR branch fact is attached to an invalid branch",
                                  source.location});
            } else {
                const TypedNode& condition = module.nodes[
                    static_cast<std::size_t>(source.condition) - 1];
                if (!condition.hasConstantValue || !condition.hasType ||
                    condition.type.category != TypeCategory::Boolean ||
                    typed.constantBranchTaken != (condition.constantValue == "true")) {
                    errors.push_back({"THIR constant branch fact disagrees with its condition",
                                      source.location});
                }
            }
        }
        if (typed.negateIdentityReplacement) {
            bool validNegation = typed.hasIdentityReplacement &&
                source.kind == hir::NodeKind::Binary &&
                (source.value == "==" || source.value == "!=") &&
                !typed.hasSymbol && typed.hasType &&
                typed.type.category == TypeCategory::Boolean &&
                source.left != hir::InvalidNode && source.right != hir::InvalidNode &&
                static_cast<std::size_t>(source.left) <= module.nodes.size() &&
                static_cast<std::size_t>(source.right) <= module.nodes.size();
            if (validNegation) {
                const TypedNode& lhs = module.nodes[
                    static_cast<std::size_t>(source.left) - 1];
                const TypedNode& rhs = module.nodes[
                    static_cast<std::size_t>(source.right) - 1];
                if (rhs.hasConstantValue && rhs.hasType &&
                    rhs.type.category == TypeCategory::Boolean &&
                    ((source.value == "==" && rhs.constantValue == "false") ||
                     (source.value == "!=" && rhs.constantValue == "true"))) {
                    validNegation = typed.identityReplacement == source.left;
                } else if (lhs.hasConstantValue && lhs.hasType &&
                           lhs.type.category == TypeCategory::Boolean &&
                           ((source.value == "==" && lhs.constantValue == "false") ||
                            (source.value == "!=" && lhs.constantValue == "true"))) {
                    validNegation = typed.identityReplacement == source.right;
                } else {
                    validNegation = false;
                }
            }
            if (!validNegation)
                errors.push_back({"THIR negating identity rewrite is not a valid built-in boolean comparison",
                                  source.location});
        }
        if (typed.hasIdentityReplacement) {
            bool validReplacement = false;
            if (source.kind == hir::NodeKind::Binary) {
                validReplacement = typed.identityReplacement == source.left ||
                    typed.identityReplacement == source.right;
            } else if (source.kind == hir::NodeKind::Unary &&
                       source.value == "+" && !typed.hasSymbol && typed.hasType &&
                       (typed.type.category == TypeCategory::Integer ||
                        typed.type.category == TypeCategory::Floating)) {
                validReplacement = typed.identityReplacement == source.left ||
                    typed.identityReplacement == source.right;
            } else if (source.kind == hir::NodeKind::Unary &&
                       (source.value == "!" || source.value == "not") &&
                       !typed.hasSymbol && typed.hasType &&
                       typed.type.category == TypeCategory::Boolean) {
                const hir::NodeId innerId = source.left != hir::InvalidNode
                    ? source.left : source.right;
                const hir::Node* inner = module.source.get(innerId);
                const TypedNode* typedInner = module.get(innerId);
                validReplacement = inner && inner->kind == hir::NodeKind::Unary &&
                    (inner->value == "!" || inner->value == "not") &&
                    typedInner && !typedInner->hasSymbol && typedInner->hasType &&
                    typedInner->type.category == TypeCategory::Boolean &&
                    (typed.identityReplacement == inner->left ||
                     typed.identityReplacement == inner->right);
            }
            if (!validReplacement || typed.identityReplacement == hir::InvalidNode ||
                static_cast<std::size_t>(typed.identityReplacement) > module.nodes.size()) {
                errors.push_back({"THIR identity rewrite does not reference a valid operand",
                                  source.location});
            } else {
                const TypedNode& replacement = module.nodes[
                    static_cast<std::size_t>(typed.identityReplacement) - 1];
                if (!typed.hasType || !replacement.hasType ||
                    typed.type.category != replacement.type.category) {
                    errors.push_back({"THIR identity rewrite changes the expression type",
                                      source.location});
                }
            }
        }
    }
    return errors;
}
} // namespace

OptimizationResult Optimizer::run(Module& module, bool verifyInput) {
    OptimizationResult result;
    if (verifyInput) {
        result.diagnostics = verifyStructure(module);
        if (!result.diagnostics.empty()) return result;
    }
    if (module.nodes.size() != module.source.nodes.size()) {
        result.diagnostics.push_back({"THIR optimizer requires a one-to-one typed HIR mapping", {}});
        return result;
    }

    auto pass1 = [&]() -> pipeline::StageResult {
    // Pass 1: seed typed integer and boolean literal facts.
    ++result.statistics.passesExecuted;
    for (std::size_t i = 0; i < module.nodes.size(); ++i) {
        auto& typed = module.nodes[i];
        const auto& node = module.source.nodes[i];
        ++result.statistics.nodesVisited;
        if (!typed.hasType) continue;
        if (node.kind == hir::NodeKind::Integer &&
            typed.type.category == TypeCategory::Integer) {
            std::int64_t value = 0;
            if (parseInteger(node.value, value)) {
                typed.constantValue = std::to_string(value);
                typed.hasConstantValue = true;
                ++result.statistics.integerConstantsDiscovered;
            }
        } else if (node.kind == hir::NodeKind::Boolean &&
                   typed.type.category == TypeCategory::Boolean &&
                   (node.value == "true" || node.value == "false")) {
            typed.constantValue = node.value;
            typed.hasConstantValue = true;
            ++result.statistics.booleanConstantsDiscovered;
        } else if (node.kind == hir::NodeKind::Float &&
                   typed.type.category == TypeCategory::Floating) {
            double value = 0.0;
            std::string normalized;
            if (parseFloating(node.value, value) &&
                formatFloating(value, normalized)) {
                typed.constantValue = std::move(normalized);
                typed.hasConstantValue = true;
                ++result.statistics.floatingConstantsDiscovered;
            }
        }
    }

    return completedPass("THIR literal constant discovery");
    };

    auto pass2 = [&]() -> pipeline::StageResult {
    // Pass 2: checked typed unary negation.
    ++result.statistics.passesExecuted;
    for (std::size_t i = module.nodes.size(); i-- > 0;) {
        const auto& node = module.source.nodes[i];
        auto& typed = module.nodes[i];
        if (node.kind != hir::NodeKind::Unary || node.value != "-" ||
            typed.hasSymbol || !typed.hasType ||
            typed.type.category != TypeCategory::Integer) continue;
        const hir::NodeId operandId = node.left != hir::InvalidNode ? node.left : node.right;
        if (operandId == hir::InvalidNode ||
            static_cast<std::size_t>(operandId) > module.nodes.size()) continue;
        const auto& operand = module.nodes[static_cast<std::size_t>(operandId) - 1];
        if (!operand.hasConstantValue || !operand.hasType ||
            operand.type.category != TypeCategory::Integer) continue;
        std::int64_t value = 0;
        if (!parseInteger(operand.constantValue, value) || value == INT64_MIN) continue;
        typed.constantValue = std::to_string(-value);
        typed.hasConstantValue = true;
        ++result.statistics.unaryExpressionsFolded;
    }

    return completedPass("THIR checked unary folding");
    };

    auto pass3 = [&]() -> pipeline::StageResult {
    // Pass 3: checked integer arithmetic and comparisons. Resolved overloads
    // are represented by symbols and are never folded as built-in operators.
    ++result.statistics.passesExecuted;
    for (std::size_t i = module.nodes.size(); i-- > 0;) {
        const auto& node = module.source.nodes[i];
        auto& typed = module.nodes[i];
        if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
            node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
            static_cast<std::size_t>(node.left) > module.nodes.size() ||
            static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
        const auto& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
        const auto& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
        if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
            !lhs.hasType || !rhs.hasType) continue;

        if (lhs.type.category == TypeCategory::Integer &&
            rhs.type.category == TypeCategory::Integer) {
            std::int64_t left = 0, right = 0, value = 0;
            if (!parseInteger(lhs.constantValue, left) ||
                !parseInteger(rhs.constantValue, right)) continue;
            if (typed.hasType && typed.type.category == TypeCategory::Boolean) {
                bool folded = false;
                if (!compareInteger(node.value, left, right, folded)) continue;
                typed.constantValue = folded ? "true" : "false";
            } else if (typed.hasType && typed.type.category == TypeCategory::Integer) {
                if (!foldInteger(node.value, left, right, value)) continue;
                typed.constantValue = std::to_string(value);
            } else continue;
            typed.hasConstantValue = true;
            ++result.statistics.binaryExpressionsFolded;
        } else if (lhs.type.category == TypeCategory::Boolean &&
                   rhs.type.category == TypeCategory::Boolean &&
                   typed.hasType && typed.type.category == TypeCategory::Boolean) {
            bool folded = false;
            if (!foldBoolean(node.value, lhs.constantValue == "true",
                             rhs.constantValue == "true", folded)) continue;
            typed.constantValue = folded ? "true" : "false";
            typed.hasConstantValue = true;
            ++result.statistics.binaryExpressionsFolded;
        }
    }

    return completedPass("THIR checked binary folding");
    };

    auto pass4 = [&]() -> pipeline::StageResult {
    // Pass 4: propagate constants from immutable scalar bindings to reads.
    // Symbol IDs distinguish shadowed names; mutable variables and write
    // targets are never replaced.
    ++result.statistics.passesExecuted;
    struct ImmutableConstant {
        TypeCategory category{TypeCategory::Unknown};
        std::string value;
    };
    std::vector<hir::NodeId> parents(module.source.nodes.size() + 1, hir::InvalidNode);
    std::vector<bool> patternNodes(module.source.nodes.size() + 1, false);
    for (const hir::Node& node : module.source.nodes) {
        for (hir::NodeId child : node.children)
            if (child != hir::InvalidNode &&
                static_cast<std::size_t>(child) < parents.size())
                parents[child] = node.id;
        for (hir::NodeId child : node.alternative)
            if (child != hir::InvalidNode &&
                static_cast<std::size_t>(child) < parents.size())
                parents[child] = node.id;
        if (node.pattern != hir::InvalidNode &&
            static_cast<std::size_t>(node.pattern) < patternNodes.size()) {
            std::vector<hir::NodeId> pending{node.pattern};
            while (!pending.empty()) {
                const hir::NodeId pattern = pending.back();
                pending.pop_back();
                if (pattern == hir::InvalidNode ||
                    static_cast<std::size_t>(pattern) >= patternNodes.size() ||
                    patternNodes[pattern]) continue;
                patternNodes[pattern] = true;
                const hir::Node* patternNode = module.source.get(pattern);
                if (!patternNode) continue;
                pending.insert(pending.end(), patternNode->children.begin(),
                               patternNode->children.end());
                pending.insert(pending.end(), patternNode->alternative.begin(),
                               patternNode->alternative.end());
            }
        }
    }

    for (std::size_t iteration = 0; iteration < module.nodes.size(); ++iteration) {
        std::unordered_map<semantic::SymbolId, ImmutableConstant> immutableConstants;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& declaration = module.source.nodes[i];
            const TypedNode& typedDeclaration = module.nodes[i];
            if (declaration.kind != hir::NodeKind::Variable ||
                !typedDeclaration.hasSymbol || typedDeclaration.isMutable ||
                declaration.expression == hir::InvalidNode ||
                static_cast<std::size_t>(declaration.expression) > module.nodes.size())
                continue;
            const TypedNode& initializer =
                module.nodes[static_cast<std::size_t>(declaration.expression) - 1];
            if (!initializer.hasConstantValue || !initializer.hasType) continue;
            immutableConstants[typedDeclaration.symbol] = {
                initializer.type.category, initializer.constantValue
            };
        }

        bool changed = false;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Identifier || !typed.hasSymbol ||
                typed.hasConstantValue || patternNodes[node.id]) continue;
            if (parents[node.id] != hir::InvalidNode) {
                const hir::Node* parent = module.source.get(parents[node.id]);
                if (parent && parent->kind == hir::NodeKind::Assignment &&
                    parent->left == node.id) continue;
            }
            const auto constant = immutableConstants.find(typed.symbol);
            if (constant == immutableConstants.end() || !typed.hasType ||
                typed.type.category != constant->second.category) continue;
            typed.constantValue = constant->second.value;
            typed.hasConstantValue = true;
            ++result.statistics.immutableBindingsPropagated;
            changed = true;
        }
        if (!changed) break;
    }

    return completedPass("THIR immutable binding propagation");
    };

    auto pass5 = [&]() -> pipeline::StageResult {
    // Pass 5: fold expressions that became constant through immutable reads.
    ++result.statistics.passesExecuted;
    for (std::size_t i = module.nodes.size(); i-- > 0;) {
        const hir::Node& node = module.source.nodes[i];
        TypedNode& typed = module.nodes[i];
        if (typed.hasConstantValue) continue;
        if (node.kind == hir::NodeKind::Unary && node.value == "-" &&
            !typed.hasSymbol && typed.hasType &&
            typed.type.category == TypeCategory::Integer) {
            const hir::NodeId operandId = node.left != hir::InvalidNode
                ? node.left : node.right;
            if (operandId != hir::InvalidNode &&
                static_cast<std::size_t>(operandId) <= module.nodes.size()) {
                const TypedNode& operand =
                    module.nodes[static_cast<std::size_t>(operandId) - 1];
                std::int64_t value = 0;
                if (operand.hasConstantValue && operand.hasType &&
                    operand.type.category == TypeCategory::Integer &&
                    parseInteger(operand.constantValue, value) && value != INT64_MIN) {
                    typed.constantValue = std::to_string(-value);
                    typed.hasConstantValue = true;
                    ++result.statistics.unaryExpressionsFolded;
                }
            }
        }
        if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
            node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
            static_cast<std::size_t>(node.left) > module.nodes.size() ||
            static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
        const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
        const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
        if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
            !lhs.hasType || !rhs.hasType) continue;
        if (lhs.type.category == TypeCategory::Integer &&
            rhs.type.category == TypeCategory::Integer) {
            std::int64_t left = 0, right = 0, value = 0;
            if (!parseInteger(lhs.constantValue, left) ||
                !parseInteger(rhs.constantValue, right)) continue;
            if (typed.hasType && typed.type.category == TypeCategory::Boolean) {
                bool folded = false;
                if (!compareInteger(node.value, left, right, folded)) continue;
                typed.constantValue = folded ? "true" : "false";
            } else if (typed.hasType && typed.type.category == TypeCategory::Integer) {
                if (!foldInteger(node.value, left, right, value)) continue;
                typed.constantValue = std::to_string(value);
            } else continue;
            typed.hasConstantValue = true;
            ++result.statistics.binaryExpressionsFolded;
        } else if (lhs.type.category == TypeCategory::Boolean &&
                   rhs.type.category == TypeCategory::Boolean &&
                   typed.hasType && typed.type.category == TypeCategory::Boolean) {
            bool folded = false;
            if (!foldBoolean(node.value, lhs.constantValue == "true",
                             rhs.constantValue == "true", folded)) continue;
            typed.constantValue = folded ? "true" : "false";
            typed.hasConstantValue = true;
            ++result.statistics.binaryExpressionsFolded;
        }
    }

    return completedPass("THIR post-propagation folding");
    };

    auto pass6 = [&]() -> pipeline::StageResult {
    // Pass 6: expose constant branch decisions without mutating source CFG.
    ++result.statistics.passesExecuted;
    for (std::size_t i = 0; i < module.nodes.size(); ++i) {
        const auto& node = module.source.nodes[i];
        auto& typed = module.nodes[i];
        if (node.kind != hir::NodeKind::If || node.condition == hir::InvalidNode ||
            static_cast<std::size_t>(node.condition) > module.nodes.size()) continue;
        const auto& condition = module.nodes[static_cast<std::size_t>(node.condition) - 1];
        if (!condition.hasConstantValue || !condition.hasType ||
            condition.type.category != TypeCategory::Boolean) continue;
        typed.hasConstantBranch = true;
        typed.constantBranchTaken = condition.constantValue == "true";
        ++result.statistics.constantBranchesIdentified;
    }

    return completedPass("THIR constant branch analysis");
    };

    auto pass7 = [&]() -> pipeline::StageResult {
        // Pass 7: eliminate typed integer identities without dropping or
        // duplicating evaluation of the non-constant operand.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                !typed.hasType || typed.type.category != TypeCategory::Integer ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::Integer ||
                rhs.type.category != TypeCategory::Integer) continue;
            std::int64_t left = 0, right = 0;
            const bool leftConstant = lhs.hasConstantValue &&
                parseInteger(lhs.constantValue, left);
            const bool rightConstant = rhs.hasConstantValue &&
                parseInteger(rhs.constantValue, right);
            hir::NodeId replacement = hir::InvalidNode;
            if (node.value == "+" && rightConstant && right == 0)
                replacement = node.left;
            else if (node.value == "+" && leftConstant && left == 0)
                replacement = node.right;
            else if (node.value == "-" && rightConstant && right == 0)
                replacement = node.left;
            else if (node.value == "*" && rightConstant && right == 1)
                replacement = node.left;
            else if (node.value == "*" && leftConstant && left == 1)
                replacement = node.right;
            else if (node.value == "/" && rightConstant && right == 1)
                replacement = node.left;
            if (replacement == hir::InvalidNode) continue;
            typed.hasIdentityReplacement = true;
            typed.identityReplacement = replacement;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR typed integer identity elimination");
    };

    auto pass8 = [&]() -> pipeline::StageResult {
        // Pass 8: simplify boolean identities. Only identities that preserve
        // evaluation of the non-constant operand are selected.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                !typed.hasType || typed.type.category != TypeCategory::Boolean ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::Boolean ||
                rhs.type.category != TypeCategory::Boolean) continue;
            hir::NodeId replacement = hir::InvalidNode;
            if (node.value == "&&") {
                if (lhs.hasConstantValue && lhs.constantValue == "true")
                    replacement = node.right;
                else if (rhs.hasConstantValue && rhs.constantValue == "true")
                    replacement = node.left;
            } else if (node.value == "||") {
                if (lhs.hasConstantValue && lhs.constantValue == "false")
                    replacement = node.right;
                else if (rhs.hasConstantValue && rhs.constantValue == "false")
                    replacement = node.left;
            }
            if (replacement == hir::InvalidNode) continue;
            typed.hasIdentityReplacement = true;
            typed.identityReplacement = replacement;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR typed boolean identity elimination");
    };

    auto pass9 = [&]() -> pipeline::StageResult {
        // Pass 9: fold typed boolean negation, preserving overloaded operators.
        ++result.statistics.passesExecuted;
        for (std::size_t i = module.source.nodes.size(); i-- > 0;) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Unary ||
                (node.value != "!" && node.value != "not") ||
                typed.hasSymbol || !typed.hasType ||
                typed.type.category != TypeCategory::Boolean) continue;
            const hir::NodeId operandId = node.left != hir::InvalidNode
                ? node.left : node.right;
            if (operandId == hir::InvalidNode ||
                static_cast<std::size_t>(operandId) > module.nodes.size()) continue;
            const TypedNode& operand =
                module.nodes[static_cast<std::size_t>(operandId) - 1];
            if (!operand.hasConstantValue || !operand.hasType ||
                operand.type.category != TypeCategory::Boolean) continue;
            if (operand.constantValue != "true" &&
                operand.constantValue != "false") continue;
            typed.constantValue = operand.constantValue == "true" ? "false" : "true";
            typed.hasConstantValue = true;
            ++result.statistics.unaryExpressionsFolded;
        }
        return completedPass("THIR typed boolean negation");
    };

    auto pass10 = [&]() -> pipeline::StageResult {
        // Pass 10: checked floating-point folding. Non-finite literals/results
        // and division by either signed zero are preserved for runtime.
        ++result.statistics.passesExecuted;
        for (std::size_t i = module.nodes.size(); i-- > 0;) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (typed.hasSymbol || !typed.hasType) continue;
            if (node.kind == hir::NodeKind::Unary && node.value == "-" &&
                typed.type.category == TypeCategory::Floating) {
                const hir::NodeId operandId = node.left != hir::InvalidNode
                    ? node.left : node.right;
                if (operandId == hir::InvalidNode ||
                    static_cast<std::size_t>(operandId) > module.nodes.size()) continue;
                const TypedNode& operand =
                    module.nodes[static_cast<std::size_t>(operandId) - 1];
                double value = 0.0;
                std::string normalized;
                if (operand.hasConstantValue && operand.hasType &&
                    operand.type.category == TypeCategory::Floating &&
                    operand.type.spelling == typed.type.spelling &&
                    parseFloating(operand.constantValue, value) &&
                    formatFloating(-value, normalized)) {
                    typed.constantValue = std::move(normalized);
                    typed.hasConstantValue = true;
                    ++result.statistics.floatingExpressionsFolded;
                }
                continue;
            }
            if (node.kind != hir::NodeKind::Binary ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs =
                module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs =
                module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
                !lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::Floating ||
                rhs.type.category != TypeCategory::Floating ||
                lhs.type.spelling != rhs.type.spelling) continue;
            double left = 0.0, right = 0.0;
            if (!parseFloating(lhs.constantValue, left) ||
                !parseFloating(rhs.constantValue, right)) continue;
            const bool comparison = node.value == "==" || node.value == "!=" ||
                node.value == "<" || node.value == "<=" ||
                node.value == ">" || node.value == ">=";
            if (comparison && typed.type.category == TypeCategory::Boolean) {
                bool folded = false;
                if (node.value == "==") folded = left == right;
                else if (node.value == "!=") folded = left != right;
                else if (node.value == "<") folded = left < right;
                else if (node.value == "<=") folded = left <= right;
                else if (node.value == ">") folded = left > right;
                else folded = left >= right;
                typed.constantValue = folded ? "true" : "false";
                typed.hasConstantValue = true;
                ++result.statistics.floatingExpressionsFolded;
                continue;
            }
            if (typed.type.category != TypeCategory::Floating) continue;
            double value = 0.0;
            if (node.value == "+") value = left + right;
            else if (node.value == "-") value = left - right;
            else if (node.value == "*") value = left * right;
            else if (node.value == "/") {
                if (right == 0.0) continue;
                value = left / right;
            } else continue;
            std::string normalized;
            if (!formatFloating(value, normalized)) continue;
            typed.constantValue = std::move(normalized);
            typed.hasConstantValue = true;
            ++result.statistics.floatingExpressionsFolded;
        }
        return completedPass("THIR checked floating-point folding");
    };

    auto pass11 = [&]() -> pipeline::StageResult {
        // Pass 11: eliminate floating identities that preserve IEEE signed-zero
        // behavior. Addition/subtraction by zero are intentionally excluded.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                !typed.hasType || typed.type.category != TypeCategory::Floating ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::Floating ||
                rhs.type.category != TypeCategory::Floating ||
                lhs.type.spelling != rhs.type.spelling ||
                lhs.type.spelling != typed.type.spelling) continue;
            double left = 0.0, right = 0.0;
            const bool leftConstant = lhs.hasConstantValue &&
                parseFloating(lhs.constantValue, left);
            const bool rightConstant = rhs.hasConstantValue &&
                parseFloating(rhs.constantValue, right);
            hir::NodeId replacement = hir::InvalidNode;
            if (node.value == "*" && rightConstant && right == 1.0)
                replacement = node.left;
            else if (node.value == "*" && leftConstant && left == 1.0)
                replacement = node.right;
            else if (node.value == "/" && rightConstant && right == 1.0)
                replacement = node.left;
            if (replacement == hir::InvalidNode) continue;
            typed.hasIdentityReplacement = true;
            typed.identityReplacement = replacement;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR floating-point identity elimination");
    };

    auto pass12 = [&]() -> pipeline::StageResult {
        // Pass 12: remove while-loops whose typed condition is provably false.
        // The condition is a side-effect-free boolean constant by construction.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::While ||
                node.condition == hir::InvalidNode ||
                static_cast<std::size_t>(node.condition) > module.nodes.size()) continue;
            const TypedNode& condition =
                module.nodes[static_cast<std::size_t>(node.condition) - 1];
            if (!condition.hasConstantValue || !condition.hasType ||
                condition.type.category != TypeCategory::Boolean ||
                condition.constantValue != "false") continue;
            typed.hasConstantLoopCondition = true;
            typed.constantLoopCondition = false;
            ++result.statistics.constantLoopsEliminated;
        }
        return completedPass("THIR constant-false loop elimination");
    };

    auto pass13 = [&]() -> pipeline::StageResult {
        // Pass 13: remove double boolean negation. The inner and outer
        // operators must both be built-in boolean negations; the operand is
        // evaluated exactly once, as it is in the original expression.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& outer = module.source.nodes[i];
            TypedNode& typedOuter = module.nodes[i];
            if (outer.kind != hir::NodeKind::Unary ||
                (outer.value != "!" && outer.value != "not") ||
                typedOuter.hasSymbol || !typedOuter.hasType ||
                typedOuter.type.category != TypeCategory::Boolean) continue;
            const hir::NodeId innerId = outer.left != hir::InvalidNode
                ? outer.left : outer.right;
            if (innerId == hir::InvalidNode ||
                static_cast<std::size_t>(innerId) > module.source.nodes.size()) continue;
            const hir::Node& inner = module.source.nodes[
                static_cast<std::size_t>(innerId) - 1];
            const TypedNode& typedInner = module.nodes[
                static_cast<std::size_t>(innerId) - 1];
            if (inner.kind != hir::NodeKind::Unary ||
                (inner.value != "!" && inner.value != "not") ||
                typedInner.hasSymbol || !typedInner.hasType ||
                typedInner.type.category != TypeCategory::Boolean ||
                typedInner.hasConstantValue || typedOuter.hasConstantValue) continue;
            const hir::NodeId operand = inner.left != hir::InvalidNode
                ? inner.left : inner.right;
            if (operand == hir::InvalidNode ||
                static_cast<std::size_t>(operand) > module.nodes.size()) continue;
            const TypedNode& typedOperand = module.nodes[
                static_cast<std::size_t>(operand) - 1];
            if (!typedOperand.hasType ||
                typedOperand.type.category != TypeCategory::Boolean ||
                typedOperand.type.spelling != typedOuter.type.spelling) continue;
            typedOuter.hasIdentityReplacement = true;
            typedOuter.identityReplacement = operand;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR double boolean negation elimination");
    };

    auto pass14 = [&]() -> pipeline::StageResult {
        // Pass 14: fold only short-circuit expressions whose left operand
        // determines the result. The right operand is not evaluated by the
        // source language, so removing it preserves side effects and traps.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                typed.hasConstantValue || !typed.hasType ||
                typed.type.category != TypeCategory::Boolean ||
                (node.value != "&&" && node.value != "||") ||
                node.left == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[
                static_cast<std::size_t>(node.left) - 1];
            if (!lhs.hasConstantValue || !lhs.hasType ||
                lhs.type.category != TypeCategory::Boolean) continue;
            const bool leftValue = lhs.constantValue == "true";
            if ((node.value == "&&" && !leftValue) ||
                (node.value == "||" && leftValue)) {
                typed.constantValue = leftValue ? "true" : "false";
                typed.hasConstantValue = true;
                ++result.statistics.binaryExpressionsFolded;
            }
        }
        return completedPass("THIR short-circuit constant folding");
    };

    auto pass15 = [&]() -> pipeline::StageResult {
        // Pass 15: remove built-in unary plus for numeric values. Unary plus
        // preserves integer values and every floating-point bit pattern.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Unary || node.value != "+" ||
                typed.hasSymbol || !typed.hasType ||
                (typed.type.category != TypeCategory::Integer &&
                 typed.type.category != TypeCategory::Floating)) continue;
            const hir::NodeId operandId = node.left != hir::InvalidNode
                ? node.left : node.right;
            if (operandId == hir::InvalidNode ||
                static_cast<std::size_t>(operandId) > module.nodes.size()) continue;
            const TypedNode& operand = module.nodes[
                static_cast<std::size_t>(operandId) - 1];
            if (!operand.hasType ||
                operand.type.category != typed.type.category ||
                operand.type.spelling != typed.type.spelling) continue;
            typed.hasIdentityReplacement = true;
            typed.identityReplacement = operandId;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR unary plus elimination");
    };

    auto pass16 = [&]() -> pipeline::StageResult {
        // Pass 16: remove boolean equality comparisons against their identity
        // constants while preserving evaluation of the non-constant operand.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                !typed.hasType || typed.type.category != TypeCategory::Boolean ||
                (node.value != "==" && node.value != "!=") ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[
                static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[
                static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::Boolean ||
                rhs.type.category != TypeCategory::Boolean) continue;
            const TypedNode* constant = nullptr;
            hir::NodeId replacement = hir::InvalidNode;
            if (rhs.hasConstantValue) {
                constant = &rhs;
                replacement = node.left;
            } else if (lhs.hasConstantValue) {
                constant = &lhs;
                replacement = node.right;
            }
            if (!constant ||
                ((node.value == "==" && constant->constantValue != "true") ||
                 (node.value == "!=" && constant->constantValue != "false")))
                continue;
            typed.hasIdentityReplacement = true;
            typed.identityReplacement = replacement;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR boolean comparison identity elimination");
    };

    auto pass17 = [&]() -> pipeline::StageResult {
        // Pass 17: express boolean comparisons against the inverse constant
        // as logical negation, retaining exactly one evaluation of the value.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                !typed.hasType || typed.type.category != TypeCategory::Boolean ||
                (node.value != "==" && node.value != "!=") ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[
                static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[
                static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::Boolean ||
                rhs.type.category != TypeCategory::Boolean) continue;
            const TypedNode* constant = nullptr;
            hir::NodeId replacement = hir::InvalidNode;
            if (rhs.hasConstantValue) {
                constant = &rhs;
                replacement = node.left;
            } else if (lhs.hasConstantValue) {
                constant = &lhs;
                replacement = node.right;
            }
            if (!constant ||
                ((node.value == "==" && constant->constantValue != "false") ||
                 (node.value == "!=" && constant->constantValue != "true")))
                continue;
            typed.hasIdentityReplacement = true;
            typed.negateIdentityReplacement = true;
            typed.identityReplacement = replacement;
            ++result.statistics.identityRewrites;
        }
        return completedPass("THIR boolean comparison negation elimination");
    };

    auto pass18 = [&]() -> pipeline::StageResult {
        // Pass 18: seed typed string literal facts. The AST/HIR literal value
        // is already decoded by the lexer, so no source escaping is repeated.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::String || typed.hasSymbol ||
                !typed.hasType || typed.type.category != TypeCategory::String) continue;
            typed.constantValue = node.value;
            typed.hasConstantValue = true;
            ++result.statistics.stringConstantsDiscovered;
        }
        return completedPass("THIR string literal discovery");
    };

    auto pass19 = [&]() -> pipeline::StageResult {
        // Pass 19: fold built-in string concatenation only. Resolved operator
        // overloads remain untouched and string evaluation has no side effects.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || node.value != "+" ||
                typed.hasSymbol || !typed.hasType ||
                typed.type.category != TypeCategory::String ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
                !lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::String ||
                rhs.type.category != TypeCategory::String ||
                lhs.constantValue.find(char{}) != std::string::npos ||
                rhs.constantValue.find(char{}) != std::string::npos) continue;
            typed.constantValue = lhs.constantValue + rhs.constantValue;
            typed.hasConstantValue = true;
            ++result.statistics.stringExpressionsFolded;
        }
        return completedPass("THIR built-in string concatenation folding");
    };

    auto pass20 = [&]() -> pipeline::StageResult {
        // Pass 20: fold equality of typed string constants using bytewise
        // equality, matching the runtime's string comparison contract.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                (node.value != "==" && node.value != "!=") ||
                !typed.hasType || typed.type.category != TypeCategory::Boolean ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
                !lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::String ||
                rhs.type.category != TypeCategory::String) continue;
            const bool equal = lhs.constantValue == rhs.constantValue;
            typed.constantValue = (node.value == "==" ? equal : !equal)
                ? "true" : "false";
            typed.hasConstantValue = true;
            ++result.statistics.stringComparisonsFolded;
        }
        return completedPass("THIR built-in string equality folding");
    };

    auto pass21 = [&]() -> pipeline::StageResult {
        // Pass 21: propagate string constants through immutable bindings after
        // string literal discovery. Symbol identity keeps shadowed names apart.
        ++result.statistics.passesExecuted;
        for (std::size_t iteration = 0; iteration < module.nodes.size(); ++iteration) {
            std::unordered_map<semantic::SymbolId, std::string> constants;
            for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
                const hir::Node& declaration = module.source.nodes[i];
                const TypedNode& typedDeclaration = module.nodes[i];
                if (declaration.kind != hir::NodeKind::Variable ||
                    !typedDeclaration.hasSymbol || typedDeclaration.isMutable ||
                    declaration.expression == hir::InvalidNode ||
                    static_cast<std::size_t>(declaration.expression) > module.nodes.size()) continue;
                const TypedNode& initializer =
                    module.nodes[static_cast<std::size_t>(declaration.expression) - 1];
                if (initializer.hasConstantValue && initializer.hasType &&
                    initializer.type.category == TypeCategory::String)
                    constants[typedDeclaration.symbol] = initializer.constantValue;
            }
            bool changed = false;
            for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
                const hir::Node& node = module.source.nodes[i];
                TypedNode& typed = module.nodes[i];
                if (node.kind != hir::NodeKind::Identifier || !typed.hasSymbol ||
                    typed.hasConstantValue || !typed.hasType ||
                    typed.type.category != TypeCategory::String) continue;
                const auto parent = std::find_if(module.source.nodes.begin(),
                    module.source.nodes.end(), [&](const hir::Node& candidate) {
                        return candidate.kind == hir::NodeKind::Assignment &&
                               candidate.left == node.id;
                    });
                if (parent != module.source.nodes.end()) continue;
                const auto found = constants.find(typed.symbol);
                if (found == constants.end()) continue;
                typed.constantValue = found->second;
                typed.hasConstantValue = true;
                ++result.statistics.stringBindingsPropagated;
                changed = true;
            }
            if (!changed) break;
        }
        return completedPass("THIR immutable string binding propagation");
    };

    auto pass22 = [&]() -> pipeline::StageResult {
        // Pass 22: fold string concatenations exposed by immutable propagation.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || node.value != "+" ||
                typed.hasSymbol || typed.hasConstantValue || !typed.hasType ||
                typed.type.category != TypeCategory::String ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
                !lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::String ||
                rhs.type.category != TypeCategory::String ||
                lhs.constantValue.find(char{}) != std::string::npos ||
                rhs.constantValue.find(char{}) != std::string::npos) continue;
            typed.constantValue = lhs.constantValue + rhs.constantValue;
            typed.hasConstantValue = true;
            ++result.statistics.stringExpressionsFolded;
        }
        return completedPass("THIR post-propagation string concatenation");
    };

    auto pass23 = [&]() -> pipeline::StageResult {
        // Pass 23: fold string equality after propagated constants are known.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::Binary || typed.hasSymbol ||
                typed.hasConstantValue || (node.value != "==" && node.value != "!=") ||
                !typed.hasType || typed.type.category != TypeCategory::Boolean ||
                node.left == hir::InvalidNode || node.right == hir::InvalidNode ||
                static_cast<std::size_t>(node.left) > module.nodes.size() ||
                static_cast<std::size_t>(node.right) > module.nodes.size()) continue;
            const TypedNode& lhs = module.nodes[static_cast<std::size_t>(node.left) - 1];
            const TypedNode& rhs = module.nodes[static_cast<std::size_t>(node.right) - 1];
            if (!lhs.hasConstantValue || !rhs.hasConstantValue ||
                !lhs.hasType || !rhs.hasType ||
                lhs.type.category != TypeCategory::String ||
                rhs.type.category != TypeCategory::String ||
                lhs.constantValue.find(char{}) != std::string::npos ||
                rhs.constantValue.find(char{}) != std::string::npos) continue;
            const bool equal = lhs.constantValue == rhs.constantValue;
            typed.constantValue = (node.value == "==" ? equal : !equal)
                ? "true" : "false";
            typed.hasConstantValue = true;
            ++result.statistics.stringComparisonsFolded;
        }
        return completedPass("THIR post-propagation string equality");
    };

    auto pass24 = [&]() -> pipeline::StageResult {
        // Pass 24: refresh constant branch facts after all scalar and string
        // comparison propagation has completed.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::If || typed.hasConstantBranch ||
                node.condition == hir::InvalidNode ||
                static_cast<std::size_t>(node.condition) > module.nodes.size()) continue;
            const TypedNode& condition =
                module.nodes[static_cast<std::size_t>(node.condition) - 1];
            if (!condition.hasConstantValue || !condition.hasType ||
                condition.type.category != TypeCategory::Boolean) continue;
            typed.hasConstantBranch = true;
            typed.constantBranchTaken = condition.constantValue == "true";
            ++result.statistics.constantBranchesIdentified;
        }
        return completedPass("THIR post-propagation branch analysis");
    };

    auto pass25 = [&]() -> pipeline::StageResult {
        // Pass 25: perform the final constant-false loop check after the
        // post-propagation branch and comparison facts have been refreshed.
        ++result.statistics.passesExecuted;
        for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
            const hir::Node& node = module.source.nodes[i];
            TypedNode& typed = module.nodes[i];
            if (node.kind != hir::NodeKind::While || typed.hasConstantLoopCondition ||
                node.condition == hir::InvalidNode ||
                static_cast<std::size_t>(node.condition) > module.nodes.size()) continue;
            const TypedNode& condition =
                module.nodes[static_cast<std::size_t>(node.condition) - 1];
            if (!condition.hasConstantValue || !condition.hasType ||
                condition.type.category != TypeCategory::Boolean ||
                condition.constantValue != "false") continue;
            typed.hasConstantLoopCondition = true;
            typed.constantLoopCondition = false;
            ++result.statistics.constantLoopsEliminated;
        }
        return completedPass("THIR final constant-false loop elimination");
    };

    std::vector<driver::OptimizationPass> registeredPasses;
    const auto thirStageBit = driver::optimizationStageBit(
        driver::OptimizationStage::THIR);
    registeredPasses.push_back({"thir-literal-constant-discovery",
        driver::OptimizationStage::THIR, thirStageBit, pass1});
    registeredPasses.push_back({"thir-checked-unary-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass2});
    registeredPasses.push_back({"thir-checked-binary-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass3});
    registeredPasses.push_back({"thir-immutable-binding-propagation",
        driver::OptimizationStage::THIR, thirStageBit, pass4});
    registeredPasses.push_back({"thir-post-propagation-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass5});
    registeredPasses.push_back({"thir-constant-branch-analysis",
        driver::OptimizationStage::THIR, thirStageBit, pass6});
    registeredPasses.push_back({"thir-integer-identity-elimination",
        driver::OptimizationStage::THIR, thirStageBit, pass7});
    registeredPasses.push_back({"thir-boolean-identity-elimination",
        driver::OptimizationStage::THIR, thirStageBit, pass8});
    registeredPasses.push_back({"thir-boolean-negation",
        driver::OptimizationStage::THIR, thirStageBit, pass9});
    registeredPasses.push_back({"thir-floating-point-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass10});
    registeredPasses.push_back({"thir-floating-point-identity-elimination",
        driver::OptimizationStage::THIR, thirStageBit, pass11});
    registeredPasses.push_back({"thir-constant-false-loop-elimination",
        driver::OptimizationStage::THIR, thirStageBit, pass12});
    registeredPasses.push_back({"thir-double-boolean-negation",
        driver::OptimizationStage::THIR, thirStageBit, pass13});
    registeredPasses.push_back({"thir-short-circuit-constant-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass14});
    registeredPasses.push_back({"thir-unary-plus-elimination",
        driver::OptimizationStage::THIR, thirStageBit, pass15});
    registeredPasses.push_back({"thir-boolean-comparison-identities",
        driver::OptimizationStage::THIR, thirStageBit, pass16});
    registeredPasses.push_back({"thir-boolean-comparison-negation",
        driver::OptimizationStage::THIR, thirStageBit, pass17});
    registeredPasses.push_back({"thir-string-literal-discovery",
        driver::OptimizationStage::THIR, thirStageBit, pass18});
    registeredPasses.push_back({"thir-string-concatenation-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass19});
    registeredPasses.push_back({"thir-string-equality-folding",
        driver::OptimizationStage::THIR, thirStageBit, pass20});
    registeredPasses.push_back({"thir-immutable-string-propagation",
        driver::OptimizationStage::THIR, thirStageBit, pass21});
    registeredPasses.push_back({"thir-post-propagation-string-concatenation",
        driver::OptimizationStage::THIR, thirStageBit, pass22});
    registeredPasses.push_back({"thir-post-propagation-string-equality",
        driver::OptimizationStage::THIR, thirStageBit, pass23});
    registeredPasses.push_back({"thir-post-propagation-branch-analysis",
        driver::OptimizationStage::THIR, thirStageBit, pass24});
    registeredPasses.push_back({"thir-final-constant-false-loop",
        driver::OptimizationStage::THIR, thirStageBit, pass25});

    constexpr driver::OptimizationBudgets budgets{{10, 20, 25, 30, 55, 40, 70}};
    static_assert(budgets[0] + budgets[1] + budgets[2] + budgets[3] +
                  budgets[4] + budgets[5] + budgets[6] ==
                  pipeline::targetOptimizationPassBudget(),
                  "THIR scheduler budgets must match the 250-pass pipeline plan");
    const driver::OptimizationSchedule schedule =
        driver::OptimizationPassManager::plan(registeredPasses, budgets);
    if (!schedule.ok()) {
        for (const std::string& diagnostic : schedule.diagnostics)
            result.diagnostics.push_back({diagnostic, {}});
        return result;
    }
    const pipeline::StageResult execution =
        driver::OptimizationPassManager::run(schedule);
    if (execution.state != pipeline::StageState::Implemented) {
        for (const std::string& diagnostic : execution.diagnostics)
            result.diagnostics.push_back({diagnostic, {}});
        if (result.diagnostics.empty())
            result.diagnostics.push_back({"THIR optimization schedule did not complete", {}});
        return result;
    }

    // Final invariant verification is deliberately not counted as an
    // optimization pass in the public statistics.
    result.diagnostics = verifyStructure(module);
    return result;
}

namespace {
struct AstNodeRef {
    ast::Expr* expression{nullptr};
    ast::Stmt* statement{nullptr};
};

void collectExpression(ast::Expr* expression, std::vector<AstNodeRef>& nodes);
void collectStatement(ast::Stmt* statement, std::vector<AstNodeRef>& nodes) {
    if (!statement) return;
    nodes.push_back({nullptr, statement});
    collectExpression(statement->expression.get(), nodes);
    collectExpression(statement->condition.get(), nodes);
    collectExpression(statement->pattern.get(), nodes);
    for (auto& child : statement->body) collectStatement(child.get(), nodes);
    for (auto& child : statement->alternative) collectStatement(child.get(), nodes);
    for (auto& value : statement->parameterDefaults) collectExpression(value.get(), nodes);
}

void collectExpression(ast::Expr* expression, std::vector<AstNodeRef>& nodes) {
    if (!expression) return;
    nodes.push_back({expression, nullptr});
    collectExpression(expression->left.get(), nodes);
    collectExpression(expression->right.get(), nodes);
    for (auto& argument : expression->arguments) collectExpression(argument.get(), nodes);
    for (auto& child : expression->body) collectStatement(child.get(), nodes);
}
} // namespace

std::vector<Diagnostic> Optimizer::applyToAST(ast::Program& program,
                                               const Module& module) {
    std::vector<Diagnostic> errors = verifyStructure(module);
    if (!errors.empty()) return errors;

    // Match the exact pre-order used by HIR::Builder and THIR::Annotator.
    // Reverse application ensures a parent rewrite never invalidates a child
    // pointer that has not yet been visited.
    std::vector<AstNodeRef> nodes;
    nodes.reserve(module.nodes.size());
    nodes.push_back({});
    for (auto& statement : program.statements)
        collectStatement(statement.get(), nodes);
    if (nodes.size() != module.nodes.size()) {
        errors.push_back({"AST traversal does not match optimized THIR node count", {}});
        return errors;
    }

    for (std::size_t index = module.nodes.size(); index-- > 1;) {
        const TypedNode& typed = module.nodes[index];
        const hir::Node& source = module.source.nodes[index];
        AstNodeRef target = nodes[index];
        if (typed.hasConstantLoopCondition &&
            source.kind == hir::NodeKind::While) {
            if (typed.constantLoopCondition || !target.statement ||
                target.statement->kind != ast::Stmt::Kind::While) {
                errors.push_back({"THIR constant-loop fact does not map to a false AST while loop",
                                  source.location});
                return errors;
            }
            target.statement->kind = ast::Stmt::Kind::Block;
            target.statement->condition.reset();
            target.statement->body.clear();
            target.statement->alternative.clear();
        }

        if (typed.hasConstantBranch && source.kind == hir::NodeKind::If) {
            if (!target.statement || target.statement->kind != ast::Stmt::Kind::If) {
                errors.push_back({"THIR constant branch does not map to an AST if statement",
                                  source.location});
                return errors;
            }
            ast::Stmt& statement = *target.statement;
            if (!typed.constantBranchTaken)
                statement.body = std::move(statement.alternative);
            statement.alternative.clear();
            statement.condition.reset();
            statement.kind = ast::Stmt::Kind::Block;
        }

        if (typed.hasIdentityReplacement) {
            if (typed.identityReplacement == hir::InvalidNode ||
                static_cast<std::size_t>(typed.identityReplacement) > nodes.size() ||
                !target.expression) {
                errors.push_back({"THIR identity replacement references an invalid AST node",
                                  source.location});
                return errors;
            }
            const AstNodeRef replacement = nodes[
                static_cast<std::size_t>(typed.identityReplacement) - 1];
            if (!replacement.expression) {
                errors.push_back({"THIR identity replacement is not an AST expression",
                                  source.location});
                return errors;
            }
            ast::Expr& expression = *target.expression;
            std::unique_ptr<ast::Expr> selected;
            if (expression.left.get() == replacement.expression)
                selected = std::move(expression.left);
            else if (expression.right.get() == replacement.expression)
                selected = std::move(expression.right);
            else if (source.kind == hir::NodeKind::Unary &&
                     expression.left &&
                     expression.left->kind == ast::Expr::Kind::Unary &&
                     expression.left->left.get() == replacement.expression)
                selected = std::move(expression.left->left);
            else if (source.kind == hir::NodeKind::Unary &&
                     expression.left &&
                     expression.left->kind == ast::Expr::Kind::Unary &&
                     expression.left->right.get() == replacement.expression)
                selected = std::move(expression.left->right);
            else if (source.kind == hir::NodeKind::Unary &&
                     expression.right &&
                     expression.right->kind == ast::Expr::Kind::Unary &&
                     expression.right->left.get() == replacement.expression)
                selected = std::move(expression.right->left);
            else if (source.kind == hir::NodeKind::Unary &&
                     expression.right &&
                     expression.right->kind == ast::Expr::Kind::Unary &&
                     expression.right->right.get() == replacement.expression)
                selected = std::move(expression.right->right);
            else {
                errors.push_back({"THIR identity replacement is not a direct operand",
                                  source.location});
                return errors;
            }
            if (typed.negateIdentityReplacement) {
                auto negated = std::make_unique<ast::Expr>();
                negated->kind = ast::Expr::Kind::Unary;
                negated->value = "!";
                negated->left = std::move(selected);
                expression = std::move(*negated);
            } else {
                expression = std::move(*selected);
            }
        }

        const bool immutableRead = source.kind == hir::NodeKind::Identifier &&
            typed.hasConstantValue;
        const bool foldedOperator =
            (source.kind == hir::NodeKind::Unary ||
             source.kind == hir::NodeKind::Binary) &&
            typed.hasConstantValue && !typed.hasSymbol;
        if (!immutableRead && !foldedOperator) continue;
        if (!target.expression) {
            errors.push_back({"THIR constant expression does not map to an AST expression",
                              source.location});
            return errors;
        }
        ast::Expr& expression = *target.expression;
        if (typed.type.category == TypeCategory::Integer)
            expression.kind = ast::Expr::Kind::Integer;
        else if (typed.type.category == TypeCategory::Boolean)
            expression.kind = ast::Expr::Kind::Boolean;
        else if (typed.type.category == TypeCategory::Floating)
            expression.kind = ast::Expr::Kind::Float;
        else if (typed.type.category == TypeCategory::String)
            expression.kind = ast::Expr::Kind::String;
        else
            continue;
        expression.value = typed.constantValue;
        expression.left.reset();
        expression.right.reset();
        expression.arguments.clear();
        expression.body.clear();
        expression.parameters.clear();
        expression.typeArguments.clear();
        expression.isOptionalAccess = false;
    }
    return errors;
}


MonomorphizationPlan Monomorphizer::collect(const Module& module) {
    MonomorphizationPlan plan;
    plan.diagnostics = verifyStructure(module);
    if (!plan.diagnostics.empty()) return plan;

    std::unordered_map<semantic::SymbolId, const hir::Node*> genericFunctions;
    for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
        const hir::Node& source = module.source.nodes[i];
        const TypedNode& typed = module.nodes[i];
        if (source.kind != hir::NodeKind::Function ||
            source.genericParameters.empty()) continue;
        if (!typed.hasSymbol) {
            plan.diagnostics.push_back({
                "generic function has no resolved semantic symbol", source.location
            });
            continue;
        }
        if (!genericFunctions.emplace(typed.symbol, &source).second) {
            plan.diagnostics.push_back({
                "duplicate THIR generic function symbol", source.location
            });
        }
    }
    if (!plan.diagnostics.empty()) return plan;

    std::unordered_set<std::string> specializations;
    for (std::size_t i = 0; i < module.source.nodes.size(); ++i) {
        const hir::Node& call = module.source.nodes[i];
        const TypedNode& typed = module.nodes[i];
        if (call.kind != hir::NodeKind::Call) continue;

        if (!typed.hasSymbol) {
            if (!typed.genericTypeArguments.empty())
                plan.diagnostics.push_back({
                    "generic call-site arguments have no resolved function symbol",
                    call.location
                });
            continue;
        }
        const auto generic = genericFunctions.find(typed.symbol);
        if (generic == genericFunctions.end()) {
            if (!typed.genericTypeArguments.empty())
                plan.diagnostics.push_back({
                    "generic call-site arguments target a non-generic function",
                    call.location
                });
            continue;
        }
        if (typed.genericTypeArguments.empty()) {
            plan.diagnostics.push_back({
                "generic call is missing THIR instantiation facts", call.location
            });
            continue;
        }

        std::unordered_map<std::string, std::string> supplied;
        for (const auto& argument : typed.genericTypeArguments) {
            if (argument.first.empty() || argument.second.empty() ||
                argument.second == "unknown") {
                plan.diagnostics.push_back({
                    "generic call contains an unresolved type argument", call.location
                });
                continue;
            }
            if (!supplied.emplace(argument.first, argument.second).second) {
                plan.diagnostics.push_back({
                    "generic call contains a duplicate type argument '" +
                    argument.first + "'", call.location
                });
            }
        }
        const auto& parameters = generic->second->genericParameters;
        if (supplied.size() != parameters.size()) {
            plan.diagnostics.push_back({
                "generic call type-argument count does not match its declaration",
                call.location
            });
            continue;
        }

        GenericSpecialization specialization;
        specialization.callSite = call.id;
        specialization.genericFunction = typed.symbol;
        std::ostringstream key;
        key << typed.symbol;
        for (const auto& parameter : parameters) {
            const auto value = supplied.find(parameter.name);
            if (value == supplied.end()) {
                plan.diagnostics.push_back({
                    "generic call is missing type parameter '" + parameter.name + "'",
                    call.location
                });
                continue;
            }
            specialization.typeArguments.emplace_back(parameter.name, value->second);
            key << '|' << parameter.name << '=' << value->second;
        }
        if (specialization.typeArguments.size() != parameters.size()) continue;
        specializations.insert(key.str());
        plan.callSites.push_back(std::move(specialization));
    }

    if (!plan.diagnostics.empty()) {
        plan.callSites.clear();
        return plan;
    }
    plan.uniqueSpecializations = specializations.size();
    return plan;
}

} // namespace basicc::thir
