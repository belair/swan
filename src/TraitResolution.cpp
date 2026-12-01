#include "basicc/semantic/TraitResolution.hpp"
#include "basicc/parser/AST.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace basicc::semantic {
namespace {
std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> splitTypes(const std::string& value) {
    std::vector<std::string> result;
    int angle = 0, paren = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '<') ++angle;
        else if (value[i] == '>') --angle;
        else if (value[i] == '(') ++paren;
        else if (value[i] == ')') --paren;
        else if (value[i] == ',' && angle == 0 && paren == 0) {
            result.push_back(trim(value.substr(start, i - start)));
            start = i + 1;
        }
    }
    result.push_back(trim(value.substr(start)));
    return result;
}

bool builtinConforms(const std::string& type, const std::string& trait) {
    const auto primitive = [&](const std::string& name) {
        if (name == "int" || name == "Int" || name == "Integer")
            return trait == "Copy" || trait == "Equatable" || trait == "Comparable" ||
                   trait == "Hashable" || trait == "Numeric" || trait == "Signed" ||
                   trait == "Integral" || trait == "Displayable";
        if (name == "float" || name == "Float" || name == "Double")
            return trait == "Copy" || trait == "Equatable" || trait == "Comparable" ||
                   trait == "Numeric" || trait == "Signed" || trait == "Floating" ||
                   trait == "Displayable";
        if (name == "bool" || name == "Bool" || name == "Boolean")
            return trait == "Copy" || trait == "Equatable" || trait == "Hashable" ||
                   trait == "Displayable";
        if (name == "string" || name == "String" || name == "Str" || name == "str")
            return trait == "Equatable" || trait == "Comparable" ||
                   trait == "Hashable" || trait == "Displayable";
        return false;
    };

    if (primitive(type)) return true;
    if (type.size() > 7 && type.compare(0, 6, "Array<") == 0 && type.back() == '>') {
        if (trait != "Equatable" && trait != "Displayable") return false;
        return builtinConforms(type.substr(6, type.size() - 7), trait);
    }
    if (type.size() >= 2 && type.front() == '(' && type.back() == ')') {
        if (trait != "Copy" && trait != "Equatable" && trait != "Hashable" &&
            trait != "Displayable") return false;
        for (const auto& element : splitTypes(type.substr(1, type.size() - 2)))
            if (!builtinConforms(element, trait)) return false;
        return true;
    }
    return false;
}

bool knownTrait(const std::string& trait, const SemanticModel& model) {
    static const std::unordered_set<std::string> traits = {
        "Copy", "Equatable", "Comparable", "Hashable", "Numeric",
        "Signed", "Integral", "Floating", "Displayable"
    };
    return traits.count(trait) != 0 || model.traits.count(trait) != 0;
}
} // namespace

TraitResolutionResult TraitResolver::run(const SemanticModel& model) {
    TraitResolutionResult result;
    std::unordered_map<std::string, std::unordered_set<std::string>> conformances;
    std::unordered_set<std::string> implementationKeys;

    for (const auto& symbol : model.symbols) {
        if (symbol.kind != SymbolKind::Function) continue;
        for (const auto& parameter : symbol.genericParameterDetails) {
            for (const auto& constraint : parameter.constraints) {
                if (!knownTrait(constraint, model))
                    result.diagnostics.push_back({"Unknown trait constraint '" +
                        constraint + "' on type parameter '" + parameter.name + "'",
                        symbol.declaration});
            }
        }
    }
    for (const auto& implementation : model.traitImplementations) {
        const auto trait = model.traits.find(implementation.traitName);
        if (trait == model.traits.end()) {
            result.diagnostics.push_back({"Implementation references unknown trait '" +
                implementation.traitName + "'", {}});
            continue;
        }
        if (model.typeSymbols.find(implementation.typeName) == model.typeSymbols.end()) {
            result.diagnostics.push_back({"Trait implementation targets unknown type '" +
                implementation.typeName + "'", {}});
            continue;
        }
        const std::string key = implementation.typeName + "::" + implementation.traitName;
        if (!implementationKeys.insert(key).second) {
            result.diagnostics.push_back({"Duplicate implementation of trait '" +
                implementation.traitName + "' for type '" + implementation.typeName + "'", {}});
            continue;
        }
        std::unordered_map<std::string, const TraitMethodInfo*> supplied;
        for (const auto& method : implementation.methods) {
            if (!supplied.emplace(method.name, &method).second)
                result.diagnostics.push_back({"Duplicate trait method implementation '" +
                    method.name + "'", {}});
        }
        bool complete = true;
        for (const auto& required : trait->second.methods) {
            const auto actual = supplied.find(required.name);
            if (actual == supplied.end()) {
                result.diagnostics.push_back({"Trait implementation for '" +
                    implementation.typeName + "' is missing method '" + required.name + "'", {}});
                complete = false;
                continue;
            }
            const auto& method = *actual->second;
            if (method.arity != required.arity ||
                method.parameterTypes != required.parameterTypes ||
                method.returnType != required.returnType) {
                result.diagnostics.push_back({"Method '" + required.name +
                    "' does not match the signature required by trait '" +
                    implementation.traitName + "'", {}});
                complete = false;
            }
        }
        for (const auto& method : implementation.methods) {
            const auto required = std::find_if(trait->second.methods.begin(),
                trait->second.methods.end(), [&](const TraitMethodInfo& item) {
                    return item.name == method.name;
                });
            if (required == trait->second.methods.end())
                result.diagnostics.push_back({"Method '" + method.name +
                    "' is not declared by trait '" + implementation.traitName + "'", {}});
        }
        if (complete) conformances[implementation.typeName].insert(implementation.traitName);
    }
    std::unordered_map<SymbolId, const SymbolInfo*> functions;
    for (const auto& symbol : model.symbols)
        if (symbol.kind == SymbolKind::Function) functions.emplace(symbol.id, &symbol);

    for (const auto& call : model.genericInstantiations) {
        const auto function = functions.find(call.second.genericFunction);
        if (function == functions.end()) {
            result.diagnostics.push_back({"Trait resolution could not find the generic function declaration", call.first->location});
            continue;
        }
        const auto& declaration = *function->second;
        for (const auto& parameter : declaration.genericParameterDetails) {
            const auto actual = call.second.typeArguments.find(parameter.name);
            if (actual == call.second.typeArguments.end()) continue;
            for (const auto& trait : parameter.constraints) {
                if (!knownTrait(trait, model)) {
                    result.diagnostics.push_back({
                        "Unknown trait constraint '" + trait + "' on type parameter '" +
                        parameter.name + "'", call.first->location
                    });
                } else if (!builtinConforms(actual->second, trait) &&
                           conformances[actual->second].count(trait) == 0) {
                    result.diagnostics.push_back({
                        "Type '" + actual->second + "' does not conform to trait '" +
                        trait + "' required by type parameter '" + parameter.name + "'",
                        call.first->location
                    });
                }
            }
        }
    }
    return result;
}

} // namespace basicc::semantic
