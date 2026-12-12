#include "argonc/sil/SIL.hpp"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace argonc::sil {
namespace {
using Defs = std::unordered_map<ValueId,const Instruction*>;
bool produces(const Instruction& instruction) {
 switch (instruction.opcode) {
 case Opcode::Store: case Opcode::SetField: case Opcode::SetIndex:
 case Opcode::ReturnValue: return false;
 case Opcode::Call: case Opcode::IndirectCall: case Opcode::TaskGet:
     return instruction.type.kind != TypeKind::Void;
 default: return true;
 }
}
bool sameType(const Type& left, const Type& right) {
 if (left.kind == TypeKind::Unknown || right.kind == TypeKind::Unknown) return true;
 if (left.kind != right.kind) {
  if ((left.kind == TypeKind::Aggregate && right.kind == TypeKind::Enum) ||
      (left.kind == TypeKind::Enum && right.kind == TypeKind::Aggregate))
   return left.name == right.name;
  const bool leftPointerLike = left.kind == TypeKind::Pointer ||
      left.kind == TypeKind::Aggregate || left.kind == TypeKind::Array ||
      left.kind == TypeKind::Task || left.kind == TypeKind::Iterator;
  const bool rightPointerLike = right.kind == TypeKind::Pointer ||
      right.kind == TypeKind::Aggregate || right.kind == TypeKind::Array ||
      right.kind == TypeKind::Task || right.kind == TypeKind::Iterator;
  return (left.kind == TypeKind::Null && rightPointerLike) ||
         (right.kind == TypeKind::Null && leftPointerLike);
 }
 switch (left.kind) {
 case TypeKind::Int:
 case TypeKind::Float: {
  if (left.kind == TypeKind::Int) {
   const bool leftUnsigned = !left.name.empty() && left.name.front() == 'u';
   const bool rightUnsigned = !right.name.empty() && right.name.front() == 'u';
   const bool leftSigned = left.name == "Int" || left.name == "int" ||
       (!left.name.empty() && left.name.front() == 'i');
   const bool rightSigned = right.name == "Int" || right.name == "int" ||
       (!right.name.empty() && right.name.front() == 'i');
   if ((leftUnsigned && rightSigned) || (rightUnsigned && leftSigned))
    return false;
  }
  auto width = [](const std::string& name) {
   std::size_t first = name.find_first_of("0123456789");
   if (first == std::string::npos) return std::size_t{0};
   std::size_t last = first;
   while (last < name.size() && name[last] >= '0' && name[last] <= '9') ++last;
   try { return static_cast<std::size_t>(std::stoul(name.substr(first, last - first))); }
   catch (...) { return std::size_t{0}; }
  };
  const auto a = width(left.name), b = width(right.name);
  return !a || !b || a == b;
 }
 case TypeKind::Pointer:
  return left.name == right.name || left.name == "ptr" || right.name == "ptr";
 case TypeKind::Aggregate: case TypeKind::Enum:
 case TypeKind::Array: case TypeKind::Task: case TypeKind::Iterator:
  return left.name == right.name;
 default:
  return true;
 }
}
bool removable(const Instruction& i) {
 if(i.sideEffect||i.mayTrap)return false;
 switch(i.opcode){case Opcode::Constant:case Opcode::Parameter:case Opcode::Undef:case Opcode::Unary:case Opcode::Binary:case Opcode::Cast:case Opcode::Phi:case Opcode::GetField:case Opcode::GetIndex:case Opcode::Array:case Opcode::Tuple:case Opcode::Enum:case Opcode::FunctionReference:case Opcode::IteratorHasNext:return i.result!=0;default:return false;}
}
bool integer(const std::string&s,long long&v){if(s.empty())return false;char*e=nullptr;errno=0;v=std::strtoll(s.c_str(),&e,10);return errno!=ERANGE&&e==s.c_str()+s.size();}
bool signedIntegerBounds(const Type& type, long long& minimum, long long& maximum) {
 if (type.kind != TypeKind::Int) return false;
 unsigned bits = 64;
 if (type.name == "Int" || type.name == "int" || type.name == "i64" ||
     type.name.empty()) bits = 64;
 else if (type.name.size() >= 2 && type.name[0] == 'i') {
  try {
   const auto parsed = std::stoul(type.name.substr(1));
   if (parsed == 0 || parsed > 64) return false;
   bits = static_cast<unsigned>(parsed);
  } catch (...) { return false; }
 } else return false; // Unsigned and target-specific integer formats need unsigned arithmetic.
 if (bits == 64) {
  minimum = LLONG_MIN;
  maximum = LLONG_MAX;
 } else {
  const long long magnitude = 1LL << (bits - 1);
  minimum = -magnitude;
  maximum = magnitude - 1;
 }
 return true;
}
bool fitsIntegerType(const Type& type, long long value) {
 long long minimum = 0, maximum = 0;
 return signedIntegerBounds(type, minimum, maximum) &&
        value >= minimum && value <= maximum;
}
bool fold(const Instruction&i,const Defs&d,std::string&out){
 if(i.mayTrap || i.sideEffect || i.symbol != ir::InvalidSymbol)return false;
 if(i.opcode==Opcode::Unary&&i.operands.size()==1){
  auto operand=d.find(i.operands[0]);
  if(operand==d.end()||operand->second->opcode!=Opcode::Constant||
     operand->second->type.kind!=i.type.kind||operand->second->type.name!=i.type.name)return false;
  if(i.operation=="+"&&i.type.kind==TypeKind::Int){
   long long value;
   if(!integer(operand->second->literal,value)||!fitsIntegerType(i.type,value))return false;
   out=operand->second->literal;return true;
  }
  if(i.operation=="-"&&i.type.kind==TypeKind::Int){
   long long value;if(!integer(operand->second->literal,value)||
      !fitsIntegerType(i.type,value)||value==LLONG_MIN||
      !fitsIntegerType(i.type,-value))return false;
   out=std::to_string(-value);return true;
  }
  if((i.operation=="!"||i.operation=="not")&&i.type.kind==TypeKind::Bool){
   const auto& literal=operand->second->literal;
   if(literal=="true"||literal=="1"){out="false";return true;}
   if(literal=="false"||literal=="0"){out="true";return true;}
  }
  return false;
 }
 if(i.opcode!=Opcode::Binary||i.operands.size()!=2)return false;
 if(i.type.kind==TypeKind::Bool) {
  const auto left=d.find(i.operands[0]), right=d.find(i.operands[1]);
  if(left!=d.end()&&right!=d.end()&&
     left->second->opcode==Opcode::Constant&&right->second->opcode==Opcode::Constant&&
     left->second->type.kind==TypeKind::Bool&&right->second->type.kind==TypeKind::Bool) {
   const auto truth=[](const std::string& literal,bool& value) {
    if(literal=="true"||literal=="1"){value=true;return true;}
    if(literal=="false"||literal=="0"){value=false;return true;}
    return false;
   };
   bool lhs=false,rhs=false;
   if(!truth(left->second->literal,lhs)||!truth(right->second->literal,rhs))return false;
   bool value=false;
   if(i.operation=="&&"||i.operation=="and")value=lhs&&rhs;
   else if(i.operation=="||"||i.operation=="or")value=lhs||rhs;
   else if(i.operation=="^^")value=lhs!=rhs;
   else if(i.operation=="==")value=lhs==rhs;
   else if(i.operation=="!=")value=lhs!=rhs;
   else return false;
   out=value?"true":"false";
   return true;
  }
 }
 const bool comparison=i.operation=="=="||i.operation=="!="||i.operation=="<"||
     i.operation=="<="||i.operation==">"||i.operation==">=";
 if((comparison&&i.type.kind!=TypeKind::Bool)||(!comparison&&i.type.kind!=TypeKind::Int))return false;
 auto a=d.find(i.operands[0]),b=d.find(i.operands[1]);
 if(a==d.end()||b==d.end()||a->second->opcode!=Opcode::Constant||b->second->opcode!=Opcode::Constant||
    a->second->type.kind!=TypeKind::Int||b->second->type.kind!=TypeKind::Int||
    a->second->type.name!=b->second->type.name||
    (!comparison&&a->second->type.name!=i.type.name))return false;
 long long x,y,z;
 if(!integer(a->second->literal,x)||!integer(b->second->literal,y)||
    !fitsIntegerType(a->second->type,x)||!fitsIntegerType(b->second->type,y))return false;
 if(i.operation=="+"){if(__builtin_add_overflow(x,y,&z))return false;}
 else if(i.operation=="-"){if(__builtin_sub_overflow(x,y,&z))return false;}
 else if(i.operation=="*"){if(__builtin_mul_overflow(x,y,&z))return false;}
 else if(i.operation=="/"||i.operation=="%"){if(!y||(x==LLONG_MIN&&y==-1))return false;z=i.operation=="/"?x/y:x%y;}
 else if(i.operation=="=="||i.operation=="!="||i.operation=="<"||i.operation=="<="||i.operation==">"||i.operation==">="){
 bool q=i.operation=="=="?x==y:i.operation=="!="?x!=y:i.operation=="<"?x<y:i.operation=="<="?x<=y:i.operation==">"?x>y:x>=y;out=q?"true":"false";return true;
 }else return false;
 if(!fitsIntegerType(i.type,z))return false;
 out=std::to_string(z);return true;
}
}
bool simplifyIntegerIdentities(Function& function,
                               OptimizationStatistics& statistics) {
 Defs definitions;
 for (const auto& block : function.blocks)
  for (const auto& instruction : block.instructions)
   if (instruction.result) definitions[instruction.result] = &instruction;

 std::unordered_map<ValueId, ValueId> replacements;
 bool changed = false;
 for (auto& block : function.blocks) {
  for (auto& instruction : block.instructions) {
   if (instruction.opcode != Opcode::Binary || instruction.operands.size() != 2 ||
       instruction.symbol != ir::InvalidSymbol || instruction.sideEffect ||
       instruction.mayTrap)
    continue;
   const ValueId lhs = instruction.operands[0];
   const ValueId rhs = instruction.operands[1];
   if (instruction.type.kind == TypeKind::Int) {
    auto constant = [&](ValueId value, long long& parsed) {
     const auto found = definitions.find(value);
     return found != definitions.end() &&
            found->second->opcode == Opcode::Constant &&
            found->second->type.kind == TypeKind::Int &&
            sameType(found->second->type, instruction.type) &&
            integer(found->second->literal, parsed);
    };
    long long left = 0, right = 0;
    const bool hasLeft = constant(lhs, left);
    const bool hasRight = constant(rhs, right);
    const auto leftDefinition = definitions.find(lhs);
    const auto rightDefinition = definitions.find(rhs);
    const bool leftCompatible = leftDefinition != definitions.end() &&
        leftDefinition->second->type.kind == TypeKind::Int &&
        sameType(leftDefinition->second->type, instruction.type);
    const bool rightCompatible = rightDefinition != definitions.end() &&
        rightDefinition->second->type.kind == TypeKind::Int &&
        sameType(rightDefinition->second->type, instruction.type);
    ValueId replacement = InvalidValue;
    bool zeroResult = false;
    if (instruction.operation == "+") {
     if (hasLeft && left == 0 && rightCompatible) replacement = rhs;
     else if (hasRight && right == 0 && leftCompatible) replacement = lhs;
    } else if (instruction.operation == "-") {
     if (hasRight && right == 0 && leftCompatible) replacement = lhs;
     else if (lhs == rhs && leftCompatible) zeroResult = true;
    } else if (instruction.operation == "*") {
     if ((hasLeft && left == 0 && rightCompatible) ||
         (hasRight && right == 0 && leftCompatible))
      zeroResult = true;
     else if (hasLeft && left == 1 && rightCompatible) replacement = rhs;
     else if (hasRight && right == 1 && leftCompatible) replacement = lhs;
    } else if (instruction.operation == "/" && hasRight && right == 1 &&
               leftCompatible) {
     replacement = lhs;
    } else if (instruction.operation == "%" && hasRight && right == 1 &&
               leftCompatible) {
     zeroResult = true;
    }

    if (replacement != InvalidValue && replacement != instruction.result) {
     replacements[instruction.result] = replacement;
     ++statistics.integerIdentitiesSimplified;
     changed = true;
    } else if (zeroResult) {
     instruction.opcode = Opcode::Constant;
     instruction.literal = "0";
     instruction.operation.clear();
     instruction.operands.clear();
     instruction.sideEffect = false;
     instruction.mayTrap = false;
     ++statistics.integerIdentitiesSimplified;
     changed = true;
    }
   } else if (instruction.type.kind == TypeKind::Bool && lhs == rhs) {
    const auto operand = definitions.find(lhs);
    if (operand == definitions.end() || operand->second->type.kind != TypeKind::Int)
     continue;
    const auto& operation = instruction.operation;
    if (operation == "==" || operation == "<=" || operation == ">=" ||
        operation == "!=" || operation == "<" || operation == ">") {
     const bool value = operation == "==" || operation == "<=" ||
                        operation == ">=";
     instruction.opcode = Opcode::Constant;
     instruction.literal = value ? "true" : "false";
     instruction.operation.clear();
     instruction.operands.clear();
     instruction.sideEffect = false;
     instruction.mayTrap = false;
     ++statistics.integerIdentitiesSimplified;
     changed = true;
    }
   }
  }
 }

 if (!replacements.empty()) {
  const auto resolve = [&](ValueId initial) {
   ValueId value = initial;
   auto found = replacements.find(value);
   std::size_t remaining = replacements.size() + 1;
   while (found != replacements.end() && remaining-- != 0) {
    value = found->second;
    found = replacements.find(value);
   }
   return value;
  };
  for (auto& block : function.blocks) {
   for (auto& instruction : block.instructions)
    for (auto& operand : instruction.operands) operand = resolve(operand);
   block.terminator.condition = resolve(block.terminator.condition);
   block.terminator.value = resolve(block.terminator.value);
  }
  for (auto& block : function.blocks) {
   const auto oldSize = block.instructions.size();
   block.instructions.erase(
    std::remove_if(block.instructions.begin(), block.instructions.end(),
     [&](const Instruction& instruction) {
      return instruction.result && replacements.count(instruction.result);
     }),
    block.instructions.end());
   statistics.instructionsRemoved += oldSize - block.instructions.size();
  }
 }
 return changed;
}



