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
}
int main(){
 Module m;m.functions.push_back(arithmetic());
 assert(Verifier::verify(m).ok());
 assert(Verifier::runStage(m).ready());
 auto demand=DemandAnalysis::run(m.functions[0]);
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
