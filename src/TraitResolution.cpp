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

bool conforms(const std::string& type, const std::string& trait) {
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
        return conforms(type.substr(6, type.size() - 7), trait);
    }
    if (type.size() >= 2 && type.front() == '(' && type.back() == ')') {
        if (trait != "Copy" && trait != "Equatable" && trait != "Hashable" &&
            trait != "Displayable") return false;
        for (const auto& element : splitTypes(type.substr(1, type.size() - 2)))
            if (!conforms(element, trait)) return false;
        return true;
    }
    return false;
}

bool knownTrait(const std::string& trait) {
    static const std::unordered_set<std::string> traits = {
        "Copy", "Equatable", "Comparable", "Hashable", "Numeric",
        "Signed", "Integral", "Floating", "Displayable"
    };
    return traits.count(trait) != 0;
}
} // namespace

TraitResolutionResult TraitResolver::run(const SemanticModel& model) {
    TraitResolutionResult result;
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
                if (!knownTrait(trait)) {
                    result.diagnostics.push_back({
                        "Unknown trait constraint '" + trait + "' on type parameter '" +
                        parameter.name + "'", call.first->location
                    });
                } else if (!conforms(actual->second, trait)) {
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