bool simplifyUnaryIntegerIdentities(Function& function,
                                    OptimizationStatistics& statistics) {
 Defs definitions;
 for (const auto& block : function.blocks)
  for (const auto& instruction : block.instructions)
   if (instruction.result) definitions[instruction.result] = &instruction;
 std::unordered_map<ValueId, ValueId> replacements;
 for (const auto& block : function.blocks) {
  for (const auto& instruction : block.instructions) {
   if (instruction.opcode != Opcode::Unary || !instruction.result ||
       instruction.type.kind != TypeKind::Int || instruction.operands.size() != 1 ||
       instruction.operation != "+" || instruction.sideEffect || instruction.mayTrap ||
       instruction.symbol != ir::InvalidSymbol)
    continue;
   const auto operand = definitions.find(instruction.operands.front());
   if (operand == definitions.end() || operand->second->type.kind != TypeKind::Int ||
       !sameType(operand->second->type, instruction.type))
    continue;
   replacements.emplace(instruction.result, instruction.operands.front());
  }
 }
 if (replacements.empty()) return false;
 const auto resolve = [&](ValueId initial) {
  ValueId value = initial;
  auto found = replacements.find(value);
  std::size_t remaining = replacements.size() + 1;
  while (found != replacements.end() && remaining-- != 0) {
   value = found->second;
   found = replacements.find(value);
  }
  return value;
 };
 for (auto& block : function.blocks) {
  for (auto& instruction : block.instructions)
   for (auto& operand : instruction.operands) operand = resolve(operand);
  block.terminator.condition = resolve(block.terminator.condition);
  block.terminator.value = resolve(block.terminator.value);
 }
 for (auto& block : function.blocks) {
  const auto oldSize = block.instructions.size();
  block.instructions.erase(
   std::remove_if(block.instructions.begin(), block.instructions.end(),
    [&](const Instruction& instruction) {
     return instruction.result && replacements.count(instruction.result);
    }),
   block.instructions.end());
  statistics.instructionsRemoved += oldSize - block.instructions.size();
 }
 statistics.integerIdentitiesSimplified += replacements.size();
 return true;
}

