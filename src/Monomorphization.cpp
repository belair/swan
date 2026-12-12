#include "argonc/pipeline/Stages.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace argonc::monomorphization {
namespace {
using Substitutions = std::unordered_map<std::string, std::string>;
pipeline::StageResult ok(const char* name) {
    pipeline::StageResult r; r.state = pipeline::StageState::Implemented; r.stage = name; return r;
}
pipeline::StageResult fail(const char* name, const std::string& message) {
    pipeline::StageResult r; r.state = pipeline::StageState::Failed; r.stage = name; r.diagnostics.push_back(message); return r;
}
std::string substitute(const std::string& input, const Substitutions& map) {
    std::string out;
    for (std::size_t i=0;i<input.size();) {
        unsigned char c=static_cast<unsigned char>(input[i]);
        if (std::isalpha(c)||c=='_') {
            std::size_t e=i+1;
            while(e<input.size()){unsigned char n=static_cast<unsigned char>(input[e]);if(!std::isalnum(n)&&n!='_')break;++e;}
            std::string token=input.substr(i,e-i); auto it=map.find(token);
            out += it==map.end()?token:it->second; i=e;
        } else out.push_back(input[i++]);
    }
    return out;
}
ir::Type subType(ir::Type t,const Substitutions& map) {
    const ir::TypeKind originalKind = t.kind;
    t.name=substitute(t.name,map);
    if (originalKind == ir::TypeKind::Array) {
        t.kind = ir::TypeKind::Array;
        return t;
    }
    if (originalKind == ir::TypeKind::Task) {
        t.kind = ir::TypeKind::Task;
        return t;
    }
    if(t.name=="void"||t.name=="Void")t.kind=ir::TypeKind::Void;
    else if(t.name=="bool"||t.name=="Bool"||t.name=="Boolean")t.kind=ir::TypeKind::Bool;
    else if(t.name=="int"||t.name=="Int"||t.name=="Integer"||t.name=="i64")t.kind=ir::TypeKind::Int;
    else if(t.name=="float"||t.name=="Float"||t.name=="Double"||t.name=="f64")t.kind=ir::TypeKind::Float;
    else if(t.name=="string"||t.name=="String"||t.name=="Str"||t.name=="str")t.kind=ir::TypeKind::String;
    else if(t.name=="null"||t.name=="Null")t.kind=ir::TypeKind::Null;
    else if(t.name.size()>7&&t.name.compare(0,6,"Array<")==0&&t.name.back()=='>'){t.kind=ir::TypeKind::Array;t.name=t.name.substr(6,t.name.size()-7);}
    else if(t.name.size()>6&&t.name.compare(0,5,"Task<")==0&&t.name.back()=='>'){t.kind=ir::TypeKind::Task;t.name=t.name.substr(5,t.name.size()-6);}
    else if(t.name=="unknown"||t.name.empty())t.kind=ir::TypeKind::Unknown;
    else if(t.kind==ir::TypeKind::Unknown||t.kind==ir::TypeKind::Aggregate)t.kind=ir::TypeKind::Aggregate;
    return t;
}
const ir::Function* find(const ir::Module& m,ir::SymbolId id){for(const auto& f:m.functions)if(f.symbol==id)return &f;return nullptr;}
std::string key(ir::SymbolId id,const std::vector<std::pair<std::string,std::string>>& args){
    std::ostringstream s;s<<id;for(const auto& a:args)s<<'|'<<a.first<<'='<<a.second;return s.str();
}
bool localKind(semantic::SymbolKind k){return k==semantic::SymbolKind::Variable||k==semantic::SymbolKind::Parameter||k==semantic::SymbolKind::LoopVariable;}

bool cloneLocals(ir::Module& m,ir::Function& f,const Substitutions& map,ir::SymbolId& next,std::string& error){
    std::unordered_set<ir::SymbolId> used;
    for(const auto& p:f.parameters)if(p.symbol!=ir::InvalidSymbol)used.insert(p.symbol);
    for(const auto& p:f.captures)if(p.symbol!=ir::InvalidSymbol)used.insert(p.symbol);
    for(const auto& b:f.blocks)for(const auto& i:b.instructions)if(i.symbol!=ir::InvalidSymbol)used.insert(i.symbol);
    std::unordered_map<ir::SymbolId,ir::SymbolId> remap;
    for(auto id:used){
        const auto original = std::find_if(m.symbols.begin(), m.symbols.end(),
            [&](const semantic::SymbolInfo& symbol) { return symbol.id == id; });
        if(original == m.symbols.end() || !localKind(original->kind)) continue;
        if(next==std::numeric_limits<ir::SymbolId>::max()){error="symbol ID space exhausted cloning "+f.name;return false;}
        auto copy=*original;
        const ir::SymbolId replacement=next++;
        copy.id=replacement;
        copy.declaredType=substitute(copy.declaredType,map);
        copy.returnType=substitute(copy.returnType,map);
        for(auto& t:copy.parameterTypes)t=substitute(t,map);
        m.symbols.push_back(std::move(copy));
        remap[id]=replacement;
    }
    auto remapParam=[&](ir::Parameter& p){auto it=remap.find(p.symbol);if(it!=remap.end())p.symbol=it->second;p.type=subType(p.type,map);};
    for(auto& p:f.parameters)remapParam(p);for(auto& p:f.captures)remapParam(p);
    for(auto& b:f.blocks)for(auto& i:b.instructions){
        auto it=remap.find(i.symbol);if(it!=remap.end())i.symbol=it->second;
        i.type=subType(i.type,map);
        for(auto& a:i.genericTypeArguments)a.second=substitute(a.second,map);
        if(i.opcode==ir::Opcode::Load&&i.type.kind==ir::TypeKind::Unknown&&i.symbol<m.symbols.size())
            i.type=subType({ir::TypeKind::Unknown,m.symbols[i.symbol].declaredType},map);
    }
    f.returnType=subType(f.returnType,map);return true;
}
bool specialize(ir::Module& m,const ir::Function& generic,const std::vector<std::pair<std::string,std::string>>& args,
                ir::SymbolId& next,std::unordered_map<std::string,ir::SymbolId>& cache,ir::SymbolId& out,std::string& error){
    const auto k=key(generic.symbol,args);auto found=cache.find(k);if(found!=cache.end()){out=found->second;return true;}
    if(generic.external){error="generic external function '"+generic.name+"' has no supported generic ABI";return false;}
    Substitutions map;
    for(const auto& a:args){if(!map.emplace(a.first,a.second).second){error="duplicate generic argument '"+a.first+"'";return false;}if(a.second.empty()||a.second=="unknown"){error="unresolved generic argument '"+a.first+"'";return false;}}
    if(map.size()!=generic.genericParameters.size()){error="generic call to '"+generic.name+"' has incorrect generic arity";return false;}
    for(const auto& p:generic.genericParameters)if(!map.count(p)){error="missing generic argument '"+p+"' for '"+generic.name+"'";return false;}
    ir::Function copy=generic;copy.genericSpecializationOf=generic.symbol;copy.isGenericTemplate=false;copy.genericParameters.clear();
    if(!cloneLocals(m,copy,map,next,error))return false;
    if(next==std::numeric_limits<ir::SymbolId>::max()){error="symbol ID space exhausted specializing "+generic.name;return false;}
    copy.symbol=next++;copy.name=generic.name+"$mono";for(const auto& a:args)copy.name+="$"+a.first+"_"+a.second;
    semantic::SymbolInfo info;info.id=copy.symbol;info.kind=semantic::SymbolKind::Function;info.name=copy.name;info.returnType=copy.returnType.name;
    info.arity=copy.parameters.size();info.minArity=info.arity;for(const auto& p:copy.parameters)info.parameterTypes.push_back(p.type.name);
    m.symbols.push_back(std::move(info));out=copy.symbol;cache.emplace(k,out);m.functions.push_back(std::move(copy));return true;
}
} // namespace

