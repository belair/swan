#include "basicc/sil/SIL.hpp"
#include <cassert>

using namespace basicc::sil;
static Type i64(){return {TypeKind::Int,"i64"};}
static Function arithmetic(){
 Function f;f.name="fold";BasicBlock b;b.id=1;b.name="entry";
 Instruction a;a.opcode=Opcode::Constant;a.result=1;a.type=i64();a.literal="20";
 Instruction c;c.opcode=Opcode::Constant;c.result=2;c.type=i64();c.literal="22";
 Instruction add;add.opcode=Opcode::Binary;add.result=3;add.type=i64();add.operation="+";add.operands={1,2};
 b.instructions={a,c,add};b.terminator.kind=Terminator::Kind::Return;b.terminator.value=3;f.blocks={b};f.nextValue=4;return f;

 // Phi inputs are attached to predecessor edges and must cover the CFG exactly.
 Module phiModule;Function pf;pf.name="phi";
 BasicBlock pe;pe.id=1;Instruction pc;pc.opcode=Opcode::Constant;pc.result=1;pc.type={TypeKind::Bool,"bool"};pc.literal="true";pe.instructions={pc};pe.terminator.kind=Terminator::Kind::Conditional;pe.terminator.condition=1;pe.terminator.first=2;pe.terminator.second=3;
 BasicBlock pleft;pleft.id=2;Instruction plv;plv.opcode=Opcode::Constant;plv.result=2;plv.type=i64();plv.literal="10";pleft.instructions={plv};pleft.terminator.kind=Terminator::Kind::Branch;pleft.terminator.first=4;
 BasicBlock pright;pright.id=3;Instruction prv;prv.opcode=Opcode::Constant;prv.result=3;prv.type=i64();prv.literal="20";pright.instructions={prv};pright.terminator.kind=Terminator::Kind::Branch;pright.terminator.first=4;
 BasicBlock pmerge;pmerge.id=4;Instruction phi;phi.opcode=Opcode::Phi;phi.result=4;phi.type=i64();phi.operands={2,3};phi.incomingBlocks={2,3};pmerge.instructions={phi};pmerge.terminator.kind=Terminator::Kind::Return;pmerge.terminator.value=4;
 pf.blocks={pe,pleft,pright,pmerge};phiModule.functions={pf};assert(Verifier::verify(phiModule).ok());
 phiModule.functions[0].blocks[3].instructions[0].incomingBlocks={2};
 assert(!Verifier::verify(phiModule).ok());
 phiModule.functions[0].blocks[3].instructions[0].incomingBlocks={2,3};
 phiModule.functions[0].blocks[3].instructions[0].operands={1,3};
 assert(!Verifier::verify(phiModule).ok());


 // Branch simplification uses boolean constants and then prunes the dead edge.
 Module branchModule;Function branchFunction;branchFunction.name="branch";
 BasicBlock be;be.id=1;Instruction truth;truth.opcode=Opcode::Constant;truth.result=1;truth.type={TypeKind::Bool,"bool"};truth.literal="true";be.instructions={truth};be.terminator.kind=Terminator::Kind::Conditional;be.terminator.condition=1;be.terminator.first=2;be.terminator.second=3;
 BasicBlock bt;bt.id=2;bt.terminator.kind=Terminator::Kind::Return;
 BasicBlock bfallback;bfallback.id=3;bfallback.terminator.kind=Terminator::Kind::Return;
 branchFunction.blocks={be,bt,bfallback};branchModule.functions={branchFunction};
 auto branchResult=Optimizer::run(branchModule);assert(branchResult.ok());
 assert(branchResult.statistics.branchesFolded==1&&branchResult.statistics.blocksRemoved==1);
 assert(branchModule.functions[0].blocks[0].terminator.kind==Terminator::Kind::Branch);

 // The verifier rejects non-boolean branch conditions and mismatched returns.
 Module typedBad;Function typedFunction;typedFunction.name="typed";
 typedFunction.returnType=i64();BasicBlock typedBlock;typedBlock.id=1;
 Instruction integerCondition;integerCondition.opcode=Opcode::Constant;integerCondition.result=1;integerCondition.type=i64();integerCondition.literal="1";
 typedBlock.instructions={integerCondition};typedBlock.terminator.kind=Terminator::Kind::Conditional;typedBlock.terminator.condition=1;typedBlock.terminator.first=2;typedBlock.terminator.second=3;
 BasicBlock retA;retA.id=2;retA.terminator.kind=Terminator::Kind::Return;
 BasicBlock retB;retB.id=3;retB.terminator.kind=Terminator::Kind::Return;
 typedFunction.blocks={typedBlock,retA,retB};typedBad.functions={typedFunction};
 assert(!Verifier::verify(typedBad).ok());


 // Integer comparisons fold to boolean constants without conflating result and operand types.
 Module comparisonModule;Function comparisonFunction;comparisonFunction.name="comparison";
 comparisonFunction.returnType={TypeKind::Bool,"bool"};BasicBlock comparisonBlock;comparisonBlock.id=1;
 Instruction one;one.opcode=Opcode::Constant;one.result=1;one.type=i64();one.literal="1";
 Instruction two;two.opcode=Opcode::Constant;two.result=2;two.type=i64();two.literal="2";
 Instruction less;less.opcode=Opcode::Binary;less.result=3;less.type={TypeKind::Bool,"bool"};less.operation="<";less.operands={1,2};
 comparisonBlock.instructions={one,two,less};comparisonBlock.terminator.kind=Terminator::Kind::Return;comparisonBlock.terminator.value=3;
 comparisonFunction.blocks={comparisonBlock};comparisonModule.functions={comparisonFunction};
 auto comparisonResult=Optimizer::run(comparisonModule);assert(comparisonResult.ok());
 assert(comparisonResult.statistics.constantsFolded==1);
 assert(comparisonModule.functions[0].blocks[0].instructions.size()==1);
 assert(comparisonModule.functions[0].blocks[0].instructions[0].literal=="true");


 // Unused pure dependency chains are eliminated transitively.
 Module deadChain;Function chainFunction;chainFunction.name="dead_chain";BasicBlock chainBlock;chainBlock.id=1;
 Instruction ca;ca.opcode=Opcode::Constant;ca.result=1;ca.type=i64();ca.literal="4";
 Instruction cb;cb.opcode=Opcode.Constant;cb.result=2;cb.type=i64();cb.literal="5";
 Instruction cadd;cadd.opcode=Opcode.Binary;cadd.result=3;cadd.type=i64();cadd.operation="+";cadd.operands={1,2};
 chainBlock.instructions={ca,cb,cadd};chainBlock.terminator.kind=Terminator::Kind::Return;
 chainFunction.blocks={chainBlock};deadChain.functions={chainFunction};
 auto chainResult=Optimizer::run(deadChain);assert(chainResult.ok());
 assert(deadChain.functions[0].blocks[0].instructions.empty());
 assert(chainResult.statistics.instructionsRemoved==3);

}
int main(){
 Module m;m.functions.push_back(arithmetic());
 assert(Verifier::verify(m).ok());
 assert(Verifier::runStage(m).ready());
 auto demand=DemandAnalysis::run(m.functions[0]);\n assert(DemandAnalysis::runStage(m.functions[0]).ready());
 assert(demand.reachableBlocks.size()==1&&demand.demandedValues.size()==3);
 auto optimized=Optimizer::run(m);
 assert(optimized.ok());assert(optimized.statistics.constantsFolded==1);
 assert(Optimizer::runStage(m).ready());
 const auto& ins=m.functions[0].blocks[0].instructions;
 assert(ins.size()==1&&ins[0].opcode==Opcode::Constant&&ins[0].literal=="42");
 assert(m.functions[0].blocks[0].terminator.value==3);

 // Dead pure computations are removed, but observable operations remain.
 Module dead;Function df;df.name="dead";BasicBlock db;db.id=1;
 Instruction unused;unused.opcode=Opcode::Constant;unused.result=1;unused.type=i64();unused.literal="9";
 Instruction store;store.opcode=Opcode::Store;store.operands={1};store.sideEffect=true;
 db.instructions={unused,store};db.terminator.kind=Terminator::Kind::Return;df.blocks={db};dead.functions={df};
 assert(Optimizer::run(dead).ok());assert(dead.functions[0].blocks[0].instructions.size()==2);

 // Division by zero is never folded and remains explicitly trapping.
 Module trap;Function tf;tf.name="trap";BasicBlock tb;tb.id=1;
 Instruction x;x.opcode=Opcode::Constant;x.result=1;x.type=i64();x.literal="1";
 Instruction z;z.opcode=Opcode::Constant;z.result=2;z.type=i64();z.literal="0";
 Instruction div;div.opcode=Opcode::Binary;div.result=3;div.type=i64();div.operation="/";div.operands={1,2};div.mayTrap=true;
 tb.instructions={x,z,div};tb.terminator.kind=Terminator::Kind::Return;tb.terminator.value=3;tf.blocks={tb};trap.functions={tf};
 auto tr=Optimizer::run(trap);assert(tr.ok());assert(trap.functions[0].blocks[0].instructions.size()==3);

 // Invalid branch target is rejected before optimization mutates the module.
 Module bad;Function bf;bf.name="bad";BasicBlock bb;bb.id=1;bb.terminator.kind=Terminator::Kind::Branch;bb.terminator.first=99;bf.blocks={bb};bad.functions={bf};
 auto invalid=Optimizer::run(bad);assert(!invalid.ok());assert(bad.functions[0].blocks[0].terminator.first==99);

 // Unreachable blocks and their computations disappear.
 Module cfg;Function cf;cf.name="cfg";BasicBlock entry;entry.id=1;entry.terminator.kind=Terminator::Kind::Return;
 BasicBlock unreachable;unreachable.id=2;unreachable.terminator.kind=Terminator::Kind::Return;
 cf.blocks={entry,unreachable};cfg.functions={cf};auto cr=Optimizer::run(cfg);
 assert(cr.ok()&&cr.statistics.blocksRemoved==1&&cfg.functions[0].blocks.size()==1);
}