bool simplifyBooleanIdentities(Function& function,
                               OptimizationStatistics& statistics) {
 Defs definitions;
 for (const auto& block : function.blocks)
  for (const auto& instruction : block.instructions)
   if (instruction.result) definitions[instruction.result] = &instruction;

 std::unordered_map<ValueId, ValueId> replacements;
 bool changed = false;
 for (auto& block : function.blocks) {
  for (auto& instruction : block.instructions) {
   if (instruction.opcode != Opcode::Binary || instruction.type.kind != TypeKind::Bool ||
       instruction.operands.size() != 2 || instruction.symbol != ir::InvalidSymbol ||
       instruction.sideEffect || instruction.mayTrap ||
       (instruction.operation != "&&" && instruction.operation != "||" &&
        instruction.operation != "==" && instruction.operation != "!=" &&
        instruction.operation != "^^"))
    continue;

   const ValueId lhs = instruction.operands[0];
   const ValueId rhs = instruction.operands[1];
   const auto left = definitions.find(lhs);
   const auto right = definitions.find(rhs);
   const bool leftCompatible = left != definitions.end() &&
       left->second->type.kind == TypeKind::Bool &&
       sameType(left->second->type, instruction.type);
   const bool rightCompatible = right != definitions.end() &&
       right->second->type.kind == TypeKind::Bool &&
       sameType(right->second->type, instruction.type);
   if (!leftCompatible || !rightCompatible) continue;
   if (lhs == rhs && leftCompatible) {
    if (instruction.operation == "==" || instruction.operation == "!=" ||
        instruction.operation == "^^") {
     instruction.opcode = Opcode::Constant;
     instruction.literal = instruction.operation == "==" ? "true" : "false";
     instruction.operation.clear();
     instruction.operands.clear();
     instruction.sideEffect = false;
     instruction.mayTrap = false;
     ++statistics.booleanIdentitiesSimplified;
     changed = true;
     continue;
    }
    if (instruction.operation == "&&" || instruction.operation == "||") {
     replacements[instruction.result] = lhs;
     ++statistics.booleanIdentitiesSimplified;
     changed = true;
     continue;
    }
   }
   const bool hasLeft = left->second->opcode == Opcode::Constant;
   const bool hasRight = right->second->opcode == Opcode::Constant;
   const auto truth = [](const Instruction* constant, bool& value) {
    if (constant->literal == "true" || constant->literal == "1") {
     value = true; return true;
    }
    if (constant->literal == "false" || constant->literal == "0") {
     value = false; return true;
    }
    return false;
   };
   bool leftValue = false, rightValue = false;
   const bool leftKnown = hasLeft && truth(left->second, leftValue);
   const bool rightKnown = hasRight && truth(right->second, rightValue);
   if (!leftKnown && !rightKnown) continue;

   const bool isAnd = instruction.operation == "&&";
   if ((leftKnown && leftValue != isAnd) ||
       (rightKnown && rightValue != isAnd)) {
    instruction.opcode = Opcode::Constant;
    instruction.literal = isAnd ? "false" : "true";
    instruction.operation.clear();
    instruction.operands.clear();
    instruction.sideEffect = false;
    instruction.mayTrap = false;
    ++statistics.booleanIdentitiesSimplified;
    changed = true;
    continue;
   }

   if (leftKnown) {
    replacements[instruction.result] = rhs;
   } else {
    replacements[instruction.result] = lhs;
   }
   ++statistics.booleanIdentitiesSimplified;
   changed = true;
  }
 }

 if (!replacements.empty()) {
  const auto resolve = [&](ValueId initial) {
   ValueId value = initial;
   auto found = replacements.find(value);
   std::size_t remaining = replacements.size() + 1;
   while (found != replacements.end() && remaining-- != 0) {
    value = found->second;
    found = replacements.find(value);
   }
   return value;
  };
  for (auto& block : function.blocks) {
   for (auto& instruction : block.instructions)
    for (auto& operand : instruction.operands) operand = resolve(operand);
   block.terminator.condition = resolve(block.terminator.condition);
   block.terminator.value = resolve(block.terminator.value);
  }
  for (auto& block : function.blocks) {
   const auto oldSize = block.instructions.size();
   block.instructions.erase(
    std::remove_if(block.instructions.begin(), block.instructions.end(),
     [&](const Instruction& instruction) {
      return instruction.result && replacements.count(instruction.result);
     }),
    block.instructions.end());
   statistics.instructionsRemoved += oldSize - block.instructions.size();
  }
 }
 return changed;
}



bool simplifyUnaryBooleanIdentities(Function& function,
                                    OptimizationStatistics& statistics) {
 Defs definitions;
 for (const auto& block : function.blocks)
  for (const auto& instruction : block.instructions)
   if (instruction.result) definitions[instruction.result] = &instruction;
 std::unordered_map<ValueId, ValueId> replacements;
 for (const auto& block : function.blocks) {
  for (const auto& instruction : block.instructions) {
   if (instruction.opcode != Opcode::Unary || instruction.type.kind != TypeKind::Bool ||
       instruction.operands.size() != 1 || instruction.sideEffect || instruction.mayTrap ||
       instruction.symbol != ir::InvalidSymbol ||
       (instruction.operation != "!" && instruction.operation != "not"))
    continue;
   const auto inner = definitions.find(instruction.operands.front());
   if (inner == definitions.end()) continue;
   const Instruction& nested = *inner->second;
   if (nested.opcode != Opcode::Unary || nested.type.kind != TypeKind::Bool ||
       nested.operands.size() != 1 || nested.sideEffect || nested.mayTrap ||
       nested.symbol != ir::InvalidSymbol ||
       (nested.operation != "!" && nested.operation != "not") ||
       !sameType(nested.type, instruction.type))
    continue;
   const auto base = definitions.find(nested.operands.front());
   if (base == definitions.end() || base->second->type.kind != TypeKind::Bool)
    continue;
   replacements.emplace(instruction.result, nested.operands.front());
  }
 }
 if (replacements.empty()) return false;
 const auto resolve = [&](ValueId initial) {
  ValueId value = initial;
  auto found = replacements.find(value);
  std::size_t remaining = replacements.size() + 1;
  while (found != replacements.end() && remaining-- != 0) {
   value = found->second;
   found = replacements.find(value);
  }
  return value;
 };
 for (auto& block : function.blocks) {
  for (auto& instruction : block.instructions)
   for (auto& operand : instruction.operands) operand = resolve(operand);
  block.terminator.condition = resolve(block.terminator.condition);
  block.terminator.value = resolve(block.terminator.value);
 }
 for (auto& block : function.blocks) {
  const auto oldSize = block.instructions.size();
  block.instructions.erase(
   std::remove_if(block.instructions.begin(), block.instructions.end(),
    [&](const Instruction& instruction) {
     return instruction.result && replacements.count(instruction.result);
    }),
   block.instructions.end());
  statistics.instructionsRemoved += oldSize - block.instructions.size();
 }
 statistics.booleanIdentitiesSimplified += replacements.size();
 return true;
}