pipeline::StageResult Collector::run(const ir::Module& module){
    std::unordered_map<ir::SymbolId,const ir::Function*> templates;
    for(const auto& f:module.functions)if(f.isGenericTemplate){if(f.genericParameters.empty())return fail("monomorphization collection","generic template '"+f.name+"' has no type parameters");templates[f.symbol]=&f;}
    std::size_t count=0;
    for(const auto& f:module.functions)for(const auto& b:f.blocks)for(const auto& i:b.instructions){
        if(i.opcode!=ir::Opcode::Call||i.genericTypeArguments.empty())continue;++count;
        auto t=templates.find(i.symbol);if(t==templates.end())return fail("monomorphization collection","generic call metadata targets a non-generic function");
        std::unordered_set<std::string> names;
        for(const auto& a:i.genericTypeArguments){if(!names.insert(a.first).second)return fail("monomorphization collection","duplicate generic argument '"+a.first+"'");if(a.second.empty()||a.second=="unknown")return fail("monomorphization collection","unresolved generic argument '"+a.first+"'");}
        if(names.size()!=t->second->genericParameters.size())return fail("monomorphization collection","generic call argument count does not match declaration");
        for(const auto& p:t->second->genericParameters)if(!names.count(p))return fail("monomorphization collection","generic call is missing type parameter '"+p+"'");
    }
    auto r=ok("monomorphization collection");r.diagnostics.push_back("collected "+std::to_string(count)+" generic call site(s)");return r;
}
pipeline::StageResult Specializer::run(ir::Module& module){
    auto collected=Collector::run(module);
    if(collected.state!=pipeline::StageState::Implemented)return collected;

    std::size_t initialCalls=0;
    for(const auto& f:module.functions)for(const auto& b:f.blocks)for(const auto& i:b.instructions)
        if(i.opcode==ir::Opcode::Call&&!i.genericTypeArguments.empty())++initialCalls;
    module.functions.reserve(module.functions.size()+initialCalls);

    ir::SymbolId next = 0;
    auto observeSymbol = [&](ir::SymbolId symbol) {
        if (symbol == ir::InvalidSymbol) return;
        if (symbol >= next) {
            next = symbol == std::numeric_limits<ir::SymbolId>::max() - 1
                ? std::numeric_limits<ir::SymbolId>::max()
                : static_cast<ir::SymbolId>(symbol + 1);
        }
    };
    for (const auto& symbol : module.symbols) observeSymbol(symbol.id);
    for (const auto& function : module.functions) observeSymbol(function.symbol);
    for (const auto& type : module.types) {
        observeSymbol(type.symbol);
        for (const auto& member : type.members) observeSymbol(member.symbol);
    }
    std::unordered_map<std::string,ir::SymbolId> cache;

    // Process concrete callers and newly-created specializations. Generic
    // templates are skipped until a concrete outer specialization exists.
    for(std::size_t fi=0;fi<module.functions.size();++fi){
        if(module.functions[fi].isGenericTemplate)continue;
        for(std::size_t bi=0;bi<module.functions[fi].blocks.size();++bi){
            for(std::size_t ii=0;ii<module.functions[fi].blocks[bi].instructions.size();++ii){
                const auto& current=module.functions[fi].blocks[bi].instructions[ii];
                if(current.opcode!=ir::Opcode::Call||current.genericTypeArguments.empty())continue;

                const ir::SymbolId genericId=current.symbol;
                const auto arguments=current.genericTypeArguments;
                const ir::Function* target=find(module,genericId);
                if(!target||!target->isGenericTemplate)
                    return fail("monomorphization","generic function template not found");

                ir::SymbolId replacement=ir::InvalidSymbol;
                std::string error;
                if(cache.size()>=4096)
                    return fail("monomorphization","generic specialization limit (4096) exceeded; possible unbounded recursive type expansion");
                if(!specialize(module,*target,arguments,next,cache,replacement,error))
                    return fail("monomorphization",error);

                Substitutions map;
                for(const auto& a:arguments)map[a.first]=a.second;
                // Appending a specialization can reallocate module.functions,
                // so reacquire the call instruction by stable vector indices.
                auto& call=module.functions[fi].blocks[bi].instructions[ii];
                call.symbol=replacement;
                const auto* concrete=find(module,replacement);
                call.text=concrete?concrete->name:call.text;
                call.type=subType(call.type,map);
                call.genericTypeArguments.clear();
            }
        }
    }
    return ok("monomorphization");
}
} // namespace argonc::monomorphization