bool eliminateRedundantCasts(Function& function,
                             OptimizationStatistics& statistics) {
 Defs definitions;
 for (const auto& block : function.blocks)
  for (const auto& instruction : block.instructions)
   if (instruction.result) definitions[instruction.result] = &instruction;

 std::unordered_map<ValueId, ValueId> replacements;
 for (const auto& block : function.blocks) {
  for (const auto& instruction : block.instructions) {
   if (instruction.opcode != Opcode::Cast || !instruction.result ||
       instruction.operands.size() != 1 || instruction.sideEffect ||
       instruction.mayTrap || instruction.symbol != ir::InvalidSymbol)
    continue;
   const auto source = definitions.find(instruction.operands.front());
   if (source == definitions.end()) continue;
   const Type& from = source->second->type;
   const Type& to = instruction.type;
   if (from.kind == TypeKind::Unknown || to.kind == TypeKind::Unknown ||
       from.kind != to.kind || from.name != to.name)
    continue;
   replacements.emplace(instruction.result, instruction.operands.front());
  }
 }
 if (replacements.empty()) return false;

 const auto resolve = [&](ValueId initial) {
  ValueId value = initial;
  auto found = replacements.find(value);
  std::size_t remaining = replacements.size() + 1;
  while (found != replacements.end() && remaining-- != 0) {
   value = found->second;
   found = replacements.find(value);
  }
  return value;
 };
 for (auto& block : function.blocks) {
  for (auto& instruction : block.instructions)
   for (auto& operand : instruction.operands) operand = resolve(operand);
  block.terminator.condition = resolve(block.terminator.condition);
  block.terminator.value = resolve(block.terminator.value);
 }
 for (auto& block : function.blocks) {
  const auto oldSize = block.instructions.size();
  block.instructions.erase(
   std::remove_if(block.instructions.begin(), block.instructions.end(),
    [&](const Instruction& instruction) {
     return instruction.result && replacements.count(instruction.result);
    }),
   block.instructions.end());
  statistics.redundantCastsRemoved += oldSize - block.instructions.size();
 }
 return true;
}

bool repairPhiNodes(Function& function, OptimizationStatistics& statistics) {
 std::unordered_map<BlockId,std::unordered_set<BlockId>> predecessors;
 std::unordered_set<BlockId> blockIds;
 for(const auto& block:function.blocks) blockIds.insert(block.id);
 for(const auto& block:function.blocks){
  const auto& term=block.terminator;
  if(term.kind==Terminator::Kind::Branch&&blockIds.count(term.first))
   predecessors[term.first].insert(block.id);
  else if(term.kind==Terminator::Kind::Conditional){
   if(blockIds.count(term.first))predecessors[term.first].insert(block.id);
   if(blockIds.count(term.second))predecessors[term.second].insert(block.id);
  }
 }
 bool changed=false;
 for(auto& block:function.blocks){
  for(auto it=block.instructions.begin();it!=block.instructions.end();){
   if(it->opcode!=Opcode::Phi){++it;continue;}
   std::vector<ValueId> values;
   std::vector<BlockId> incoming;
   for(std::size_t i=0;i<it->incomingBlocks.size()&&i<it->operands.size();++i){
    if(predecessors[block.id].count(it->incomingBlocks[i])){
     incoming.push_back(it->incomingBlocks[i]);
     values.push_back(it->operands[i]);
    }
   }
   if(incoming.size()!=it->incomingBlocks.size()||values.size()!=it->operands.size()){
    it->incomingBlocks=std::move(incoming);
    it->operands=std::move(values);
    changed=true;
   }
   if(it->operands.size()==1&&it->operands[0]!=it->result){
    const ValueId from=it->result,to=it->operands[0];
    for(auto& owner:function.blocks){
     for(auto& instruction:owner.instructions)
      for(auto& operand:instruction.operands)if(operand==from)operand=to;
     if(owner.terminator.condition==from)owner.terminator.condition=to;
     if(owner.terminator.value==from)owner.terminator.value=to;
    }
    it=block.instructions.erase(it);
    ++statistics.instructionsRemoved;
    ++statistics.phiNodesSimplified;
    changed=true;
   }else ++it;
  }
 }
 return changed;
}
VerificationResult Verifier::verify(const Module&m){
 VerificationResult r;
 auto err=[&](std::string s,const Function&f,BlockId b=0,ValueId v=0){r.diagnostics.push_back({std::move(s),f.name,b,v});};
 std::unordered_set<std::string> names;
 for(const auto&f:m.functions){
  if(f.name.empty()||!names.insert(f.name).second)err("empty or duplicate function name",f);
  if(f.blocks.empty()){err("function has no entry block",f);continue;}
  std::unordered_set<BlockId> blockIds;
  std::unordered_map<BlockId,const BasicBlock*> blocks;
  std::unordered_map<BlockId,std::unordered_set<BlockId>> predecessors;
  struct Def { BlockId block; std::size_t index; const Instruction* instruction; };
  std::unordered_map<ValueId,Def> defs;
  for(const auto&b:f.blocks){
   if(!b.id||!blockIds.insert(b.id).second)err("invalid or duplicate block ID",f,b.id);
   blocks.emplace(b.id,&b);
   for(std::size_t n=0;n<b.instructions.size();++n){
    const auto&i=b.instructions[n];
    if(produces(i)){
     if(!i.result||!defs.emplace(i.result,Def{b.id,n,&i}).second)err("invalid or duplicate SSA definition",f,b.id,i.result);
    }else if(i.result)err("void instruction defines a value",f,b.id,i.result);
   }
  }
  for(const auto&b:f.blocks){
   const auto&t=b.terminator;
   auto target=[&](BlockId id){if(!id||!blocks.count(id))err("branch targets unknown block",f,b.id);else predecessors[id].insert(b.id);};
   if(t.kind==Terminator::Kind::None)err("block has no terminator",f,b.id);
   if(t.kind==Terminator::Kind::Branch)target(t.first);
   if(t.kind==Terminator::Kind::Conditional){target(t.first);target(t.second);if(!t.condition)err("conditional branch lacks condition",f,b.id);}
  }
  // Iterative dominator computation over the reachable CFG.
  std::unordered_set<BlockId> reachable;
  std::vector<BlockId> pending{f.blocks.front().id};
  while(!pending.empty()){
   auto id=pending.back();pending.pop_back();
   if(!reachable.insert(id).second)continue;
   auto it=blocks.find(id);if(it==blocks.end())continue;
   const auto&t=it->second->terminator;
   if(t.kind==Terminator::Kind::Branch)pending.push_back(t.first);
   if(t.kind==Terminator::Kind::Conditional){pending.push_back(t.first);pending.push_back(t.second);}
  }
  std::unordered_map<BlockId,std::unordered_set<BlockId>> dom;
  for(auto id:reachable)dom[id]=(id==f.blocks.front().id)?std::unordered_set<BlockId>{id}:reachable;
  bool changed=true;
  while(changed){
   changed=false;
   for(auto id:reachable){
    if(id==f.blocks.front().id)continue;
    std::unordered_set<BlockId> next;
    bool first=true;
    for(auto pred:predecessors[id])if(reachable.count(pred)){
     if(first){next=dom[pred];first=false;}
     else for(auto it=next.begin();it!=next.end();)if(!dom[pred].count(*it))it=next.erase(it);else ++it;
    }
    next.insert(id);
    if(next!=dom[id]){dom[id]=std::move(next);changed=true;}
   }
  }
  auto checkUse=[&](ValueId value,BlockId useBlock,std::size_t useIndex){
   auto it=defs.find(value);
   if(!value||it==defs.end()){err("use of undefined SSA value",f,useBlock,value);return;}
   const Def&d=it->second;
   if(d.block==useBlock){if(d.index>=useIndex)err("SSA value used before its definition",f,useBlock,value);}
   else if(reachable.count(useBlock)&&(!reachable.count(d.block)||!dom[useBlock].count(d.block)))
    err("SSA definition does not dominate its use",f,useBlock,value);
  };
  for(const auto&b:f.blocks){
   bool sawNonPhi=false;
   for(std::size_t n=0;n<b.instructions.size();++n){
    const auto& instruction=b.instructions[n];
    if(instruction.opcode==Opcode::Phi){
     if(instruction.incomingBlocks.empty())err("phi has no incoming edges",f,b.id,instruction.result);
     if(sawNonPhi)err("phi instructions must precede non-phi instructions",f,b.id,instruction.result);
     if(instruction.operands.size()!=instruction.incomingBlocks.size())
      err("phi operand and predecessor counts differ",f,b.id,instruction.result);
     std::unordered_set<BlockId> incoming;
     for(std::size_t k=0;k<instruction.incomingBlocks.size();++k){
      const auto pred=instruction.incomingBlocks[k];
      if(!incoming.insert(pred).second)err("phi has duplicate incoming predecessor",f,b.id,instruction.result);
      if(!predecessors[b.id].count(pred))err("phi incoming block is not a CFG predecessor",f,b.id,instruction.result);
      if(k<instruction.operands.size()){
       auto predBlock=blocks.find(pred);
       if(predBlock==blocks.end())err("phi references unknown predecessor",f,b.id,instruction.result);
       else {
        checkUse(instruction.operands[k],pred,predBlock->second->instructions.size());
        auto definition=defs.find(instruction.operands[k]);
        if(definition!=defs.end() &&
           !sameType(definition->second.instruction->type, instruction.type))
         err("phi incoming value type does not match phi result type",f,b.id,instruction.result);
       }
      }
     }
     if(incoming!=predecessors[b.id])err("phi incoming blocks do not match CFG predecessors",f,b.id,instruction.result);
    }else{
     sawNonPhi=true;
     if(!instruction.incomingBlocks.empty())err("non-phi instruction has incoming predecessor metadata",f,b.id,instruction.result);
     std::size_t expectedOperands = 0;
     bool fixedArity = true;
     switch (instruction.opcode) {
     case Opcode::Unary:
     case Opcode::Cast:
     case Opcode::Load:
     case Opcode::GetField:
     case Opcode::TaskGet:
     case Opcode::IteratorBegin:
     case Opcode::IteratorHasNext:
     case Opcode::IteratorNext:
         expectedOperands = 1;
         break;
     case Opcode::GetIndex:
     case Opcode::Binary:
     case Opcode::SetField:
     case Opcode::Store:
         expectedOperands = 2;
         break;
     case Opcode::SetIndex:
         expectedOperands = 3;
         break;
     case Opcode::Constant:
     case Opcode::Parameter:
     case Opcode::Undef:
     case Opcode::FunctionReference:
     case Opcode::Allocate:
         expectedOperands = 0;
         break;
     default:
         fixedArity = false;
         break;
     }
     if (fixedArity && instruction.operands.size() != expectedOperands)
         err("instruction operand count does not match opcode arity",f,b.id,instruction.result);
     if (instruction.opcode == Opcode::IndirectCall && instruction.operands.empty())
         err("indirect call requires a callee operand",f,b.id,instruction.result);
     if (instruction.symbol == ir::InvalidSymbol &&
         instruction.opcode == Opcode::Unary && instruction.operands.size() == 1 &&
         (instruction.operation == "!" || instruction.operation == "not")) {
         const auto operand = defs.find(instruction.operands.front());
         if (instruction.type.kind != TypeKind::Bool ||
             (operand != defs.end() && operand->second.instruction->type.kind != TypeKind::Bool))
             err("logical negation requires boolean operand and result types",f,b.id,instruction.result);
     }
     if (instruction.symbol == ir::InvalidSymbol &&
         instruction.opcode == Opcode::Binary && instruction.operands.size() == 2) {
         const auto& operation = instruction.operation;
         const bool logical = operation == "&&" || operation == "and" ||
             operation == "||" || operation == "or" || operation == "^^";
         const bool comparison = operation == "==" || operation == "!=" ||
             operation == "<" || operation == "<=" || operation == ">" || operation == ">=";
         if (logical) {
             const auto left = defs.find(instruction.operands[0]);
             const auto right = defs.find(instruction.operands[1]);
             if (instruction.type.kind != TypeKind::Bool ||
                 (left != defs.end() && left->second.instruction->type.kind != TypeKind::Bool) ||
                 (right != defs.end() && right->second.instruction->type.kind != TypeKind::Bool))
                 err("logical binary operation requires boolean operand and result types",f,b.id,instruction.result);
         } else if (comparison && instruction.type.kind != TypeKind::Bool) {
             err("comparison result type must be boolean",f,b.id,instruction.result);
         }
     }
     for(auto value:instruction.operands)checkUse(value,b.id,n);
    }
   }
   const auto&t=b.terminator;
   if(t.condition){
    checkUse(t.condition,b.id,b.instructions.size());
    if(t.kind==Terminator::Kind::Conditional){
     auto condition=defs.find(t.condition);
     if(condition!=defs.end()&&condition->second.instruction->type.kind!=TypeKind::Bool)
      err("conditional branch condition is not boolean (type " + std::to_string(static_cast<int>(condition->second.instruction->type.kind)) + ":" + condition->second.instruction->type.name + ", value " + std::to_string(t.condition) + ")",f,b.id,t.condition);
    }
   }
   if(t.value)checkUse(t.value,b.id,b.instructions.size());
   if(t.kind==Terminator::Kind::Return){
    if(f.returnType.kind==TypeKind::Void&&t.value)
     err("void function returns a value",f,b.id,t.value);
    else if(f.returnType.kind!=TypeKind::Void&&f.returnType.kind!=TypeKind::Unknown&&!t.value)
     err("non-void function returns no value",f,b.id);
    else if(t.value&&f.returnType.kind!=TypeKind::Unknown){
     auto returned=defs.find(t.value);
     if(returned!=defs.end()&&!sameType(returned->second.instruction->type, f.returnType))
      err("return value type does not match function return type (value " +
          std::to_string(static_cast<int>(returned->second.instruction->type.kind)) + ":" +
          returned->second.instruction->type.name + ", function " +
          std::to_string(static_cast<int>(f.returnType.kind)) + ":" + f.returnType.name + ")",
          f,b.id,t.value);
    }
   }
  }
 }
 return r;
}
DemandAnalysis::Result DemandAnalysis::run(const Function&f){
 Result r;if(f.blocks.empty())return r;
 std::unordered_map<BlockId,const BasicBlock*> bm;for(const auto&b:f.blocks)bm[b.id]=&b;
 std::unordered_set<BlockId> reach;std::vector<BlockId>w{f.blocks.front().id};
 while(!w.empty()){auto id=w.back();w.pop_back();if(!reach.insert(id).second)continue;auto it=bm.find(id);if(it==bm.end())continue;auto&t=it->second->terminator;if(t.kind==Terminator::Kind::Branch)w.push_back(t.first);if(t.kind==Terminator::Kind::Conditional){w.push_back(t.first);w.push_back(t.second);}}
 Defs defs;for(const auto&b:f.blocks)if(reach.count(b.id))for(const auto&i:b.instructions)if(i.result)defs[i.result]=&i;
 std::unordered_set<ValueId> live;std::vector<ValueId>todo;
 for(const auto&b:f.blocks)if(reach.count(b.id)){if(b.terminator.value)todo.push_back(b.terminator.value);if(b.terminator.condition)todo.push_back(b.terminator.condition);for(const auto&i:b.instructions)if(!removable(i))for(auto v:i.operands)todo.push_back(v);}
 while(!todo.empty()){auto v=todo.back();todo.pop_back();if(!live.insert(v).second)continue;auto it=defs.find(v);if(it!=defs.end())for(auto x:it->second->operands)todo.push_back(x);}
 r.demandedValues.assign(live.begin(),live.end());r.reachableBlocks.assign(reach.begin(),reach.end());std::sort(r.demandedValues.begin(),r.demandedValues.end());std::sort(r.reachableBlocks.begin(),r.reachableBlocks.end());return r;
}
namespace {
bool eliminateCommonExpressions(Function& function, OptimizationStatistics& statistics) {
 if (function.blocks.empty()) return false;
 std::unordered_map<ValueId, ValueId> replacements;
 const auto resolve = [&](ValueId value) {
  std::size_t remaining = replacements.size() + 1;
  while (value && remaining--) {
   const auto found = replacements.find(value);
   if (found == replacements.end() || found->second == value) break;
   value = found->second;
  }
  return value;
 };
 bool changed = false;
 for (auto& block : function.blocks) {
  std::unordered_map<std::string, ValueId> expressions;
  std::vector<Instruction> retained;
  retained.reserve(block.instructions.size());
  for (auto instruction : block.instructions) {
   for (auto& operand : instruction.operands) operand = resolve(operand);
   const bool eligible = instruction.result && !instruction.sideEffect &&
       !instruction.mayTrap &&
       (instruction.opcode == Opcode::Constant ||
        instruction.opcode == Opcode::Unary ||
        instruction.opcode == Opcode::Binary ||
        instruction.opcode == Opcode::Cast ||
        instruction.opcode == Opcode::FunctionReference);
   if (!eligible) {
    retained.push_back(std::move(instruction));
    continue;
   }
   std::string key;
   key += std::to_string(static_cast<unsigned>(instruction.opcode));
   key.push_back('|');
   key += std::to_string(static_cast<unsigned>(instruction.type.kind));
   key.push_back(':');
   key += std::to_string(instruction.type.name.size());
   key.push_back(':');
   key += instruction.type.name;
   key.push_back('|');
   key += std::to_string(instruction.operation.size());
   key.push_back(':');
   key += instruction.operation;
   key.push_back('|');
   key += std::to_string(instruction.literal.size());
   key.push_back(':');
   key += instruction.literal;
   key.push_back('|');
   key += std::to_string(instruction.symbol);
   key.push_back('|');
   for (ValueId operand : instruction.operands) {
    key += std::to_string(operand);
    key.push_back(',');
   }
   const auto found = expressions.find(key);
   if (found != expressions.end()) {
    replacements.emplace(instruction.result, resolve(found->second));
    ++statistics.commonExpressionsEliminated;
    changed = true;
   } else {
    expressions.emplace(std::move(key), instruction.result);
    retained.push_back(std::move(instruction));
   }
  }
  if (retained.size() != block.instructions.size())
   block.instructions = std::move(retained);
 }
 if (changed) {
  for (auto& block : function.blocks) {
   for (auto& instruction : block.instructions)
    for (auto& operand : instruction.operands) operand = resolve(operand);
   block.terminator.condition = resolve(block.terminator.condition);
   block.terminator.value = resolve(block.terminator.value);
  }
 }
 return changed;
}
} // namespace

OptimizationResult Optimizer::run(Module&m,bool verifyInput){
 OptimizationResult r;auto initial=Verifier::verify(m);if(verifyInput&&!initial.ok()){r.diagnostics=std::move(initial.diagnostics);return r;}
 for(auto&f:m.functions){if(f.blocks.empty())continue;++r.statistics.passesExecuted;
 auto reach=DemandAnalysis::run(f).reachableBlocks;std::unordered_set<BlockId> rb(reach.begin(),reach.end());
 auto n=f.blocks.size();f.blocks.erase(std::remove_if(f.blocks.begin(),f.blocks.end(),[&](const BasicBlock&b){return !rb.count(b.id);}),f.blocks.end());r.statistics.blocksRemoved+=n-f.blocks.size();
 repairPhiNodes(f,r.statistics);
 bool changed=true;while(changed){changed=false;Defs defs;for(const auto&b:f.blocks)for(const auto&i:b.instructions)if(i.result)defs[i.result]=&i;
 for(auto&b:f.blocks)for(auto&i:b.instructions){std::string lit;if(fold(i,defs,lit)){i.opcode=Opcode::Constant;i.literal=std::move(lit);i.operation.clear();i.operands.clear();++r.statistics.constantsFolded;changed=true;}}
 if(simplifyIntegerIdentities(f,r.statistics))changed=true;
 if(simplifyUnaryIntegerIdentities(f,r.statistics))changed=true;
 if(simplifyBooleanIdentities(f,r.statistics))changed=true;
 if(simplifyUnaryBooleanIdentities(f,r.statistics))changed=true;
 if(eliminateRedundantCasts(f,r.statistics))changed=true;
 if(eliminateCommonExpressions(f,r.statistics))changed=true;
 defs.clear();for(const auto&b:f.blocks)for(const auto&i:b.instructions)if(i.result)defs[i.result]=&i;
 for(auto&b:f.blocks)if(b.terminator.kind==Terminator::Kind::Conditional){auto it=defs.find(b.terminator.condition);if(it!=defs.end()&&it->second->opcode==Opcode::Constant){auto&s=it->second->literal;if(s=="true"||s=="false"||s=="1"||s=="0"){bool yes=s=="true"||s=="1";b.terminator.first=yes?b.terminator.first:b.terminator.second;b.terminator.second=0;b.terminator.condition=0;b.terminator.kind=Terminator::Kind::Branch;++r.statistics.branchesFolded;changed=true;}}}
 auto d=DemandAnalysis::run(f);std::unordered_set<ValueId> live(d.demandedValues.begin(),d.demandedValues.end());
 for(auto&b:f.blocks){auto old=b.instructions.size();b.instructions.erase(std::remove_if(b.instructions.begin(),b.instructions.end(),[&](const Instruction&i){return removable(i)&&!live.count(i.result);}),b.instructions.end());auto removed=old-b.instructions.size();r.statistics.instructionsRemoved+=removed;if(removed)changed=true;}
 auto rr=DemandAnalysis::run(f).reachableBlocks;std::unordered_set<BlockId> still(rr.begin(),rr.end());auto old=f.blocks.size();f.blocks.erase(std::remove_if(f.blocks.begin(),f.blocks.end(),[&](const BasicBlock&b){return !still.count(b.id);}),f.blocks.end());r.statistics.blocksRemoved+=old-f.blocks.size();if(old!=f.blocks.size())changed=true;
 if(repairPhiNodes(f,r.statistics))changed=true;
 }}
 r.diagnostics=Verifier::verify(m).diagnostics;return r;
}

namespace {
Type lowerType(const ir::Type& type) {
    switch (type.kind) {
    case ir::TypeKind::Void: return {TypeKind::Void, type.name};
    case ir::TypeKind::Bool: return {TypeKind::Bool, type.name};
    case ir::TypeKind::Int: return {TypeKind::Int, type.name};
    case ir::TypeKind::Float: return {TypeKind::Float, type.name};
    case ir::TypeKind::String: return {TypeKind::String, type.name};
    case ir::TypeKind::Aggregate: return {TypeKind::Aggregate, type.name};
    case ir::TypeKind::Pointer: return {TypeKind::Pointer, type.name};
    case ir::TypeKind::Array: return {TypeKind::Array, type.name};
    case ir::TypeKind::Enum: return {TypeKind::Enum, type.name};
    case ir::TypeKind::Task: return {TypeKind::Task, type.name};
    case ir::TypeKind::Iterator: return {TypeKind::Iterator, type.name};
    case ir::TypeKind::Null: return {TypeKind::Null, type.name};
    default: return {TypeKind::Unknown, type.name};
    }
}

bool hasSideEffects(ir::Opcode opcode) {
    switch (opcode) {
    case ir::Opcode::Store: case ir::Opcode::Call: case ir::Opcode::IndirectCall:
    case ir::Opcode::Allocate: case ir::Opcode::ArrayConstruct: case ir::Opcode::EnumConstruct: case ir::Opcode::TaskConstruct:
    case ir::Opcode::IteratorBegin: case ir::Opcode::IteratorHasNext:
    case ir::Opcode::IteratorNext:
    case ir::Opcode::SetMember: case ir::Opcode::SetIndex:
        return true;
    default: return false;
    }
}

bool mayTrap(const ir::Instruction& instruction) {
    return instruction.opcode == ir::Opcode::Load ||
           instruction.opcode == ir::Opcode::ArrayConstruct ||
           instruction.opcode == ir::Opcode::Call ||
           instruction.opcode == ir::Opcode::IndirectCall ||
           instruction.opcode == ir::Opcode::GetMember ||
           instruction.opcode == ir::Opcode::GetIndex ||
           instruction.opcode == ir::Opcode::TaskGet ||
           instruction.opcode == ir::Opcode::IteratorNext ||
           instruction.text == "/" || instruction.text == "%";
}

bool mapOpcode(ir::Opcode source, Opcode& target) {
    switch (source) {
    case ir::Opcode::Constant: target = Opcode::Constant; return true;
    case ir::Opcode::ArrayConstruct: target = Opcode::Array; return true;
    case ir::Opcode::EnumConstruct: target = Opcode::Enum; return true;
    case ir::Opcode::TaskConstruct: target = Opcode::TaskConstruct; return true;
    case ir::Opcode::TaskGet: target = Opcode::TaskGet; return true;
    case ir::Opcode::FunctionReference: target = Opcode::FunctionReference; return true;
    case ir::Opcode::Allocate: target = Opcode::Allocate; return true;
    case ir::Opcode::Load: target = Opcode::Load; return true;
    case ir::Opcode::Store: target = Opcode::Store; return true;
    case ir::Opcode::Unary: target = Opcode::Unary; return true;
    case ir::Opcode::Binary: target = Opcode::Binary; return true;
    case ir::Opcode::Call: target = Opcode::Call; return true;
    case ir::Opcode::IndirectCall: target = Opcode::IndirectCall; return true;
    case ir::Opcode::GetMember: target = Opcode::GetField; return true;
    case ir::Opcode::SetMember: target = Opcode::SetField; return true;
    case ir::Opcode::GetIndex: target = Opcode::GetIndex; return true;
    case ir::Opcode::SetIndex: target = Opcode::SetIndex; return true;
    case ir::Opcode::IteratorBegin: target = Opcode::IteratorBegin; return true;
    case ir::Opcode::IteratorHasNext: target = Opcode::IteratorHasNext; return true;
    case ir::Opcode::IteratorNext: target = Opcode::IteratorNext; return true;
    }
    return false;
}
} // namespace

pipeline::StageResult Generator::run(const ir::Module& source, Module& output) {
    pipeline::StageResult stage;
    stage.stage = "SIL generation";
    output = Module{};
    output.name = source.name + ".sil";
    for (const auto& sourceFunction : source.functions) {
        if (sourceFunction.external) continue;
        if (sourceFunction.blocks.empty()) {
            stage.state = pipeline::StageState::Failed;
            stage.diagnostics.push_back("defined function has no blocks: " + sourceFunction.name);
            continue;
        }
        Function function;
        function.symbol = sourceFunction.symbol;
        function.name = sourceFunction.name;
        function.returnType = sourceFunction.isAsync
            ? Type{TypeKind::Task, "Task<" + sourceFunction.returnType.name + ">"}
            : lowerType(sourceFunction.returnType);
        function.isAsync = sourceFunction.isAsync;
        function.isGenericTemplate = sourceFunction.isGenericTemplate;
        function.genericSpecializationOf = sourceFunction.genericSpecializationOf;
        function.genericParameters = sourceFunction.genericParameters;
        function.blocks.reserve(sourceFunction.blocks.size());
        for (const auto& sourceBlock : sourceFunction.blocks) {
            BasicBlock block;
            block.id = sourceBlock.id;
            block.name = sourceBlock.name;
            function.blocks.push_back(std::move(block));
        }
        auto& entry = function.blocks.front();
        auto addParameter = [&](ir::ValueId value, const ir::Type& type,
                                const std::string& name, ir::SymbolId symbol) {
            Instruction parameter;
            parameter.opcode = Opcode::Parameter;
            parameter.result = value;
            parameter.type = lowerType(type);
            parameter.literal = name;
            parameter.symbol = symbol;
            entry.instructions.push_back(std::move(parameter));
            function.nextValue = std::max(function.nextValue,
                static_cast<ValueId>(value == std::numeric_limits<ValueId>::max()
                    ? value : value + 1));
        };
        for (const auto& parameter : sourceFunction.parameters)
            addParameter(parameter.value, parameter.type, parameter.name, parameter.symbol);
        for (const auto& capture : sourceFunction.captures)
            addParameter(capture.value, capture.type, capture.name, capture.symbol);

        for (std::size_t blockIndex = 0; blockIndex < sourceFunction.blocks.size(); ++blockIndex) {
            const auto& sourceBlock = sourceFunction.blocks[blockIndex];
            auto& block = function.blocks[blockIndex];
            for (const auto& sourceInstruction : sourceBlock.instructions) {
                Opcode opcode;
                if (!mapOpcode(sourceInstruction.opcode, opcode)) {
                    stage.state = pipeline::StageState::Failed;
                    stage.diagnostics.push_back("unsupported IR opcode in SIL generation: " +
                        std::to_string(static_cast<int>(sourceInstruction.opcode)) +
                        " in " + sourceFunction.name);
                    continue;
                }
                Instruction instruction;
                instruction.opcode = opcode;
                instruction.result = sourceInstruction.result;
                instruction.type = sourceInstruction.opcode == ir::Opcode::TaskConstruct
                    ? Type{TypeKind::Task, "Task<" + sourceInstruction.type.name + ">"}
                    : lowerType(sourceInstruction.type);
                instruction.operands = sourceInstruction.operands;
                instruction.operation = sourceInstruction.text;
                if (sourceInstruction.opcode == ir::Opcode::Constant)
                    instruction.literal = sourceInstruction.text;
                instruction.sideEffect = hasSideEffects(sourceInstruction.opcode);
                // A resolved operator is a user-defined call. Until semantic
                // purity is represented explicitly, retain it as effectful so
                // DCE and CSE cannot erase or merge observable operator bodies.
                if (sourceInstruction.symbol != ir::InvalidSymbol &&
                    (sourceInstruction.opcode == ir::Opcode::Unary ||
                     sourceInstruction.opcode == ir::Opcode::Binary))
                    instruction.sideEffect = true;
                instruction.mayTrap = mayTrap(sourceInstruction);
                instruction.symbol = sourceInstruction.symbol;
                block.instructions.push_back(std::move(instruction));
                if (sourceInstruction.result != ir::InvalidValue) {
                    if (sourceInstruction.result == std::numeric_limits<ValueId>::max())
                        function.nextValue = sourceInstruction.result;
                    else
                        function.nextValue = std::max(function.nextValue,
                            static_cast<ValueId>(sourceInstruction.result + 1));
                }
            }
            const auto& sourceTerminator = sourceBlock.terminator;
            switch (sourceTerminator.kind) {
            case ir::Terminator::Kind::Branch:
                block.terminator.kind = Terminator::Kind::Branch;
                block.terminator.first = sourceTerminator.first;
                break;
            case ir::Terminator::Kind::ConditionalBranch:
                block.terminator.kind = Terminator::Kind::Conditional;
                block.terminator.condition = sourceTerminator.condition;
                block.terminator.first = sourceTerminator.first;
                block.terminator.second = sourceTerminator.second;
                break;
            case ir::Terminator::Kind::Return:
                block.terminator.kind = Terminator::Kind::Return;
                block.terminator.value = sourceTerminator.value;
                break;
            case ir::Terminator::Kind::Unreachable:
                block.terminator.kind = Terminator::Kind::Unreachable;
                break;
            case ir::Terminator::Kind::None:
                stage.state = pipeline::StageState::Failed;
                stage.diagnostics.push_back("unterminated IR block in SIL generation: " +
                                            sourceFunction.name);
                break;
            }
        }
        output.functions.push_back(std::move(function));
    }
    if (stage.state != pipeline::StageState::Failed) {
        const auto verification = Verifier::verify(output);
        if (!verification.ok()) {
            stage.state = pipeline::StageState::Failed;
            for (const auto& diagnostic : verification.diagnostics)
                stage.diagnostics.push_back(diagnostic.message + " in " + diagnostic.function);
        } else {
            stage.state = pipeline::StageState::Implemented;
        }
    }
    return stage;
}

pipeline::StageResult Generator::run(const thir::Module& typed,
                                     const ir::Module& source, Module& output) {
    pipeline::StageResult failed;
    failed.stage = "SIL generation";

    if (typed.root == hir::InvalidNode ||
        typed.root != typed.source.root ||
        typed.nodes.size() != typed.source.nodes.size()) {
        failed.state = pipeline::StageState::Failed;
        failed.diagnostics.push_back(
            "typed THIR does not preserve the complete source HIR node sequence");
        return failed;
    }

    // SIL generation still lowers executable CFG and instructions from IR,
    // because THIR currently carries typed node facts rather than executable
    // basic blocks. However, the typed overload must validate that IR function
    // signatures agree with the semantic function declarations in THIR; it
    // must not silently ignore the typed input.
    std::unordered_map<semantic::SymbolId, const thir::TypedNode*> typedFunctions;
    for (std::size_t index = 0; index < typed.nodes.size(); ++index) {
        const auto& sourceNode = typed.source.nodes[index];
        const auto& typedNode = typed.nodes[index];
        if (sourceNode.id != typedNode.id ||
            sourceNode.id != static_cast<hir::NodeId>(index + 1)) {
            failed.state = pipeline::StageState::Failed;
            failed.diagnostics.push_back("THIR node identity does not match its HIR source");
            return failed;
        }
        if (sourceNode.kind != hir::NodeKind::Function || !typedNode.hasSymbol)
            continue;
        if (!typedFunctions.emplace(typedNode.symbol, &typedNode).second) {
            failed.state = pipeline::StageState::Failed;
            failed.diagnostics.push_back(
                "THIR contains duplicate typed declarations for one function symbol");
            return failed;
        }
    }

    const auto lowerTypedType = [](const thir::Type& sourceType) {
        Type lowered;
        const auto genericArgument = [&](const std::string& prefix) {
            const auto& spelling = sourceType.spelling;
            if (spelling.compare(0, prefix.size(), prefix) == 0 &&
                spelling.size() > prefix.size() && spelling.back() == '>')
                return spelling.substr(prefix.size(), spelling.size() - prefix.size() - 1);
            return spelling;
        };
        switch (sourceType.category) {
        case thir::TypeCategory::Void: lowered.kind = TypeKind::Void; break;
        case thir::TypeCategory::Boolean: lowered.kind = TypeKind::Bool; break;
        case thir::TypeCategory::Integer: lowered.kind = TypeKind::Int; break;
        case thir::TypeCategory::Floating: lowered.kind = TypeKind::Float; break;
        case thir::TypeCategory::String: lowered.kind = TypeKind::String; break;
        case thir::TypeCategory::Array:
            lowered.kind = TypeKind::Array;
            lowered.name = genericArgument("Array<");
            if (lowered.name == sourceType.spelling)
                lowered.name = genericArgument("array<");
            return lowered;
        case thir::TypeCategory::Tuple: lowered.kind = TypeKind::Aggregate; break;
        case thir::TypeCategory::Function: lowered.kind = TypeKind::Pointer; break;
        case thir::TypeCategory::Aggregate: lowered.kind = TypeKind::Aggregate; break;
        case thir::TypeCategory::Enum: lowered.kind = TypeKind::Enum; break;
        case thir::TypeCategory::Pointer:
            lowered.kind = TypeKind::Pointer;
            lowered.name = !sourceType.spelling.empty() &&
                           sourceType.spelling.back() == '*'
                ? sourceType.spelling.substr(0, sourceType.spelling.size() - 1)
                : sourceType.spelling;
            return lowered;
        case thir::TypeCategory::Task:
            lowered.kind = TypeKind::Task;
            lowered.name = genericArgument("Task<");
            return lowered;
        case thir::TypeCategory::Iterator:
            lowered.kind = TypeKind::Iterator;
            lowered.name = genericArgument("Iterator<");
            return lowered;
        case thir::TypeCategory::Null: lowered.kind = TypeKind::Null; break;
        case thir::TypeCategory::Never: lowered.kind = TypeKind::Void; break;
        case thir::TypeCategory::Unknown: lowered.kind = TypeKind::Unknown; break;
        }
        lowered.name = sourceType.spelling;
        return lowered;
    };

    for (const auto& function : source.functions) {
        if (function.external) continue;
        const semantic::SymbolId declarationSymbol =
            function.genericSpecializationOf != ir::InvalidSymbol
                ? function.genericSpecializationOf : function.symbol;
        const auto declaration = typedFunctions.find(declarationSymbol);
        if (declaration == typedFunctions.end()) {
            // The IR generator synthesizes module initialization functions after
            // THIR lowering. They have no source-level THIR declaration to match.
            if (function.name.rfind("__argon_module_init", 0) == 0) continue;
            failed.state = pipeline::StageState::Failed;
            failed.diagnostics.push_back(
                "IR function has no matching typed THIR declaration: " + function.name);
            return failed;
        }
        const auto* typedFunction = declaration->second;
        if (typedFunction->hasType &&
            function.genericSpecializationOf == ir::InvalidSymbol &&
            !function.isGenericTemplate) {
            const Type typedReturn = lowerTypedType(typedFunction->type);
            if (!sameType(typedReturn, lowerType(function.returnType))) {
                failed.state = pipeline::StageState::Failed;
                failed.diagnostics.push_back(
                    "typed THIR return type disagrees with IR function signature: " +
                    function.name);
                return failed;
            }
        }
        if (function.genericSpecializationOf == ir::InvalidSymbol) {
            if (typedFunction->parameters.size() != function.parameters.size() ||
                typedFunction->parameterTypes.size() != function.parameters.size()) {
                failed.state = pipeline::StageState::Failed;
                failed.diagnostics.push_back(
                    "typed THIR parameter count/type facts disagree with IR function signature: " +
                    function.name);
                return failed;
            }
            for (std::size_t index = 0; index < function.parameters.size(); ++index) {
                if (typedFunction->parameters[index] != function.parameters[index].symbol) {
                    failed.state = pipeline::StageState::Failed;
                    failed.diagnostics.push_back(
                        "typed THIR parameter order disagrees with IR function signature: " +
                        function.name);
                    return failed;
                }
                if (!function.isGenericTemplate &&
                    typedFunction->parameterTypes[index].category !=
                        thir::TypeCategory::Unknown) {
                    const Type typedParameter =
                        lowerTypedType(typedFunction->parameterTypes[index]);
                    if (!sameType(typedParameter, lowerType(function.parameters[index].type))) {
                        failed.state = pipeline::StageState::Failed;
                        failed.diagnostics.push_back(
                            "typed THIR parameter type disagrees with IR function signature: " +
                            function.name + " parameter " + std::to_string(index));
                        return failed;
                    }
                }
            }
        }
    }
    return run(source, output);
}


pipeline::StageResult Generator::run() { return pipeline::scaffolded("SIL generation requires typed THIR input"); }
pipeline::StageResult Verifier::run() { return pipeline::scaffolded("SIL verifier requires a SIL module"); }
pipeline::StageResult Verifier::runStage(const Module& module) {
 auto checked=verify(module); pipeline::StageResult result;
 result.stage="SIL verifier"; result.state=checked.ok()?pipeline::StageState::Implemented:pipeline::StageState::Failed;
 for(const auto& diagnostic:checked.diagnostics) result.diagnostics.push_back(diagnostic.function+": "+diagnostic.message);
 return result;
}
pipeline::StageResult DemandAnalysis::run() { return pipeline::scaffolded("SIL demand analysis requires a SIL function"); }
pipeline::StageResult DemandAnalysis::runStage(const Function& function) {
 pipeline::StageResult result; result.stage="SIL demand analysis";
 Module module; module.functions.push_back(function);
 auto validation=Verifier::verify(module);
 if(!validation.ok()){
  result.state=pipeline::StageState::Failed;
  for(const auto& diagnostic:validation.diagnostics)
   result.diagnostics.push_back(diagnostic.function+": "+diagnostic.message);
  return result;
 }
 auto analysis=run(function); (void)analysis;
 result.state=pipeline::StageState::Implemented;
 return result;
}
pipeline::StageResult Optimizer::run() { return pipeline::scaffolded("SIL optimizer requires a SIL module"); }
pipeline::StageResult Optimizer::runStage(Module& module, bool verifyInput) {
 auto optimized=run(module,verifyInput); pipeline::StageResult result;
 result.stage="SIL optimizer"; result.state=optimized.ok()?pipeline::StageState::Implemented:pipeline::StageState::Failed;
 for(const auto& diagnostic:optimized.diagnostics) result.diagnostics.push_back(diagnostic.function+": "+diagnostic.message);
 return result;
}
} // namespace argonc::sil
