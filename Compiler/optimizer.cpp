#include "noe.hpp"
#include "optimizer_cost.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <cstring>
#include <cmath>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <atomic>
#include <thread>
namespace noe { namespace {
bool unsignedType(TypeKind k){
    return k==TypeKind::U8||k==TypeKind::U16||k==TypeKind::U32||
           k==TypeKind::U64||k==TypeKind::Usize;
}
bool signedIndexType(TypeKind k){
    return k==TypeKind::Int||k==TypeKind::I8||k==TypeKind::I16||
           k==TypeKind::I32||k==TypeKind::I64||k==TypeKind::Isize;
}
TypeKind operandType(const NirFunction& fn, Reg r){
    return r<fn.registerTypes.size()?fn.registerTypes[r].kind:TypeKind::Unknown;
}
bool truthy(const NirValue&v){if(auto p=std::get_if<bool>(&v))return*p;if(auto p=std::get_if<std::int64_t>(&v))return*p!=0;if(auto p=std::get_if<double>(&v))return*p!=0.0;if(auto p=std::get_if<std::string>(&v))return!p->empty();return false;}
std::int64_t wrapped(std::uint64_t value){std::int64_t out=0;std::memcpy(&out,&value,sizeof(out));return out;}
// Arithmetic on fixed-width integers wraps to its expression type. Keep
// optimizer folding identical to native lowering; avoid undefined signed
// overflow and implementation-defined narrowing conversions.
std::int64_t typedArithmetic(std::uint64_t bits,TypeKind kind){
    unsigned width=64;bool sign=false;
    switch(kind){
        case TypeKind::U8:width=8;break;
        case TypeKind::U16:width=16;break;
        case TypeKind::U32:width=32;break;
        case TypeKind::I8:width=8;sign=true;break;
        case TypeKind::I16:width=16;sign=true;break;
        case TypeKind::I32:width=32;sign=true;break;
        default:return wrapped(bits);
    }
    const auto mask=(std::uint64_t{1}<<width)-1;
    bits&=mask;
    if(sign&&(bits&(std::uint64_t{1}<<(width-1))))bits|=~mask;
    return wrapped(bits);
}

std::optional<NirValue> foldCast(const NirValue& v, TypeKind targetKind, TypeKind sourceKind) {
    if (targetKind == TypeKind::Unknown) return std::nullopt;
    if (targetKind == TypeKind::Float) {
        if (auto n = std::get_if<std::int64_t>(&v)) {
            if (unsignedType(sourceKind)) {
                return NirValue(static_cast<double>(static_cast<std::uint64_t>(*n)));
            } else {
                return NirValue(static_cast<double>(*n));
            }
        }
        if (auto f = std::get_if<double>(&v)) {
            return NirValue(*f);
        }
        if (auto b = std::get_if<bool>(&v)) {
            return NirValue(*b ? 1.0 : 0.0);
        }
    } else if (targetKind == TypeKind::Bool) {
        if (auto n = std::get_if<std::int64_t>(&v)) return NirValue(*n != 0);
        if (auto f = std::get_if<double>(&v)) return NirValue(*f != 0.0);
        if (auto b = std::get_if<bool>(&v)) return NirValue(*b);
    } else if (unsignedType(targetKind) || signedIndexType(targetKind) || targetKind == TypeKind::Pointer) {
        if (auto f = std::get_if<double>(&v)) {
            int width = 64;
            switch (targetKind) {
                case TypeKind::U8: case TypeKind::I8: width = 8; break;
                case TypeKind::U16: case TypeKind::I16: width = 16; break;
                case TypeKind::U32: case TypeKind::I32: width = 32; break;
                default: width = 64; break;
            }
            const bool unsignedTarget = unsignedType(targetKind);
            const long double truncated = std::trunc(static_cast<long double>(*f));
            const long double lower = unsignedTarget ? 0.0L : -std::ldexp(1.0L, width - 1);
            const long double upper = std::ldexp(1.0L, unsignedTarget ? width : width - 1);
            if (!std::isfinite(*f) || truncated < lower || truncated >= upper) {
                return std::nullopt;
            }
            const std::uint64_t bits = unsignedTarget
                ? static_cast<std::uint64_t>(truncated)
                : static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated));
            return NirValue(typedArithmetic(bits, targetKind));
        }
        if (auto n = std::get_if<std::int64_t>(&v)) {
            return NirValue(typedArithmetic(static_cast<std::uint64_t>(*n), targetKind));
        }
        if (auto b = std::get_if<bool>(&v)) {
            return NirValue(typedArithmetic(*b ? 1 : 0, targetKind));
        }
    }
    return std::nullopt;
}

inline unsigned typeBitWidth(TypeKind k) {
    switch (k) {
        case TypeKind::U8: case TypeKind::I8: return 8;
        case TypeKind::U16: case TypeKind::I16: return 16;
        case TypeKind::U32: case TypeKind::I32: return 32;
        default: return 64;
    }
}

std::optional<NirValue>fold(const std::string&op,const NirValue&a,const NirValue&b,TypeKind operand=TypeKind::Int){
    if(auto x=std::get_if<std::int64_t>(&a))if(auto y=std::get_if<std::int64_t>(&b)){
        if(unsignedType(operand)){
            const auto lhs=static_cast<std::uint64_t>(*x),rhs=static_cast<std::uint64_t>(*y);
            if(op=="/"&&rhs)return NirValue(typedArithmetic(lhs/rhs,operand));
            if(op=="%"&&rhs)return NirValue(typedArithmetic(lhs%rhs,operand));
            if(op=="<")return NirValue(lhs<rhs);
            if(op=="<=")return NirValue(lhs<=rhs);
            if(op==">")return NirValue(lhs>rhs);
            if(op==">=")return NirValue(lhs>=rhs);
        }
        if(op=="+")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)+static_cast<std::uint64_t>(*y),operand));
        if(op=="-")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)-static_cast<std::uint64_t>(*y),operand));
        if(op=="*")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)*static_cast<std::uint64_t>(*y),operand));
        // x86-64 signed IDIV traps for INT64_MIN / -1 AND INT64_MIN % -1.
        // Folding either instruction into a nontrapping Const changes observable
        // semantics between O0 and O3. Preserve the operation instead.
        if((op=="/"||op=="%")&&*y!=0){
            if(*x==std::numeric_limits<std::int64_t>::min()&&*y==-1)
                return std::nullopt;
            if(op=="/")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x / *y),operand));
            return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x % *y),operand));
        }
        if(op=="==")return NirValue(*x==*y);if(op=="!=")return NirValue(*x!=*y);if(op=="<")return NirValue(*x<*y);if(op=="<=")return NirValue(*x<=*y);if(op==">")return NirValue(*x>*y);if(op==">=")return NirValue(*x>=*y);
        if(op=="&")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)&static_cast<std::uint64_t>(*y),operand));
        if(op=="|")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)|static_cast<std::uint64_t>(*y),operand));
        if(op=="^")return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)^static_cast<std::uint64_t>(*y),operand));
        if(op=="<<"){
            const unsigned width = typeBitWidth(operand);
            const auto shiftAmt = static_cast<std::int64_t>(*y);
            if(shiftAmt < 0 || static_cast<std::uint64_t>(shiftAmt) >= width) {
                return NirValue(typedArithmetic(0, operand));
            }
            return NirValue(typedArithmetic(static_cast<std::uint64_t>(*x)<<static_cast<unsigned>(shiftAmt),operand));
        }
        if(op==">>"){
            const unsigned width = typeBitWidth(operand);
            const auto shiftAmt = static_cast<std::int64_t>(*y);
            if(shiftAmt < 0 || static_cast<std::uint64_t>(shiftAmt) >= width) {
                if(unsignedType(operand)) {
                    return NirValue(typedArithmetic(0, operand));
                } else {
                    std::uint64_t signFill = (*x < 0) ? ~std::uint64_t{0} : 0;
                    return NirValue(typedArithmetic(signFill, operand));
                }
            }
            const auto sh = static_cast<unsigned>(shiftAmt);
            const std::uint64_t bits = unsignedType(operand) ? (static_cast<std::uint64_t>(*x) >> sh) : static_cast<std::uint64_t>(*x >> sh);
            return NirValue(typedArithmetic(bits,operand));
        }
    }
    if(auto x=std::get_if<double>(&a))if(auto y=std::get_if<double>(&b)){if(op=="+")return NirValue(*x+*y);if(op=="-")return NirValue(*x-*y);if(op=="*")return NirValue(*x**y);if(op=="/"&&*y!=0)return NirValue(*x / *y);if(op=="==")return NirValue(*x==*y);if(op=="!=")return NirValue(*x!=*y);if(op=="<")return NirValue(*x<*y);if(op=="<=")return NirValue(*x<=*y);if(op==">")return NirValue(*x>*y);if(op==">=")return NirValue(*x>=*y);}
    if(auto x=std::get_if<std::string>(&a))if(auto y=std::get_if<std::string>(&b)){if(op=="+")return NirValue(*x+*y);if(op=="==")return NirValue(*x==*y);if(op=="!=")return NirValue(*x!=*y);}
    if(op=="&&")return NirValue(truthy(a)&&truthy(b));if(op=="||")return NirValue(truthy(a)||truthy(b));return std::nullopt;
}
bool sideEffect(const NirInstruction&i){switch(i.op){case NirOp::CheckNonNull:case NirOp::CheckBounds:case NirOp::Store:case NirOp::StoreMemory:case NirOp::Call:case NirOp::AtomicStore:case NirOp::AtomicExchange:case NirOp::AtomicCompareExchange:case NirOp::AtomicFence:case NirOp::Intrinsic:case NirOp::InlineAsm:case NirOp::Try:case NirOp::Throw:case NirOp::Jump:case NirOp::JumpIfFalse:case NirOp::Return:return true;case NirOp::LoadMemory:case NirOp::AtomicLoad:return i.isVolatile||i.op==NirOp::AtomicLoad;default:return false;}}
bool constants(NirFunction&fn){
    bool changed=false;std::unordered_map<Reg,NirValue>known;
    std::unordered_set<std::size_t> leaders{0};
    for(std::size_t index=0;index<fn.code.size();++index){
        const auto&i=fn.code[index];
        if((i.op==NirOp::Jump||i.op==NirOp::JumpIfFalse)&&i.target<=fn.code.size())leaders.insert(i.target);
        if((i.op==NirOp::Jump||i.op==NirOp::JumpIfFalse||i.op==NirOp::Return||i.op==NirOp::Throw)&&index+1<fn.code.size())leaders.insert(index+1);
    }
    for(std::size_t index=0;index<fn.code.size();++index){
        if(index!=0&&leaders.count(index))known.clear();
        auto&i=fn.code[index];
        if(i.op==NirOp::Const&&i.dest){known[*i.dest]=i.literal;continue;}
        if(i.op==NirOp::Cast&&i.dest&&i.args.size()==1){
            auto a=known.find(i.args[0]);
            if(a!=known.end()){
                const auto targetKind=i.type.kind!=TypeKind::Unknown?i.type.kind:operandType(fn,*i.dest);
                const auto srcKind=operandType(fn,i.args[0]);
                if(auto res=foldCast(a->second,targetKind,srcKind)){
                    i.op=NirOp::Const;i.literal=*res;i.text.clear();i.args.clear();known[*i.dest]=*res;changed=true;continue;
                }
            }
        }
        if(i.op==NirOp::Unary&&i.dest&&i.args.size()==1){
            auto a=known.find(i.args[0]);
            if(a!=known.end()&&i.text=="~"){
                if(auto v=std::get_if<std::int64_t>(&a->second)){
                    const auto rk=i.type.kind!=TypeKind::Unknown?i.type.kind:operandType(fn,*i.dest);
                    const auto val=typedArithmetic(~static_cast<std::uint64_t>(*v),rk);
                    i.op=NirOp::Const;i.literal=NirValue(val);i.text.clear();i.args.clear();known[*i.dest]=i.literal;changed=true;continue;
                }
            }
        }
        if(i.op==NirOp::Binary&&i.dest&&i.args.size()==2){auto a=known.find(i.args[0]),b=known.find(i.args[1]);if(a!=known.end()&&b!=known.end())if(auto value=fold(i.text,a->second,b->second,operandType(fn,i.args[0]))){i.op=NirOp::Const;i.literal=*value;i.text.clear();i.args.clear();known[*i.dest]=*value;changed=true;continue;}}
        if(i.op==NirOp::CheckNonNull&&i.args.size()==1){auto a=known.find(i.args[0]);if(a!=known.end()){if(auto value=std::get_if<std::int64_t>(&a->second);value&&*value!=0){i.op=NirOp::Nop;i.args.clear();changed=true;continue;}}}
        if(i.op==NirOp::CheckBounds&&i.args.size()==2){auto a=known.find(i.args[0]),b=known.find(i.args[1]);if(a!=known.end()&&b!=known.end()){auto indexValue=std::get_if<std::int64_t>(&a->second),length=std::get_if<std::int64_t>(&b->second);if(indexValue&&length&&*indexValue>=0&&*length>=0&&*indexValue<*length){i.op=NirOp::Nop;i.args.clear();changed=true;continue;}}}
        if(i.dest)known.erase(*i.dest);
        if(i.op==NirOp::Jump||i.op==NirOp::JumpIfFalse||i.op==NirOp::Return||i.op==NirOp::Throw)known.clear();
    }
    return changed;
}
bool dce(NirFunction&fn){
    // Conservative, transitive register liveness.  Counting reads from dead pure
    // instructions as live kept entire unused computation chains in the NIR.
    // Seed from instructions that may affect execution, then walk definitions
    // until no additional operands become live.  Global (rather than local)
    // liveness remains conservative around branches and register reuse.
    // Build one conservative def -> operand relation. Repeated virtual
    // register definitions contribute all their dependencies, just like the
    // previous scan, until general SSA renaming/phi insertion is available.
    // Dense NIR register IDs are the usual case. Store def-use edges in a
    // compressed adjacency array instead of allocating a hash bucket and a
    // separate vector for nearly every definition. Repeated definitions
    // contribute ALL operands, preserving conservative pre-SSA liveness.
    // Malformed/sparse IDs and enormous register ranges keep the old
    // hash-based path rather than allocating an unbounded dense table.
    const std::size_t oldCount=fn.code.size();
    const std::size_t slots=fn.nextReg;
    bool dense=slots>0&&slots<=1'000'000&&
        slots<=oldCount*8+4096;
    if(dense)for(const auto& in:fn.code){
        if(in.dest&&*in.dest>=slots){dense=false;break;}
        for(const auto reg:in.args)if(reg>=slots){dense=false;break;}
        if(!dense)break;
    }
    std::vector<std::uint8_t> usedBits;
    std::unordered_set<Reg> usedSparse;
    std::vector<Reg> pending;
    pending.reserve(std::min<std::size_t>(slots,oldCount));
    const auto mark=[&](Reg r){
        if(dense){
            if(!usedBits[r]){usedBits[r]=1;pending.push_back(r);}
        }else if(usedSparse.insert(r).second)pending.push_back(r);
    };
    if(dense){
        std::vector<std::size_t> offsets(slots+1,0);
        for(const auto& in:fn.code)if(in.dest)
            offsets[static_cast<std::size_t>(*in.dest)+1]+=in.args.size();
        for(std::size_t r=1;r<offsets.size();++r)
            offsets[r]+=offsets[r-1];
        std::vector<Reg> operands(offsets.back());
        auto cursor=offsets;
        for(const auto& in:fn.code)if(in.dest)
            for(const auto arg:in.args)
                operands[cursor[*in.dest]++]=arg;
        usedBits.assign(slots,0);
        for(const auto& in:fn.code)
            if(sideEffect(in)||!in.dest)
                for(const auto arg:in.args)mark(arg);
        for(std::size_t next=0;next<pending.size();++next){
            const auto r=pending[next];
            for(std::size_t pos=offsets[r];pos<offsets[r+1];++pos)
                mark(operands[pos]);
        }
    }else{
        std::unordered_map<Reg,std::vector<Reg>> dependencies;
        dependencies.reserve(oldCount);
        for(const auto& in:fn.code)if(in.dest){
            auto& inputs=dependencies[*in.dest];
            inputs.insert(inputs.end(),in.args.begin(),in.args.end());
        }
        for(const auto& in:fn.code)
            if(sideEffect(in)||!in.dest)
                for(const auto arg:in.args)mark(arg);
        for(std::size_t next=0;next<pending.size();++next){
            const auto def=dependencies.find(pending[next]);
            if(def==dependencies.end())continue;
            for(const auto arg:def->second)mark(arg);
        }
    }
    const auto isUsed=[&](Reg r){
        return dense?usedBits[r]!=0:usedSparse.count(r)!=0;
    };
    std::vector<bool>keep(oldCount,true);
    bool changed=false;
    for(std::size_t index=0;index<oldCount;++index){
        const auto&i=fn.code[index];
        if(i.op==NirOp::Nop||(i.dest&&!isUsed(*i.dest)&&!sideEffect(i))){keep[index]=false;changed=true;}
    }
    if(!changed)return false;
    std::vector<std::size_t>oldToNew(oldCount+1,0);
    std::size_t next=0;
    for(std::size_t index=0;index<oldCount;++index){oldToNew[index]=next;if(keep[index])++next;}
    oldToNew[oldCount]=next;
    std::vector<NirInstruction>kept;kept.reserve(next);
    for(std::size_t index=0;index<oldCount;++index){
        if(!keep[index])continue;
        auto instruction=std::move(fn.code[index]);
        if(instruction.op==NirOp::Jump||instruction.op==NirOp::JumpIfFalse){
            const auto target=std::min(instruction.target,oldCount);
            instruction.target=oldToNew[target];
        }
        kept.push_back(std::move(instruction));
    }
    fn.code=std::move(kept);
    return true;
}
// A graph reachability pass is safe even for back-edges. Never remove
// exceptional edges without an explicit exception control-flow graph.
bool unreachable(NirFunction& fn) {
    for (const auto& in : fn.code) {
        if (in.op == NirOp::Try || in.op == NirOp::InlineAsm) return false;
    }
    const auto n = fn.code.size();
    if (n == 0) return false;
    std::vector<bool> live(n, false);
    std::vector<std::size_t> work{0};
    while (!work.empty()) {
        const auto pc = work.back();
        work.pop_back();
        if (pc >= n || live[pc]) continue;
        live[pc] = true;
        const auto& in = fn.code[pc];
        if (in.op == NirOp::Return || in.op == NirOp::Throw) continue;
        if (in.op == NirOp::Jump) {
            if (in.target < n) work.push_back(in.target);
            continue;
        }
        if (in.op == NirOp::JumpIfFalse && in.target < n)
            work.push_back(in.target);
        if (pc + 1 < n) work.push_back(pc + 1);
    }
    std::size_t keepCount = 0;
    for (bool keep : live) if (keep) ++keepCount;
    if (keepCount == n) return false;
    std::vector<std::size_t> map(n + 1, 0);
    for (std::size_t i = 0, next = 0; i < n; ++i) {
        map[i] = next;
        if (live[i]) ++next;
    }
    map[n] = keepCount;
    std::vector<NirInstruction> compact;
    compact.reserve(keepCount);
    for (std::size_t i = 0; i < n; ++i) {
        if (!live[i]) continue;
        auto in = std::move(fn.code[i]);
        if (in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse)
            in.target = map[std::min(in.target, n)];
        compact.push_back(std::move(in));
    }
    fn.code = std::move(compact);
    return true;
}
// Only boolean literal branches may be simplified. Other truthiness rules can
// differ between native and reference backends and are not speculated here.
bool foldBranches(NirFunction&fn) {
    bool changed = false;
    std::unordered_map<Reg, bool> known;
    std::unordered_set<std::size_t> leaders{0};
    for (std::size_t i = 0; i < fn.code.size(); ++i) {
        const auto& in = fn.code[i];
        if ((in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse) && in.target < fn.code.size())
            leaders.insert(in.target);
        if ((in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse ||
             in.op == NirOp::Return || in.op == NirOp::Throw) && i + 1 < fn.code.size())
            leaders.insert(i + 1);
    }
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        if (pc != 0 && leaders.count(pc)) known.clear();
        auto& in = fn.code[pc];
        if (in.op == NirOp::Const && in.dest) {
            if (auto value = std::get_if<bool>(&in.literal)) known[*in.dest] = *value;
            else known.erase(*in.dest);
            continue;
        }
        if (in.op == NirOp::JumpIfFalse && in.args.size() == 1) {
            auto it = known.find(in.args.front());
            if (it != known.end()) {
                in.op = it->second ? NirOp::Nop : NirOp::Jump;
                in.args.clear();
                changed = true;
            }
        }
        if (in.dest) known.erase(*in.dest);
        if (in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse ||
            in.op == NirOp::Return || in.op == NirOp::Throw) known.clear();
    }
    return changed;
}

bool threadJumps(NirFunction& fn) {
    bool changed = false;
    const std::size_t n = fn.code.size();
    for (std::size_t pc = 0; pc < n; ++pc) {
        auto& in = fn.code[pc];
        if (in.op != NirOp::Jump && in.op != NirOp::JumpIfFalse) continue;
        std::size_t target = in.target;
        std::size_t hops = 0;
        while (target < n && hops++ < 16) {
            const auto& next = fn.code[target];
            if (next.op == NirOp::Jump && next.target < n && next.target != target) {
                target = next.target;
            } else if (next.op == NirOp::Nop && target + 1 < n) {
                target = target + 1;
            } else {
                break;
            }
        }
        if (target != in.target) {
            in.target = target;
            changed = true;
        }
        if (in.op == NirOp::Jump && in.target == pc + 1) {
            in.op = NirOp::Nop;
            changed = true;
        }
    }
    return changed;
}

// The current NIR has a linear instruction stream and jump offsets; it does
// not have Phi nodes. Require single-assignment virtual registers and genuine
// dominance before doing cross-block propagation. This is *not* general SSA
// conversion for mutable source variables (Load/Store remain effectful).
struct Graph {
    std::vector<std::pair<std::size_t,std::size_t>> spans;
    std::vector<std::size_t> owner;
    std::vector<std::vector<std::size_t>> edges, preds;
    std::vector<std::vector<bool>> dominates;
    std::vector<bool> reachable;
    bool uniqueDefs=true, validDominance=true;
    std::unordered_map<Reg,std::size_t> definitions;
};
Graph graphOf(const NirFunction& fn) {
    Graph g;
    const std::size_t n=fn.code.size();
    if(n==0)return g;
    std::set<std::size_t> leaders{0};
    for(std::size_t pc=0;pc<n;++pc){
        const auto& i=fn.code[pc];
        if((i.op==NirOp::Jump||i.op==NirOp::JumpIfFalse)&&i.target<n)leaders.insert(i.target);
        if((i.op==NirOp::Jump||i.op==NirOp::JumpIfFalse||i.op==NirOp::Return||i.op==NirOp::Throw)&&pc+1<n)leaders.insert(pc+1);
    }
    const std::vector<std::size_t> starts(leaders.begin(),leaders.end());
    g.owner.resize(n);
    for(std::size_t k=0;k<starts.size();++k){
        const std::size_t end=k+1<starts.size()?starts[k+1]:n;
        g.spans.push_back({starts[k],end});
        for(std::size_t pc=starts[k];pc<end;++pc)g.owner[pc]=k;
    }
    const std::size_t nb=g.spans.size();
    g.edges.resize(nb);g.preds.resize(nb);g.reachable.assign(nb,false);
    for(std::size_t b=0;b<nb;++b) {
        auto add=[&](std::size_t target) {
            if(target>=n)return;
            const std::size_t id=g.owner[target];
            if(std::find(g.edges[b].begin(),g.edges[b].end(),id)==g.edges[b].end()){
                g.edges[b].push_back(id);
                g.preds[id].push_back(b);
            }
        };
        const auto& tail=fn.code[g.spans[b].second-1];
        if(tail.op==NirOp::Jump){add(tail.target);continue;}
        if(tail.op==NirOp::JumpIfFalse){add(tail.target);add(g.spans[b].second);continue;}
        if(tail.op!=NirOp::Return&&tail.op!=NirOp::Throw)add(g.spans[b].second);
    }
    std::vector<std::size_t> work{0};
    while(!work.empty()){
        const auto b=work.back();work.pop_back();
        if(g.reachable[b])continue;
        g.reachable[b]=true;
        for(const auto succ:g.edges[b])work.push_back(succ);
    }
    // Packed fixed-point dominators: intersect 64 candidate blocks per
    // machine word and preserve the existing safety-analysis matrix API.
    const std::size_t words=(nb+63)/64;
    std::vector<std::vector<std::uint64_t>> bits(
        nb,std::vector<std::uint64_t>(words,~std::uint64_t{0}));
    for(std::size_t b=0;b<nb;++b){
        if(b==0||!g.reachable[b]){
            std::fill(bits[b].begin(),bits[b].end(),0);
            bits[b][b/64]|=std::uint64_t{1}<<(b%64);
        }
    }
    bool updated=true;
    while(updated){
        updated=false;
        for(std::size_t b=1;b<nb;++b){
            if(!g.reachable[b])continue;
            std::vector<std::uint64_t> next(words,~std::uint64_t{0});
            bool found=false;
            for(auto predecessor:g.preds[b]){
                if(!g.reachable[predecessor])continue;
                found=true;
                for(std::size_t word=0;word<words;++word)
                    next[word]&=bits[predecessor][word];
            }
            if(!found)std::fill(next.begin(),next.end(),0);
            next[b/64]|=std::uint64_t{1}<<(b%64);
            if(next!=bits[b]){bits[b]=std::move(next);updated=true;}
        }
    }
    g.dominates.assign(nb,std::vector<bool>(nb,false));
    for(std::size_t b=0;b<nb;++b)
        for(std::size_t ancestor=0;ancestor<nb;++ancestor)
            g.dominates[b][ancestor]=
                (bits[b][ancestor/64]>>(ancestor%64))&1u;
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.dest&&!g.definitions.emplace(*in.dest,pc).second)g.uniqueDefs=false;
    }
    if(g.uniqueDefs){
        for(std::size_t pc=0;pc<n;++pc){
            if(!g.reachable[g.owner[pc]])continue;
            for(const auto arg:fn.code[pc].args){
                auto it=g.definitions.find(arg);
                if(it==g.definitions.end())continue; // function parameters / external values
                const auto def=it->second;
                if(def==pc || (g.owner[def]==g.owner[pc] ? def>pc :
                    !g.dominates[g.owner[pc]][g.owner[def]])){
                    g.validDominance=false;break;
                }
            }
            if(!g.validDominance)break;
        }
    }
    return g;
}
// CFG-aware, SSA-compatible scalar load promotion. A Load can reuse a
// virtual register from a previous Store/Load only when EVERY reachable
// predecessor agrees on the exact register. Different incoming values
// represent an unresolved Phi: until Phi lowering exists, keep the Load.
//
// This analysis never speculates trapping/effectful instructions. In
// particular, address-taken and volatile variables are never promoted,
// and unknown memory effects kill cached facts. A fixed point handles
// loop backedges without depending on lexical block ordering.
bool promoteLocalLoads(NirFunction& fn){
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance||g.spans.empty())return false;
    std::unordered_set<std::string> excluded;
    for(const auto& in:fn.code){
        if(in.op==NirOp::InlineAsm||in.op==NirOp::Try)return false;
        if(in.op==NirOp::AddressOf||
           ((in.op==NirOp::Load||in.op==NirOp::Store)&&in.isVolatile))
            excluded.insert(in.text);
    }
    const auto scalar=[&](Reg reg)->bool{
        if(reg>=fn.registerTypes.size())return false;
        const auto kind=fn.registerTypes[reg].kind;
        return signedIndexType(kind)||unsignedType(kind)||kind==TypeKind::Bool;
    };
    const auto compatible=[&](Reg a,Reg b)->bool{
        return scalar(a)&&scalar(b)&&
               fn.registerTypes[a].kind==fn.registerTypes[b].kind;
    };
    using Facts=std::unordered_map<std::string,Reg>;
    const auto barrier=[](NirOp op)->bool{
        switch(op){
            case NirOp::Call:case NirOp::InlineAsm:case NirOp::StoreMemory:
            case NirOp::AtomicStore:case NirOp::AtomicExchange:
            case NirOp::AtomicCompareExchange:case NirOp::AtomicFence:
            case NirOp::Try:case NirOp::Throw:return true;
            default:return false;
        }
    };
    const auto transfer=[&](const NirInstruction& in,Facts& state){
        if(barrier(in.op)){state.clear();return;}
        if(in.op==NirOp::Store){
            if(in.args.size()!=1||excluded.count(in.text)||
               !scalar(in.args[0]))state.erase(in.text);
            else state[in.text]=in.args[0];
        }else if(in.op==NirOp::Load&&in.dest){
            if(excluded.count(in.text)||!scalar(*in.dest)){
                state.erase(in.text);
            }else{
                auto previous=state.find(in.text);
                if(previous==state.end()||
                   !compatible(previous->second,*in.dest))
                    state[in.text]=*in.dest;
            }
        }
    };
    const auto blocks=g.spans.size();
    std::vector<Facts> entries(blocks),exits(blocks);
    std::vector<std::size_t> pending;
    std::vector<bool> queued(blocks,false);
    for(std::size_t b=0;b<blocks;++b)
        if(g.reachable[b]){pending.push_back(b);queued[b]=true;}
    for(std::size_t cursor=0;cursor<pending.size();++cursor){
        const auto b=pending[cursor];queued[b]=false;
        Facts incoming;
        if(b!=0){
            bool first=true;
            for(auto predecessor:g.preds[b]){
                if(!g.reachable[predecessor])continue;
                if(first){incoming=exits[predecessor];first=false;}
                else{
                    for(auto it=incoming.begin();it!=incoming.end();){
                        const auto found=exits[predecessor].find(it->first);
                        if(found==exits[predecessor].end()||
                           found->second!=it->second)
                            it=incoming.erase(it);
                        else ++it;
                    }
                }
            }
            if(first)incoming.clear();
        }
        entries[b]=incoming;
        for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc)
            transfer(fn.code[pc],incoming);
        if(incoming==exits[b])continue;
        exits[b]=std::move(incoming);
        for(auto succ:g.edges[b])
            if(g.reachable[succ]&&!queued[succ]){
                queued[succ]=true;pending.push_back(succ);
            }
    }
    std::unordered_map<Reg,Reg> substitutions;
    for(std::size_t b=0;b<blocks;++b){
        if(!g.reachable[b])continue;
        auto state=entries[b];
        for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc){
            const auto& in=fn.code[pc];
            if(in.op==NirOp::Load&&in.dest&&!in.isVolatile&&
               !excluded.count(in.text)){
                const auto known=state.find(in.text);
                if(known!=state.end()&&known->second!=*in.dest&&
                   compatible(known->second,*in.dest)){
                    // The source must itself dominate this Load. Because
                    // the Load dominates all its uses, global substitution
                    // is legal even if the uses cross a basic-block edge.
                    const auto def=g.definitions.find(known->second);
                    if(def!=g.definitions.end()&&
                       ((g.owner[def->second]==b&&def->second<pc)||
                        (g.owner[def->second]!=b&&
                         g.dominates[b][g.owner[def->second]])))
                        substitutions.emplace(*in.dest,known->second);
                }
            }
            transfer(in,state);
        }
    }
    if(substitutions.empty())return false;
    // Resolve a chain of two substituted Loads before erasing definitions.
    const auto resolve=[&](Reg reg){
        for(std::size_t steps=0;steps<substitutions.size();++steps){
            const auto it=substitutions.find(reg);
            if(it==substitutions.end()||it->second==reg)break;
            reg=it->second;
        }
        return reg;
    };
    for(auto& in:fn.code){
        for(auto& arg:in.args)arg=resolve(arg);
        if(in.op==NirOp::Load&&in.dest&&substitutions.count(*in.dest)){
            in.op=NirOp::Nop;
            in.dest.reset();in.args.clear();
        }
    }
    return true;
}
bool safeIntResult(const NirInstruction& i) {
    // No CSE for floats (NaNs, signed zero), pointers, volatile loads or
    // operations that might trap on a changed evaluation schedule.
    switch(i.type.kind) {
      case TypeKind::Int:case TypeKind::I8:case TypeKind::I16:
      case TypeKind::I32:case TypeKind::I64:case TypeKind::U8:
      case TypeKind::U16:case TypeKind::U32:case TypeKind::U64:
      case TypeKind::Isize:case TypeKind::Usize:return true;
      default:return false;
    }
}
// SCCP-style proof of constant SSA temporaries with CFG-reachability pruning.
// The absence of Phi is explicitly guarded by dominance/uniqueness. Unknown
// operands remain unknown, so no path is removed speculatively.
bool sparseConstants(NirFunction& fn) {
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    std::unordered_map<Reg,NirValue> facts;
    // Propagate each newly known register only to dependent expressions.
    // Repeatedly rescanning the entire function until a fixed point was
    // unnecessarily expensive for long dependency chains and large NIR.
    std::unordered_map<Reg,std::vector<std::size_t>> users;
    for(std::size_t pc=0;pc<fn.code.size();++pc)
        for(const auto reg:fn.code[pc].args)
            users[reg].push_back(pc);
    std::vector<std::size_t> pending;
    std::vector<bool> queued(fn.code.size(),false);
    const auto enqueue=[&](std::size_t pc){
        if(!queued[pc]){queued[pc]=true;pending.push_back(pc);}
    };
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Const&&in.dest&&
           !std::holds_alternative<std::monostate>(in.literal)){
            facts.emplace(*in.dest,in.literal);
        }else if((in.op==NirOp::Binary||in.op==NirOp::Cast||in.op==NirOp::Unary)&&in.dest)
            enqueue(pc);
    }
    for(std::size_t cursor=0;cursor<pending.size();++cursor){
        const auto pc=pending[cursor];
        queued[pc]=false;
        const auto& in=fn.code[pc];
        if(!in.dest||facts.count(*in.dest))continue;
        std::optional<NirValue> result;
        if(in.op==NirOp::Binary&&in.args.size()==2){
            const auto lhs=facts.find(in.args[0]),rhs=facts.find(in.args[1]);
            if(lhs!=facts.end()&&rhs!=facts.end())
                result=fold(in.text,lhs->second,rhs->second,operandType(fn,in.args[0]));
        }else if(in.op==NirOp::Cast&&in.args.size()==1&&in.dest){
            const auto a=facts.find(in.args[0]);
            if(a!=facts.end()){
                const auto targetKind=in.type.kind!=TypeKind::Unknown?in.type.kind:operandType(fn,*in.dest);
                const auto srcKind=operandType(fn,in.args[0]);
                result=foldCast(a->second,targetKind,srcKind);
            }
        }else if(in.op==NirOp::Unary&&in.args.size()==1){
            const auto a=facts.find(in.args[0]);
            if(a!=facts.end()){
                if(auto val=std::get_if<std::int64_t>(&a->second)){
                    if(in.text=="-")
                        result=NirValue(typedArithmetic(std::uint64_t{0}-static_cast<std::uint64_t>(*val), operandType(fn,in.args[0])));
                    else if(in.text=="~")
                        result=NirValue(typedArithmetic(~static_cast<std::uint64_t>(*val), operandType(fn,in.args[0])));
                }else if(auto b=std::get_if<bool>(&a->second)){
                    if(in.text=="!")
                        result=NirValue(!*b);
                }
            }
        }
        if(!result)continue;
        facts.emplace(*in.dest,*result);
        const auto dependent=users.find(*in.dest);
        if(dependent!=users.end())
            for(const auto user:dependent->second)enqueue(user);
    }
    bool changed=false;
    for(auto& in:fn.code){
        if(in.dest&&(in.op==NirOp::Binary||in.op==NirOp::Unary||in.op==NirOp::Cast)){
            auto it=facts.find(*in.dest);
            if(it!=facts.end()){
                in.op=NirOp::Const;in.literal=it->second;in.args.clear();in.text.clear();changed=true;
            }
        }
        if(in.op==NirOp::JumpIfFalse&&in.args.size()==1){
            const auto it=facts.find(in.args.front());
            if(it!=facts.end()){
                if(const auto cond=std::get_if<bool>(&it->second)){
                    in.op=*cond?NirOp::Nop:NirOp::Jump;
                    in.args.clear();changed=true;
                }
            }
        }
    }
    return changed;
}
// Local GVN: only integer arithmetic, and only when the duplicate has no use
// outside the current straight-line basic block. This avoids the need for a
// new Move instruction or cross-branch alias substitution.
bool localGvn(NirFunction& fn) {
    // If an earlier redundant result escapes its block, replacing uses
    // beyond the block without global dominance proof is not allowed.
    std::unordered_map<Reg,std::size_t> lastUse;
    for(std::size_t pc=0;pc<fn.code.size();++pc)
        for(const Reg arg:fn.code[pc].args)lastUse[arg]=pc;
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    bool changed=false;
    for(const auto& span:g.spans){
        std::unordered_map<std::string,Reg> expressions;
        std::unordered_map<std::string,Reg> memoryLoads;
        // All substitutions refer to an earlier *retained* definition.
        // Rewrite operands as we advance instead of rescanning every later
        // instruction for every redundant expression (quadratic in a long
        // basic block with many equivalent calculations).
        std::unordered_map<Reg,Reg> substitutions;
        for(std::size_t pc=span.first;pc<span.second;++pc){
            auto& in=fn.code[pc];
            for(auto& arg:in.args){
                const auto replacement=substitutions.find(arg);
                if(replacement!=substitutions.end())arg=replacement->second;
            }
            if(in.op==NirOp::StoreMemory||in.op==NirOp::AtomicStore||
               in.op==NirOp::AtomicExchange||in.op==NirOp::AtomicCompareExchange||
               in.op==NirOp::Call||in.op==NirOp::Intrinsic||
               in.op==NirOp::InlineAsm||in.op==NirOp::Try){
                memoryLoads.clear();
            }
            if(in.op==NirOp::LoadMemory&&in.dest&&in.args.size()==1&&!in.isVolatile){
                const auto memKey=std::to_string(in.args[0])+":"+std::to_string(in.width)+":"+
                                  std::to_string(static_cast<int>(in.type.kind));
                const auto found=memoryLoads.find(memKey);
                if(found!=memoryLoads.end()){
                    const Reg redundant=*in.dest,canonical=found->second;
                    const auto finalUse=lastUse.find(redundant);
                    if(finalUse==lastUse.end()||finalUse->second<span.second){
                        if(redundant!=canonical){
                            substitutions.emplace(redundant,canonical);
                            in.op=NirOp::Nop;
                            in.dest.reset();in.args.clear();changed=true;
                            continue;
                        }
                    }
                }else{
                    memoryLoads.emplace(memKey,*in.dest);
                }
            }
            std::string key;
            if(in.dest&&in.op==NirOp::Binary&&in.args.size()==2&&
               safeIntResult(in)&&
               (in.text=="+"||in.text=="-"||in.text=="*"||in.text=="%")){
                Reg a=in.args[0],b=in.args[1];
                if((in.text=="+"||in.text=="*")&&b<a)std::swap(a,b);
                key=in.text+":"+std::to_string(static_cast<int>(in.type.kind))+":"+
                    std::to_string(a)+":"+std::to_string(b);
            }else if(in.dest&&in.op==NirOp::PtrOffset&&in.args.size()==2){
                key="ptroffset:"+std::to_string(in.args[0])+":"+std::to_string(in.args[1])+":"+
                    std::to_string(in.target)+":"+std::to_string(in.width);
            }else if(in.dest&&in.op==NirOp::Cast&&in.args.size()==1){
                key="cast:"+in.text+":"+std::to_string(static_cast<int>(in.type.kind))+":"+
                    std::to_string(in.args[0]);
            }
            if(key.empty())continue;
            const auto found=expressions.find(key);
            if(found==expressions.end()){
                expressions.emplace(key,*in.dest);
                continue;
            }
            const Reg redundant=*in.dest,canonical=found->second;
            const auto finalUse=lastUse.find(redundant);
            if(finalUse!=lastUse.end()&&finalUse->second>=span.second)
                continue; // Retain cross-block definitions.
            if(redundant==canonical)continue;
            substitutions.emplace(redundant,canonical);
            in.op=NirOp::Nop;
            in.dest.reset();in.args.clear();changed=true;
        }
    }
    return changed;
}

bool globalGvn(NirFunction& fn) {
    const Graph g = graphOf(fn);
    if (!g.uniqueDefs || !g.validDominance) return false;
    const auto barrier = [](NirOp op) {
        return op == NirOp::Call || op == NirOp::InlineAsm ||
               op == NirOp::StoreMemory ||
               op == NirOp::AtomicStore || op == NirOp::AtomicExchange ||
               op == NirOp::AtomicCompareExchange;
    };
    std::vector<std::size_t> unsafePrefix(fn.code.size() + 1, 0);
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        unsafePrefix[pc + 1] = unsafePrefix[pc] + (barrier(fn.code[pc].op) ? 1u : 0u);
    }
    std::unordered_map<std::string, std::vector<std::size_t>> table;
    std::unordered_map<Reg, Reg> substitutions;
    bool changed = false;
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        auto& in = fn.code[pc];
        for (auto& arg : in.args) {
            const auto it = substitutions.find(arg);
            if (it != substitutions.end()) arg = it->second;
        }
        if (!in.dest || !g.reachable[g.owner[pc]]) continue;
        std::string key;
        if (in.op == NirOp::Const) {
            const auto typeK = in.type.kind != TypeKind::Unknown ? in.type.kind :
                (in.dest && *in.dest < fn.registerTypes.size() ? fn.registerTypes[*in.dest].kind : TypeKind::Int);
            if (auto v = std::get_if<std::int64_t>(&in.literal))
                key = "const:" + std::to_string(static_cast<int>(typeK)) + ":i64:" + std::to_string(*v);
            else if (auto v = std::get_if<bool>(&in.literal))
                key = std::string("const:bool:") + (*v ? "1" : "0");
        } else if (in.op == NirOp::Binary && in.args.size() == 2 && safeIntResult(in) &&
            (in.text == "+" || in.text == "-" || in.text == "*" || in.text == "/" ||
             in.text == "%" || in.text == "==" || in.text == "!=" || in.text == "<" ||
             in.text == "<=" || in.text == ">" || in.text == ">=" || in.text == "&" ||
             in.text == "|" || in.text == "^" || in.text == "<<" || in.text == ">>")) {
            Reg a = in.args[0], b = in.args[1];
            if ((in.text == "+" || in.text == "*" || in.text == "&" ||
                 in.text == "|" || in.text == "^" || in.text == "==" ||
                 in.text == "!=") && b < a)
                std::swap(a, b);
            key = in.text + ":" + std::to_string(static_cast<int>(in.type.kind)) +
                  ":" + std::to_string(a) + ":" + std::to_string(b);
        } else if (in.op == NirOp::PtrOffset && in.args.size() == 2) {
            key = "ptroffset:" + std::to_string(in.args[0]) + ":" +
                  std::to_string(in.args[1]) + ":" + std::to_string(in.target) +
                  ":" + std::to_string(in.width);
        } else if (in.op == NirOp::Cast && in.args.size() == 1) {
            key = "cast:" + in.text + ":" +
                  std::to_string(static_cast<int>(in.type.kind)) + ":" +
                  std::to_string(in.args[0]);
        } else if (in.op == NirOp::LoadMemory && in.args.size() == 1 && !in.isVolatile) {
            key = "loadmem:" + std::to_string(in.args[0]) + ":" + std::to_string(in.width);
        }
        if (key.empty()) continue;
        auto& list = table[key];
        bool replaced = false;
        for (const auto prior : list) {
            const auto ownerPrior = g.owner[prior];
            const auto ownerCur = g.owner[pc];
            if (in.op == NirOp::LoadMemory) {
                if (ownerCur == ownerPrior) {
                    if (unsafePrefix[pc] != unsafePrefix[prior + 1]) continue;
                } else {
                    if (g.preds[ownerCur].size() != 1 ||
                        g.preds[ownerCur][0] != ownerPrior ||
                        unsafePrefix[pc] != unsafePrefix[prior + 1]) continue;
                }
            }
            if ((ownerCur == ownerPrior && prior < pc) ||
                (ownerCur != ownerPrior && g.dominates[ownerCur][ownerPrior])) {
                const Reg canonical = *fn.code[prior].dest;
                if (canonical != *in.dest) {
                    substitutions.emplace(*in.dest, canonical);
                    in.op = NirOp::Nop;
                    in.dest.reset();
                    in.args.clear();
                    changed = true;
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced) list.push_back(pc);
    }
    if (substitutions.empty()) return changed;
    const auto resolve = [&](Reg reg) {
        for (std::size_t steps = 0; steps < substitutions.size(); ++steps) {
            const auto it = substitutions.find(reg);
            if (it == substitutions.end() || it->second == reg) break;
            reg = it->second;
        }
        return reg;
    };
    for (auto& in : fn.code) {
        for (auto& arg : in.args) arg = resolve(arg);
    }
    return true;
}
// Integer identities preserve wraparound semantics and never remove the
// evaluation of operand instructions (which remain in the NIR).
bool integerStrengthReduction(NirFunction&fn) {
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    std::unordered_map<Reg,std::int64_t> values;
    for(const auto& i:fn.code)if(i.op==NirOp::Const&&i.dest)
        if(const auto p=std::get_if<std::int64_t>(&i.literal))values[*i.dest]=*p;
    bool changed=false;
    for(auto& in:fn.code){
        if(!in.dest||in.op!=NirOp::Binary||in.args.size()!=2||!safeIntResult(in))continue;
        const auto left=values.find(in.args[0]),right=values.find(in.args[1]);
        const bool l0=left!=values.end()&&left->second==0;
        const bool r0=right!=values.end()&&right->second==0;
        const bool r1=right!=values.end()&&right->second==1;
        const bool knownZero=(in.text=="*"&&(l0||r0))||
                             (in.text=="%"&&r1);
        if(!knownZero)continue;
        // Avoid rewriting instructions that might have typed checked
        // arithmetic semantics different from our wraparound i64 fold.
        if(in.type.kind!=TypeKind::Int&&in.type.kind!=TypeKind::I64)continue;
        in.op=NirOp::Const;in.literal=std::int64_t{0};
        in.args.clear();in.text.clear();changed=true;
    }
    return changed;
}
// Instruction scheduling (register-pressure form): sink constant definitions
// inside one basic block to immediately before their first local use. No
// branch or exception moves; no change to the order of effectful operations.
// Unused and externally consumed constants stay put.
bool scheduleLocalConstants(NirFunction& fn) {
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    bool changed=false;
    for(const auto& span:g.spans){
        for(std::size_t pc=span.first;pc<span.second;++pc){
            const auto& in=fn.code[pc];
            if(in.op!=NirOp::Const||!in.dest||
               !(std::holds_alternative<std::int64_t>(in.literal)||
                 std::holds_alternative<bool>(in.literal)))continue;
            const Reg output=*in.dest;
            std::size_t first=span.second;
            for(std::size_t next=pc+1;next<span.second;++next) {
                if(std::find(fn.code[next].args.begin(),fn.code[next].args.end(),output)
                    !=fn.code[next].args.end()) {first=next;break;}
            }
            if(first<=pc+1||first>=span.second)continue;
            // Rotating the literal to first-1 does not alter instruction
            // indices, branch destinations, or relative order of effects.
            std::rotate(fn.code.begin()+static_cast<std::ptrdiff_t>(pc),
                        fn.code.begin()+static_cast<std::ptrdiff_t>(pc+1),
                        fn.code.begin()+static_cast<std::ptrdiff_t>(first));
            changed=true;
        }
    }
    return changed;
}
// LICM for a single-entry *structured* natural loop. Only hoists Const,
// which cannot trap, allocate, alias or change numerical behavior. Any branch
// inside the body, exceptional operation or external entry blocks movement.
bool hoistLoopLiteral(NirFunction& fn) {
    const Graph analysis=graphOf(fn);
    if(!analysis.uniqueDefs||!analysis.validDominance)return false;
    const std::size_t n=fn.code.size();
    if(n<5)return false;
    for(std::size_t back=0;back<n;++back){
        if(fn.code[back].op!=NirOp::Jump||fn.code[back].target>=back)continue;
        const std::size_t header=fn.code[back].target;
        bool external=false;
        for(std::size_t k=0;k<n;++k){
            const auto& i=fn.code[k];
            if(i.op==NirOp::Try||i.op==NirOp::InlineAsm)return false;
            if(k>=header&&k<=back)continue;
            // Entering anywhere inside the loop without traversing the
            // preheader would violate the moved definition's dominance.
            if((i.op==NirOp::Jump||i.op==NirOp::JumpIfFalse)&&
               i.target>=header&&i.target<=back)external=true;
        }
        if(external)continue;
        std::size_t branch=n;bool structured=true;
        for(std::size_t k=header;k<back;++k){
            const auto& in=fn.code[k];
            if(in.op==NirOp::JumpIfFalse){
                if(branch!=n||in.target<=back){structured=false;break;}
                branch=k;continue;
            }
            if(in.op==NirOp::Jump||in.op==NirOp::Return||in.op==NirOp::Throw){
                structured=false;break;
            }
        }
        if(!structured||branch==n)continue;
        for(std::size_t candidate=header;candidate<back;++candidate){
            if(candidate==branch)continue;
            const auto& instruction=fn.code[candidate];
            if(!instruction.dest)continue;
            bool pureInvariant=instruction.op==NirOp::Const;
            if(instruction.op==NirOp::Binary&&instruction.args.size()==2&&
               safeIntResult(instruction)&&
               (instruction.text=="+"||instruction.text=="-"||
                instruction.text=="*")){
                pureInvariant=true;
                // Registers must be defined before the loop and their unique
                // definitions must dominate the preheader. No memory loads,
                // calls, divisions, overflow traps or volatile effects move.
                for(Reg arg:instruction.args){
                    const auto def=analysis.definitions.find(arg);
                    if(def==analysis.definitions.end()||def->second>=header||
                       !analysis.dominates[analysis.owner[header]]
                                          [analysis.owner[def->second]]){
                        pureInvariant=false;break;
                    }
                }
            }else if(instruction.op==NirOp::Cast&&instruction.args.size()==1&&safeIntResult(instruction)){
                pureInvariant=true;
                const auto def=analysis.definitions.find(instruction.args[0]);
                if(def==analysis.definitions.end()||def->second>=header||
                   !analysis.dominates[analysis.owner[header]]
                                      [analysis.owner[def->second]]){
                    pureInvariant=false;
                }
            }else if(instruction.op==NirOp::Load&&!instruction.isVolatile){
                bool modifiedInLoop=false;
                for(std::size_t k=header;k<=back;++k){
                    const auto& in=fn.code[k];
                    if((in.op==NirOp::Store||in.op==NirOp::AddressOf)&&in.text==instruction.text){
                        modifiedInLoop=true;break;
                    }
                    if(in.op==NirOp::Call||in.op==NirOp::InlineAsm){
                        modifiedInLoop=true;break;
                    }
                }
                if(!modifiedInLoop)pureInvariant=true;
            }else if(instruction.op==NirOp::PtrOffset&&instruction.args.size()==2){
                pureInvariant=true;
                for(Reg arg:instruction.args){
                    const auto def=analysis.definitions.find(arg);
                    if(def==analysis.definitions.end()||def->second>=header||
                       !analysis.dominates[analysis.owner[header]]
                                          [analysis.owner[def->second]]){
                        pureInvariant=false;break;
                    }
                }
            }
            if(!pureInvariant)continue;
            const auto reg=*instruction.dest;
            bool outside=false;
            for(std::size_t k=0;k<n&&!outside;++k)
                if(k<header||k>back)for(Reg arg:fn.code[k].args)
                    if(arg==reg){outside=true;break;}
            if(outside)continue;
            const auto saved=instruction;
            fn.code[candidate].op=NirOp::Nop;
            fn.code[candidate].dest.reset();
            fn.code[candidate].args.clear();
            fn.code.insert(fn.code.begin()+static_cast<std::ptrdiff_t>(header),saved);
            // The backedge must bypass the new preheader constant, but the
            // initial fallthrough executes it once.
            for(std::size_t k=0;k<fn.code.size();++k){
                auto& in=fn.code[k];
                if(in.op!=NirOp::Jump&&in.op!=NirOp::JumpIfFalse)continue;
                const std::size_t oldTarget=in.target;
                if(oldTarget>=header){
                    if(oldTarget==header&&k>header&&k<=back+1)in.target=header+1;
                    else in.target=oldTarget+1;
                }
            }
            return true;
        }
    }
    return false;
}
// A prior identical bounds check dominates this point when virtual register
// definitions are unique. Trap-on-failure means reaching the later check proves
// that the earlier one succeeded with the same index and length.
bool eliminateDominatedChecks(NirFunction& fn,const Graph& g){
    if(!g.uniqueDefs||!g.validDominance)return false;
    std::map<std::pair<Reg,Reg>,std::vector<std::size_t>> checked;
    bool changed=false;
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        auto& in=fn.code[pc];
        if(in.op!=NirOp::CheckBounds||in.args.size()!=2)continue;
        const auto key=std::make_pair(in.args[0],in.args[1]);
        const auto block=g.owner[pc];
        bool redundant=false;
        for(const auto prev:checked[key]){
            const auto prior=g.owner[prev];
            if((prior==block&&prev<pc)||(prior!=block&&g.dominates[block][prior])){
                redundant=true;break;
            }
        }
        if(redundant){in.op=NirOp::Nop;in.args.clear();changed=true;}
        else checked[key].push_back(pc);
    }
    return changed;
}
// Range proof for a canonical unsigned loop/conditional:
//    if/while (index < bound) { array[index] ... }
// A true-edge-dominating comparison plus zero intervening writes to the
// indexed source variable makes the fixed-array CheckBounds redundant.
// Any unknown alias, extra entry, mutation or non-unsigned index fails closed.
bool eliminateGuardedBounds(NirFunction& fn,const Graph& g){
    if(!g.uniqueDefs||!g.validDominance)return false;
    std::unordered_map<Reg,std::int64_t> constants;
    std::unordered_map<Reg,std::string> loads;
    for(const auto& in:fn.code){
        if(!in.dest)continue;
        if(in.op==NirOp::Const){
            if(auto value=std::get_if<std::int64_t>(&in.literal))constants[*in.dest]=*value;
        }else if(in.op==NirOp::Cast&&in.args.size()==1&&
                 (in.text=="usize"||in.text=="u64"||in.text=="int"||
                  in.text=="i64"||in.text=="isize")){
            const auto it=constants.find(in.args[0]);
            if(it!=constants.end())constants[*in.dest]=it->second;
        }else if(in.op==NirOp::Load)loads[*in.dest]=in.text;
    }
    std::unordered_map<std::string,std::pair<std::size_t,std::int64_t>> constVars;
    for(const auto& in:fn.code){
        if(in.op==NirOp::Store&&in.args.size()==1){
            auto it=constants.find(in.args[0]);
            if(it!=constants.end()){
                auto& cv=constVars[in.text];
                ++cv.first;cv.second=it->second;
            }else constVars[in.text].first+=2;
        }else if(in.op==NirOp::AddressOf)constVars[in.text].first+=2;
    }
    for(const auto& in:fn.code){
        if(!in.dest)continue;
        if(in.op==NirOp::Load){
            auto it=constVars.find(in.text);
            if(it!=constVars.end()&&it->second.first==1)
                constants[*in.dest]=it->second.second;
        }
    }
    // A backedge from AFTER a check into the protected body can bypass the
    // guard that proved its bound. Dominance alone does not establish that
    // the scalar still satisfies the guard after another loop iteration.
    std::vector<std::pair<std::size_t,std::size_t>> backedges;
    for(std::size_t edgePc=0;edgePc<fn.code.size();++edgePc){
        const auto& edge=fn.code[edgePc];
        if((edge.op==NirOp::Jump||edge.op==NirOp::JumpIfFalse)&&
           edge.target<edgePc)
            backedges.emplace_back(edgePc,edge.target);
    }
    // Pre-index every unknown-write barrier and direct named-local Store.
    // The previous guard-proof scan walked all instructions between the
    // defining Load and each candidate CheckBounds, potentially quadratic
    // or worse when several guards protect large array-heavy loops.
    const auto barrier=[](NirOp op){
        return op==NirOp::Call||op==NirOp::InlineAsm||
               op==NirOp::AtomicStore||
               op==NirOp::AtomicExchange||
               op==NirOp::AtomicCompareExchange;
    };
    std::unordered_set<std::string> addressTakenVars;
    bool hasTryOrInlineAsm=false;
    std::unordered_set<Reg> stackRoots;
    std::unordered_map<Reg,Reg> ptrParent;
    for(const auto& in:fn.code){
        if(in.op==NirOp::AddressOf&&!in.text.empty())addressTakenVars.insert(in.text);
        if(in.op==NirOp::Try||in.op==NirOp::InlineAsm)hasTryOrInlineAsm=true;
        if(in.op==NirOp::StackAlloc&&in.dest)stackRoots.insert(*in.dest);
        if((in.op==NirOp::PtrOffset||in.op==NirOp::Cast)&&in.dest&&!in.args.empty())
            ptrParent[*in.dest]=in.args[0];
    }
    const auto isStackRooted=[&](Reg p){
        for(int depth=0;depth<16;++depth){
            if(stackRoots.count(p))return true;
            auto it=ptrParent.find(p);
            if(it==ptrParent.end())break;
            p=it->second;
        }
        return false;
    };
    std::vector<std::size_t> unsafePrefix(fn.code.size()+1,0);
    std::vector<std::size_t> storeMemPrefix(fn.code.size()+1,0);
    std::unordered_map<std::string,std::vector<std::size_t>> storeLocations;
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        bool isBarrier=barrier(in.op);
        if(!isBarrier&&in.op==NirOp::StoreMemory){
            if(in.args.empty()||!isStackRooted(in.args[0]))isBarrier=true;
        }
        unsafePrefix[pc+1]=unsafePrefix[pc]+(isBarrier?1u:0u);
        storeMemPrefix[pc+1]=storeMemPrefix[pc]+(in.op==NirOp::StoreMemory?1u:0u);
        if(in.op==NirOp::Store)storeLocations[in.text].push_back(pc);
    }
    const auto invalidated=[&](const std::string& name,
                               std::size_t from,std::size_t until){
        if(from+1>=until)return false;
        if(unsafePrefix[until]!=unsafePrefix[from+1])return true;
        if(addressTakenVars.count(name)&&storeMemPrefix[until]!=storeMemPrefix[from+1])return true;
        const auto it=storeLocations.find(name);
        if(it==storeLocations.end())return false;
        const auto pos=std::lower_bound(it->second.begin(),it->second.end(),from+1);
        return pos!=it->second.end()&&*pos<until;
    };
    const auto bypassesGuard=[&](std::size_t guard,std::size_t checkPc,const std::string& varName=""){
        for(const auto& edge:backedges){
            if(edge.first>checkPc&&edge.second>guard&&edge.second<=checkPc){
                if(varName.empty())return true;
                if(unsafePrefix[edge.first+1]!=unsafePrefix[edge.second])return true;
                if(addressTakenVars.count(varName)&&storeMemPrefix[edge.first+1]!=storeMemPrefix[edge.second])return true;
                const auto it=storeLocations.find(varName);
                if(it!=storeLocations.end()){
                    const auto pos=std::lower_bound(it->second.begin(),it->second.end(),edge.second);
                    if(pos!=it->second.end()&&*pos<=edge.first)
                        return true;
                }
            }
        }
        return false;
    };
    const auto integerConst=[&](Reg r)->std::optional<std::int64_t>{
        const auto it=constants.find(r);
        if(it==constants.end())return std::nullopt;
        return it->second;
    };
    std::unordered_map<std::string,bool> nonNegativeVarCache;
    const auto isNonNegativeVar=[&](const std::string& varName)->bool{
        auto cached=nonNegativeVarCache.find(varName);
        if(cached!=nonNegativeVarCache.end())return cached->second;
        const auto it=storeLocations.find(varName);
        if(it==storeLocations.end()||it->second.empty())return false;
        bool ok=true;
        for(std::size_t storePc:it->second){
            const auto& storeIn=fn.code[storePc];
            if(storeIn.args.empty()){ok=false;break;}
            const Reg arg=storeIn.args[0];
            const auto c=integerConst(arg);
            if(c&&*c>=0)continue;
            auto def=g.definitions.find(arg);
            if(def!=g.definitions.end()){
                const auto& addIn=fn.code[def->second];
                if(addIn.op==NirOp::Binary&&addIn.text=="+"&&addIn.args.size()==2){
                    const auto biasR=integerConst(addIn.args[1]);
                    const auto biasL=integerConst(addIn.args[0]);
                    const auto lName=loads.find(addIn.args[0]);
                    const auto rName=loads.find(addIn.args[1]);
                    if(biasR&&*biasR>=0&&lName!=loads.end()&&lName->second==varName)
                        continue;
                    if(biasL&&*biasL>=0&&rName!=loads.end()&&rName->second==varName)
                        continue;
                }
            }
            ok=false;
            break;
        }
        nonNegativeVarCache[varName]=ok;
        return ok;
    };
    bool changed=false;
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        auto& check=fn.code[pc];
        if(check.op!=NirOp::CheckBounds||check.args.size()!=2)continue;

        // Recognize 2D indexed bounds: (row * stride) + col
        auto limit=constants.find(check.args[1]);
        if(limit!=constants.end()&&limit->second>0){
            bool is2D=false;
            Reg rowReg=0,colReg=0;
            std::int64_t stride=0;
            if(!loads.count(check.args[0])){
                auto def=g.definitions.find(check.args[0]);
                if(def!=g.definitions.end()){
                    const auto& addIn=fn.code[def->second];
                    if(addIn.op==NirOp::Binary&&addIn.text=="+"&&addIn.args.size()==2){
                        auto checkMul=[&](Reg mReg,Reg otherReg)->bool{
                            auto mDef=g.definitions.find(mReg);
                            if(mDef!=g.definitions.end()){
                                const auto& mulIn=fn.code[mDef->second];
                                if(mulIn.op==NirOp::Binary&&mulIn.text=="*"&&mulIn.args.size()==2){
                                    auto fR=integerConst(mulIn.args[1]);
                                    auto fL=integerConst(mulIn.args[0]);
                                    if(fR&&*fR>0){
                                        stride=*fR;rowReg=mulIn.args[0];colReg=otherReg;return true;
                                    }else if(fL&&*fL>0){
                                        stride=*fL;rowReg=mulIn.args[1];colReg=otherReg;return true;
                                    }
                                }
                            }
                            return false;
                        };
                        if(checkMul(addIn.args[0],addIn.args[1])||checkMul(addIn.args[1],addIn.args[0])){
                            is2D=true;
                        }
                    }
                }
            }
            if(is2D&&loads.count(rowReg)&&loads.count(colReg)){
                const auto rowName=loads.find(rowReg);
                const auto colName=loads.find(colReg);
                if(isNonNegativeVar(rowName->second)&&isNonNegativeVar(colName->second)){
                    std::optional<std::int64_t> maxRow,maxCol;
                    for(std::size_t guardPc=0;guardPc<pc;++guardPc){
                        const auto& branch=fn.code[guardPc];
                        if(branch.op!=NirOp::JumpIfFalse||branch.args.size()!=1||
                           branch.target<=pc||guardPc+1>=fn.code.size())continue;
                        auto def=g.definitions.find(branch.args[0]);
                        if(def==g.definitions.end()||def->second>=guardPc)continue;
                        const auto& cmp=fn.code[def->second];
                        if(cmp.op!=NirOp::Binary||cmp.args.size()!=2||
                           (cmp.text!="<"&&cmp.text!="<="))continue;
                        const auto cName=loads.find(cmp.args[0]);
                        const auto upper=constants.find(cmp.args[1]);
                        if(cName==loads.end()||upper==constants.end()||upper->second<0)continue;
                        if(!g.dominates[g.owner[pc]][g.owner[guardPc+1]])continue;
                        const auto src=g.definitions.find(cmp.args[0]);
                        if(src==g.definitions.end()||src->second>=guardPc||
                           fn.code[src->second].op!=NirOp::Load)continue;
                        const std::int64_t bound=cmp.text=="<"?upper->second-1:upper->second;
                        if(cName->second==rowName->second&&!maxRow){
                            if(!bypassesGuard(guardPc,pc,rowName->second)&&!invalidated(rowName->second,src->second,pc))maxRow=bound;
                        }
                        if(cName->second==colName->second&&!maxCol){
                            if(!bypassesGuard(guardPc,pc,colName->second)&&!invalidated(colName->second,src->second,pc))maxCol=bound;
                        }
                    }
                    if(maxRow&&maxCol&&*maxRow>=0&&*maxCol>=0){
                        if(*maxRow<=(limit->second-1-*maxCol)/stride){
                            check.op=NirOp::Nop;check.args.clear();changed=true;continue;
                        }
                    }
                }
            }
        }

        // Recognize the checked affine expression i*scale+offset.
        // Only positive literal scale/nonnegative bias and identical
        // integer widths qualify. Prove the complete expression cannot
        // wrap, rather than trusting machine arithmetic modulo 2^width.
        Reg baseIndex=check.args[0];
        std::int64_t offset=0,scale=1;
        const auto checkedKind=operandType(fn,check.args[0]);
        if(!loads.count(baseIndex)){
            auto def=g.definitions.find(baseIndex);
            if(def!=g.definitions.end()){
                const auto& outer=fn.code[def->second];
                if(outer.op==NirOp::Binary&&outer.text=="+"&&
                   outer.args.size()==2){
                    const auto biasR=integerConst(outer.args[1]);
                    const auto biasL=integerConst(outer.args[0]);
                    if(biasR&&*biasR>=0){
                        offset=*biasR;
                        baseIndex=outer.args[0];
                    }else if(biasL&&*biasL>=0){
                        offset=*biasL;
                        baseIndex=outer.args[1];
                    }
                }
            }
        }
        if(!loads.count(baseIndex)){
            auto def=g.definitions.find(baseIndex);
            if(def!=g.definitions.end()){
                const auto& mul=fn.code[def->second];
                if(mul.op==NirOp::Binary&&mul.text=="*"&&
                   mul.args.size()==2){
                    const auto factorR=integerConst(mul.args[1]);
                    const auto factorL=integerConst(mul.args[0]);
                    if(factorR&&*factorR>0){
                        scale=*factorR;
                        baseIndex=mul.args[0];
                    }else if(factorL&&*factorL>0){
                        scale=*factorL;
                        baseIndex=mul.args[1];
                    }
                }
            }
        }
        if(limit==constants.end()&&scale==1&&offset==0&&loads.count(check.args[0])){
            const auto idxName=loads.find(check.args[0]);
            const auto idxDef=g.definitions.find(check.args[0]);
            if(idxDef!=g.definitions.end()&&idxDef->second<pc&&
               fn.code[idxDef->second].op==NirOp::Load&&!fn.code[idxDef->second].isVolatile&&
               (unsignedType(checkedKind)||(signedIndexType(checkedKind)&&isNonNegativeVar(idxName->second)))){
                auto resolveBound=[&](Reg bReg,std::string& outVar,bool& isSliceLen,std::size_t& outDefPc)->bool{
                    auto d=g.definitions.find(bReg);
                    if(d==g.definitions.end()||d->second>=pc)return false;
                    const auto& bin=fn.code[d->second];
                    if(bin.op==NirOp::SliceLen&&bin.args.size()==1){
                        auto sl=loads.find(bin.args[0]);
                        auto sd=g.definitions.find(bin.args[0]);
                        if(sl!=loads.end()&&sd!=g.definitions.end()&&sd->second<d->second&&
                           fn.code[sd->second].op==NirOp::Load&&!fn.code[sd->second].isVolatile&&
                           !addressTakenVars.count(sl->second)){
                            outVar=sl->second;isSliceLen=true;outDefPc=sd->second;return true;
                        }
                    }else if(bin.op==NirOp::Load&&!bin.isVolatile&&!addressTakenVars.count(bin.text)){
                        outVar=bin.text;isSliceLen=false;outDefPc=d->second;return true;
                    }
                    return false;
                };
                std::string checkBoundVar;bool checkIsSlice=false;std::size_t checkBoundDefPc=0;
                const bool hasBound=resolveBound(check.args[1],checkBoundVar,checkIsSlice,checkBoundDefPc);
                for(std::size_t guardPc=0;guardPc<pc;++guardPc){
                    const auto& branch=fn.code[guardPc];
                    if(branch.op!=NirOp::JumpIfFalse||branch.args.size()!=1||
                       branch.target<=pc||guardPc+1>=fn.code.size())continue;
                    auto def=g.definitions.find(branch.args[0]);
                    if(def==g.definitions.end()||def->second>=guardPc)continue;
                    const auto& comparison=fn.code[def->second];
                    if(comparison.op!=NirOp::Binary||comparison.text!="<"||comparison.args.size()!=2)continue;
                    const auto cmpIdx=loads.find(comparison.args[0]);
                    const auto cmpSrc=g.definitions.find(comparison.args[0]);
                    if(cmpIdx==loads.end()||cmpIdx->second!=idxName->second||
                       cmpSrc==g.definitions.end()||cmpSrc->second>=guardPc||
                       fn.code[cmpSrc->second].op!=NirOp::Load||fn.code[cmpSrc->second].isVolatile)continue;
                    if(operandType(fn,comparison.args[0])!=checkedKind)continue;
                    bool sameBound=(comparison.args[1]==check.args[1]);
                    std::size_t boundMinPc=checkBoundDefPc;
                    const std::string& boundVar=checkBoundVar;
                    if(!sameBound&&hasBound){
                        std::string gVar;bool gIsSlice=false;std::size_t gDefPc=0;
                        if(resolveBound(comparison.args[1],gVar,gIsSlice,gDefPc)&&
                           gIsSlice==checkIsSlice&&gVar==checkBoundVar){
                            sameBound=true;
                            boundMinPc=std::min(boundMinPc,gDefPc);
                        }
                    }
                    if(!sameBound)continue;
                    if(!g.dominates[g.owner[pc]][g.owner[guardPc+1]]||
                       bypassesGuard(guardPc,pc,idxName->second))continue;
                    if(invalidated(idxName->second,std::min(cmpSrc->second,idxDef->second),pc))continue;
                    if(!boundVar.empty()&&(bypassesGuard(guardPc,pc,boundVar)||invalidated(boundVar,boundMinPc,pc)))continue;
                    check.op=NirOp::Nop;check.args.clear();changed=true;break;
                }
                if(check.op==NirOp::Nop)continue;
            }
        }
        auto indexName=loads.find(baseIndex);
        if(indexName==loads.end()||limit==constants.end()||
           limit->second<=offset||scale<=0)continue;
        const auto baseDefinition=g.definitions.find(baseIndex);
        if(baseDefinition==g.definitions.end()||
           baseDefinition->second>=pc||
           fn.code[baseDefinition->second].op!=NirOp::Load||
           fn.code[baseDefinition->second].isVolatile)continue;
        const bool checkedUnsigned=unsignedType(checkedKind);
        if(!checkedUnsigned&&!signedIndexType(checkedKind))continue;
        // Do not reason about the contents of memory, slices, arbitrary
        // pointer aliases, or dynamic bounds. Only named scalar loads.
        for(std::size_t guardPc=0;guardPc<pc;++guardPc){
            const auto& branch=fn.code[guardPc];
            if(branch.op!=NirOp::JumpIfFalse||branch.args.size()!=1||
               branch.target<=pc||guardPc+1>=fn.code.size())continue;
            auto def=g.definitions.find(branch.args[0]);
            if(def==g.definitions.end()||def->second>=guardPc)continue;
            const auto& comparison=fn.code[def->second];
            if(comparison.op!=NirOp::Binary||comparison.args.size()!=2||
               (comparison.text!="<"&&comparison.text!="<="))continue;
            const auto name=loads.find(comparison.args[0]);
            const auto upper=constants.find(comparison.args[1]);
            if(name==loads.end()||name->second!=indexName->second||
               upper==constants.end()||upper->second<0)continue;
            if(operandType(fn,comparison.args[0])!=checkedKind)continue;
            // Guard <U permits base <=U-1, while <=U permits base<=U.
            // Compute multiplication bounds by division to avoid any
            // optimizer-side int64 overflow, including INT64_MAX literals.
            if(comparison.text=="<"&&upper->second==0)continue;
            const auto maxBase=comparison.text=="<"?
                upper->second-1:upper->second;
            std::int64_t maxValue=std::numeric_limits<std::int64_t>::max();
            if(checkedKind==TypeKind::I8)maxValue=127;
            else if(checkedKind==TypeKind::I16)maxValue=32767;
            else if(checkedKind==TypeKind::I32)maxValue=2147483647;
            else if(checkedKind==TypeKind::U8)maxValue=255;
            else if(checkedKind==TypeKind::U16)maxValue=65535;
            else if(checkedKind==TypeKind::U32)maxValue=4294967295LL;
            // The result must be < fixedBound and fit its original type.
            const auto maximum=std::min(limit->second-1,maxValue);
            const bool proven=maximum>=offset&&
                maxBase<=(maximum-offset)/scale;
            if(!proven)continue;
            if(!proven||!g.dominates[g.owner[pc]][g.owner[guardPc+1]]||
               bypassesGuard(guardPc,pc,indexName->second))continue;
            // BOTH the index source and guard source must observe the same
            // named-local state. A previously unhandled case was an older
            // checked index loaded BEFORE a Store and then a newer guard
            // load AFTER the Store. Scanning only from the guard Load was
            // unsound, even though its own value remained unchanged.
            const auto source=g.definitions.find(comparison.args[0]);
            if(source==g.definitions.end()||source->second>=guardPc||
               fn.code[source->second].op!=NirOp::Load||
               fn.code[source->second].isVolatile)continue;
            const auto earliest=std::min(source->second,
                                         baseDefinition->second);
            if(invalidated(indexName->second,earliest,pc))continue;
            if(!checkedUnsigned){
                // Signed x < bound proves only the upper half of 0 <= x < bound.
                // If the variable is provably non-negative induction variable,
                // or guarded by x >= 0, then 0 <= x < bound is proven.
                bool nonnegative=isNonNegativeVar(indexName->second);
                if(!nonnegative){
                    for(std::size_t lowerPc=0;lowerPc<guardPc;++lowerPc){
                        const auto& lowerBranch=fn.code[lowerPc];
                        if(lowerBranch.op!=NirOp::JumpIfFalse||
                           lowerBranch.args.size()!=1||lowerBranch.target<=pc||
                           lowerPc+1>=fn.code.size())continue;
                        const auto lowerDef=g.definitions.find(lowerBranch.args[0]);
                        if(lowerDef==g.definitions.end()||lowerDef->second>=lowerPc)
                            continue;
                        const auto& lowerCompare=fn.code[lowerDef->second];
                        if(lowerCompare.op!=NirOp::Binary||
                           lowerCompare.text!=">="||lowerCompare.args.size()!=2)
                            continue;
                        const auto lowerName=loads.find(lowerCompare.args[0]);
                        const auto lowerConst=constants.find(lowerCompare.args[1]);
                        if(lowerName==loads.end()||
                           lowerName->second!=indexName->second||
                           lowerConst==constants.end()||lowerConst->second!=0||
                           !signedIndexType(operandType(fn,lowerCompare.args[0]))||
                           !g.dominates[g.owner[pc]][g.owner[lowerPc+1]]||
                           bypassesGuard(lowerPc,pc,indexName->second))
                            continue;
                        const auto lowerLoad=g.definitions.find(lowerCompare.args[0]);
                        if(lowerLoad==g.definitions.end()||
                           lowerLoad->second>=lowerPc||
                           fn.code[lowerLoad->second].op!=NirOp::Load)
                            continue;
                        if(!invalidated(indexName->second,lowerLoad->second,pc)){
                            nonnegative=true;break;
                        }
                    }
                }
                if(!nonnegative)continue;
            }
            check.op=NirOp::Nop;check.args.clear();changed=true;break;
        }
        if(check.op==NirOp::CheckBounds&&!hasTryOrInlineAsm&&
           !addressTakenVars.count(indexName->second)&&
           signedIndexType(checkedKind)&&scale==1&&limit->second>offset){
            const auto& vName=indexName->second;
            const auto stIt=storeLocations.find(vName);
            const std::int64_t maxBaseAllowed=limit->second-1-offset;
            if(stIt!=storeLocations.end()&&!stIt->second.empty()){
                // Check if var >= 0 dominates the CheckBounds directly, OR if offset >= 1
                // and every decrement var = var - step (step <= offset) is itself guarded
                // by var >= 0 (ensuring var >= -offset after decrement).
                bool hasZeroLowerGuard=false;
                const auto guardedNonNeg=[&](std::size_t targetPc)->bool{
                    for(std::size_t lowerPc=0;lowerPc<targetPc;++lowerPc){
                        const auto& lb=fn.code[lowerPc];
                        if(lb.op!=NirOp::JumpIfFalse||lb.args.size()!=1||
                           lb.target<=targetPc||lowerPc+1>=fn.code.size())continue;
                        const auto ld=g.definitions.find(lb.args[0]);
                        if(ld==g.definitions.end()||ld->second>=lowerPc)continue;
                        const auto& cmp=fn.code[ld->second];
                        if(cmp.op!=NirOp::Binary||cmp.text!=">="||cmp.args.size()!=2)continue;
                        const auto lName=loads.find(cmp.args[0]);
                        const auto lConst=constants.find(cmp.args[1]);
                        if(lName==loads.end()||lName->second!=vName||
                           lConst==constants.end()||lConst->second!=0||
                           !signedIndexType(operandType(fn,cmp.args[0]))||
                           !g.dominates[g.owner[targetPc]][g.owner[lowerPc+1]]||
                           bypassesGuard(lowerPc,targetPc,vName))continue;
                        const auto lLoad=g.definitions.find(cmp.args[0]);
                        if(lLoad==g.definitions.end()||lLoad->second>=lowerPc||
                           fn.code[lLoad->second].op!=NirOp::Load||
                           fn.code[lLoad->second].isVolatile)continue;
                        if(!invalidated(vName,lLoad->second,targetPc))return true;
                    }
                    return false;
                };
                hasZeroLowerGuard=guardedNonNeg(pc);
                if(hasZeroLowerGuard||offset>=1){
                    bool sawInit=false,allValid=true;
                    for(std::size_t spc:stIt->second){
                        const auto& st=fn.code[spc];
                        if(st.isVolatile||st.args.size()!=1){allValid=false;break;}
                        const Reg valReg=st.args[0];
                        if(const auto c=integerConst(valReg)){
                            if(*c>=0&&*c<=maxBaseAllowed){sawInit=true;continue;}
                            allValid=false;break;
                        }
                        const auto defIt=g.definitions.find(valReg);
                        if(defIt==g.definitions.end()){allValid=false;break;}
                        const auto& subIn=fn.code[defIt->second];
                        if(subIn.op!=NirOp::Binary||subIn.text!="-"||subIn.args.size()!=2){
                            allValid=false;break;
                        }
                        const auto lhsLoad=loads.find(subIn.args[0]);
                        const auto rhsConst=integerConst(subIn.args[1]);
                        if(lhsLoad==loads.end()||!rhsConst||*rhsConst<0||*rhsConst>1024){
                            allValid=false;break;
                        }
                        if(lhsLoad->second==vName){
                            if(!hasZeroLowerGuard&&(*rhsConst>offset||!guardedNonNeg(spc))){
                                allValid=false;break;
                            }
                            continue;
                        }
                        // Init from outer var: var = outer - d, check outer < U dominates spc
                        bool outerBounded=isNonNegativeVar(lhsLoad->second)&&
                            (hasZeroLowerGuard||*rhsConst<=offset);
                        if(outerBounded){
                            bool outerGuard=false;
                            const auto outerKind=operandType(fn,subIn.args[0]);
                            for(std::size_t gPc=0;gPc<spc;++gPc){
                                const auto& br=fn.code[gPc];
                                if(br.op!=NirOp::JumpIfFalse||br.args.size()!=1||
                                   br.target<=spc||gPc+1>=fn.code.size())continue;
                                const auto gd=g.definitions.find(br.args[0]);
                                if(gd==g.definitions.end()||gd->second>=gPc)continue;
                                const auto& gcmp=fn.code[gd->second];
                                if(gcmp.op!=NirOp::Binary||gcmp.args.size()!=2||
                                   (gcmp.text!="<"&&gcmp.text!="<="))continue;
                                const auto gn=loads.find(gcmp.args[0]);
                                const auto gu=constants.find(gcmp.args[1]);
                                if(gn==loads.end()||gn->second!=lhsLoad->second||
                                   gu==constants.end()||gu->second<0||
                                   operandType(fn,gcmp.args[0])!=outerKind)continue;
                                if(gcmp.text=="<"&&gu->second==0)continue;
                                const std::int64_t oMax=gcmp.text=="<"?gu->second-1:gu->second;
                                if(oMax-*rhsConst>maxBaseAllowed)continue;
                                if(!g.dominates[g.owner[spc]][g.owner[gPc+1]]||
                                   bypassesGuard(gPc,spc,lhsLoad->second))continue;
                                const auto gSrc=g.definitions.find(gcmp.args[0]);
                                const auto lSrc=g.definitions.find(subIn.args[0]);
                                if(gSrc==g.definitions.end()||lSrc==g.definitions.end()||
                                   gSrc->second>=gPc||lSrc->second>=spc||
                                   fn.code[gSrc->second].op!=NirOp::Load||
                                   fn.code[lSrc->second].op!=NirOp::Load)continue;
                                if(!invalidated(lhsLoad->second,std::min(gSrc->second,lSrc->second),spc)){
                                    outerGuard=true;break;
                                }
                            }
                            if(outerGuard){sawInit=true;continue;}
                        }
                        allValid=false;break;
                    }
                    if(sawInit&&allValid){
                        check.op=NirOp::Nop;check.args.clear();changed=true;
                    }
                }
            }
        }
    }
    return changed;
}
// Return true for a global memory-version change or synchronization barrier.
// The single alias partition is deliberately conservative: any unknown call,
// named-local Store, atomic operation or volatile access invalidates earlier
// normal loads, irrespective of whether aliasing can be disproved locally.
bool memoryClobber(const NirInstruction& in){
    if(in.isVolatile&&(in.op==NirOp::Load||
                       in.op==NirOp::LoadMemory))return true;
    switch(in.op){
        case NirOp::Store:case NirOp::StoreMemory:
        case NirOp::AtomicLoad:case NirOp::AtomicStore:
        case NirOp::AtomicExchange:case NirOp::AtomicCompareExchange:
        case NirOp::AtomicFence:case NirOp::Call:case NirOp::Intrinsic:
        case NirOp::InlineAsm:return true;
        default:return false;
    }
}
bool eliminateRepeatedStackLoads(NirFunction& fn){
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    if(std::any_of(fn.code.begin(),fn.code.end(),
        [](const NirInstruction& in){
            return in.op==NirOp::Try||in.op==NirOp::InlineAsm;
        }))return false;
    const NirAliasAnalysis alias(fn);
    std::unordered_map<Reg,NirMemorySsa> objectVersions;
    std::unordered_map<Reg,std::vector<std::size_t>> candidates;
    std::unordered_map<Reg,Reg> replace;
    for(std::size_t pc=0;pc<fn.code.size();++pc){
        const auto& in=fn.code[pc];
        if(!in.dest||in.op!=NirOp::LoadMemory||in.isVolatile||
           in.args.size()!=1||!g.reachable[g.owner[pc]])continue;
        // Only scalar integer and Boolean loads qualify. Excluding
        // aggregate/pointer/string types also keeps this standalone
        // optimizer linked without any Type runtime implementation.
        const auto kind=in.type.kind;
        if(!(signedIndexType(kind)||unsignedType(kind)||
             kind==TypeKind::Bool))continue;
        const Reg ptr=in.args[0];
        if(alias.escapes(ptr))continue;
        const auto stored=objectVersions.find(ptr);
        const NirMemorySsa& memory=stored==objectVersions.end()?
            objectVersions.emplace(ptr,analyzeMemorySsaForPointer(fn,ptr)).first->second:
            stored->second;
        if(!memory.valid)continue;
        for(const auto previous:candidates[ptr]){
            const auto& first=fn.code[previous];
            if(memory.beforeInstruction[pc]!=
               memory.beforeInstruction[previous]||
               in.width!=first.width||in.type.kind!=first.type.kind)continue;
            if(g.owner[pc]==g.owner[previous]?previous>=pc:
               !g.dominates[g.owner[pc]][g.owner[previous]])continue;
            replace.emplace(*in.dest,*first.dest);
            break;
        }
        if(!replace.count(*in.dest))candidates[ptr].push_back(pc);
    }
    if(replace.empty())return false;
    const auto resolve=[&](Reg reg){
        for(std::size_t n=0;n<replace.size();++n){
            const auto it=replace.find(reg);
            if(it==replace.end()||it->second==reg)break;
            reg=it->second;
        }
        return reg;
    };
    for(auto& in:fn.code){
        for(auto& arg:in.args)arg=resolve(arg);
        if(in.op==NirOp::LoadMemory&&in.dest&&
           replace.count(*in.dest)){
            in.op=NirOp::Nop;
            in.args.clear();
            in.dest.reset();
        }
    }
    return true;
}
// Lower an executable scalar Phi for the simplest well-formed branch
// diamond. Construct the conceptual Phi at a join with two distinct scalar
// Store values, then emit predecessor-edge copies into the SAME new virtual
// register. This is not full Cytron SSA: loops and critical edges are denied.
//
// Copies use the already supported NIR Cast (identity for a value with the
// exact same type) so both x86-64 and VM lowering can consume the result.
// Deliberately run AFTER all passes requiring unique virtual definitions;
// physical register allocation already conservatively unions multiple defs.
bool lowerStraightDiamondPhi(NirFunction& fn){
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    if(std::any_of(fn.code.begin(),fn.code.end(),
        [](const NirInstruction& in){
            return in.op==NirOp::Try||in.op==NirOp::InlineAsm;
        }))return false;
    std::unordered_set<std::string> excluded;
    for(const auto& in:fn.code)
        if(in.op==NirOp::AddressOf||
           ((in.op==NirOp::Load||in.op==NirOp::Store)&&in.isVolatile))
            excluded.insert(in.text);
    const auto castName=[](TypeKind kind)->const char*{
        switch(kind){
            case TypeKind::Int:return "int";
            case TypeKind::I64:return "i64";
            case TypeKind::U64:return "u64";
            case TypeKind::Usize:return "usize";
            case TypeKind::Isize:return "isize";
            case TypeKind::Bool:return "bool";
            default:return nullptr;
        }
    };
    for(std::size_t block=0;block<g.spans.size();++block){
        if(!g.reachable[block]||g.preds[block].size()!=2)continue;
        const auto at=g.spans[block].first;
        const auto& load=fn.code[at];
        if(load.op!=NirOp::Load||!load.dest||load.isVolatile||
           excluded.count(load.text))continue;
        const auto kind=operandType(fn,*load.dest);
        const char* cast=castName(kind);
        if(!cast)continue;
        struct Incoming {std::size_t position;Reg value;};
        std::vector<Incoming> incoming;
        bool admissible=true;
        for(const auto pred:g.preds[block]){
            if(!g.reachable[pred]||pred>=block){admissible=false;break;}
            const auto span=g.spans[pred];
            const auto& tail=fn.code[span.second-1];
            std::size_t storePc=span.second-1,copyPc=at;
            if(tail.op==NirOp::Jump&&tail.target==at){
                if(span.second-span.first<2){admissible=false;break;}
                storePc=span.second-2;
                copyPc=span.second-1;
            }else if(span.second!=at){
                admissible=false;break;
            }
            const auto& store=fn.code[storePc];
            if(store.op!=NirOp::Store||store.text!=load.text||
               store.args.size()!=1||store.isVolatile||
               operandType(fn,store.args[0])!=kind){
                admissible=false;break;
            }
            incoming.push_back({copyPc,store.args[0]});
        }
        if(!admissible||incoming.size()!=2||
           incoming[0].value==incoming[1].value)continue;
        // Convert the existing proved scalar-join pattern to explicit
        // Phi form, then use the shared edge-splitting/destruction pass.
        // Keep fn unchanged if validation rejects the transformation.
        NirFunction candidate=fn;
        Reg next=std::max(candidate.nextReg,
            static_cast<Reg>(candidate.registerTypes.size()));
        for(const auto& in:candidate.code)if(in.dest){
            if(*in.dest==std::numeric_limits<Reg>::max())return false;
            next=std::max(next,static_cast<Reg>(*in.dest+1));
        }
        if(next==std::numeric_limits<Reg>::max()||
           *load.dest>=candidate.registerTypes.size())return false;
        const Reg original=*load.dest;
        const Type type=candidate.registerTypes[original];
        for(auto& in:candidate.code)
            for(auto& arg:in.args)if(arg==original)arg=next;
        candidate.code[at].op=NirOp::Nop;
        candidate.code[at].dest.reset();
        candidate.code[at].args.clear();
        candidate.registerTypes.resize(static_cast<std::size_t>(next)+1);
        candidate.registerTypes[next]=type;
        candidate.nextReg=next+1;
        NirPhiNode phi;
        phi.block=static_cast<BlockId>(block);
        phi.dest=next;
        phi.type=type;
        for(std::size_t k=0;k<incoming.size();++k)
            phi.incoming.emplace_back(
                static_cast<BlockId>(g.preds[block][k]),incoming[k].value);
        if(!lowerPhiNodes(candidate,{phi}))continue;
        fn=std::move(candidate);
        return true;
    }
    return false;
}
// Executable loop-carried scalar Phi for a single canonical loop. Entry
// fallthrough initializes the Phi; its only backedge updates the Phi and
// jumps PAST initialization. More complex CFGs stay in named-local memory.
bool lowerSingleLoopPhi(NirFunction& fn){
    const auto n=fn.code.size();
    if(n<7||n>8192)return false;
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    std::size_t back=n;
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Try||in.op==NirOp::Throw||
           in.op==NirOp::InlineAsm)return false;
        if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&
           in.target<pc){
            if(in.op!=NirOp::Jump||back!=n)return false;
            back=pc;
        }
    }
    if(back==n)return false;
    const auto header=fn.code[back].target;
    if(!header||header>=back||back+1>=n)return false;
    const auto& init=fn.code[header-1];
    const auto& load=fn.code[header];
    const auto& update=fn.code[back-1];
    if(init.op!=NirOp::Store||load.op!=NirOp::Load||
       update.op!=NirOp::Store||!load.dest||load.isVolatile||
       init.isVolatile||update.isVolatile||
       init.text.empty()||init.text!=load.text||
       update.text!=load.text||init.args.size()!=1||
       update.args.size()!=1)return false;
    const auto headBlock=g.owner[header];
    if(g.spans[headBlock].first!=header||
       g.preds[headBlock].size()!=2)return false;
    bool preheader=false,backedge=false;
    for(const auto p:g.preds[headBlock]){
        const auto tail=g.spans[p].second-1;
        if(tail==header-1)preheader=true;
        else if(tail==back)backedge=true;
        else return false;
    }
    if(!preheader||!backedge)return false;
    const auto kind=operandType(fn,*load.dest);
    const char* cast=nullptr;
    switch(kind){
        case TypeKind::Int:cast="int";break;
        case TypeKind::I64:cast="i64";break;
        case TypeKind::U64:cast="u64";break;
        case TypeKind::Usize:cast="usize";break;
        case TypeKind::Isize:cast="isize";break;
        case TypeKind::Bool:cast="bool";break;
        default:return false;
    }
    if(operandType(fn,init.args[0])!=kind||
       operandType(fn,update.args[0])!=kind)return false;
    const auto id=g.definitions.find(init.args[0]);
    const auto ud=g.definitions.find(update.args[0]);
    if(id==g.definitions.end()||id->second>=header||
       ud==g.definitions.end()||ud->second>=back)return false;
    std::size_t guards=0,stores=0;
    for(std::size_t pc=header;pc<back;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Store&&in.text==load.text){
            if(pc!=back-1)return false;
            ++stores;
        }
        if(in.op==NirOp::JumpIfFalse){
            if(in.target!=back+1||in.args.size()!=1)return false;
            ++guards;
        }else if(in.op==NirOp::Jump||in.op==NirOp::Return||
                 in.op==NirOp::Call||in.op==NirOp::Intrinsic||
                 in.op==NirOp::StoreMemory||in.op==NirOp::AtomicStore||
                 in.op==NirOp::AtomicExchange||
                 in.op==NirOp::AtomicCompareExchange||
                 in.op==NirOp::AtomicFence)return false;
    }
    if(stores!=1||guards!=1)return false;
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::AddressOf&&in.text==load.text)return false;
        if(pc==back)continue;
        if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&
           in.target>=header&&in.target<=back)return false;
    }
    if(*load.dest>=fn.registerTypes.size())return false;
    Reg next=std::max(fn.nextReg,
        static_cast<Reg>(fn.registerTypes.size()));
    for(const auto& in:fn.code)if(in.dest){
        if(*in.dest==std::numeric_limits<Reg>::max())return false;
        next=std::max(next,static_cast<Reg>(*in.dest+1));
    }
    if(next==std::numeric_limits<Reg>::max())return false;
    const Reg phi=next,previous=*load.dest;
    const Type type=fn.registerTypes[previous];
    NirInstruction entry,step;
    entry.op=step.op=NirOp::Cast;
    entry.dest=step.dest=phi;
    entry.args={init.args[0]};
    step.args={update.args[0]};
    entry.text=step.text=cast;
    entry.type=step.type=type;
    for(auto& in:fn.code)
        for(auto& arg:in.args)if(arg==previous)arg=phi;
    fn.code[header].op=NirOp::Nop;
    fn.code[header].dest.reset();
    fn.code[header].args.clear();
    std::vector<NirInstruction> out;
    out.reserve(n+2);
    std::vector<std::size_t> remap(n+1,0);
    for(std::size_t pc=0;pc<=n;++pc){
        if(pc==header)out.push_back(entry);
        if(pc==back)out.push_back(step);
        remap[pc]=out.size();
        if(pc<n)out.push_back(std::move(fn.code[pc]));
    }
    // backedge is remapped to the old header instruction, skipping the
    // Phi initialization that is located directly BEFORE the header.
    for(auto& in:out)
        if(in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)
            in.target=remap[std::min(in.target,n)];
    fn.registerTypes.resize(static_cast<std::size_t>(phi)+1);
    fn.registerTypes[phi]=type;
    fn.nextReg=phi+1;
    fn.code=std::move(out);
    return true;
}
bool eliminateDeadLocalStores(NirFunction& fn){
    if(fn.code.empty())return false;
    std::unordered_set<std::string> addressTaken;
    std::unordered_set<std::string> volatileNames;
    std::unordered_set<std::string> loadedNames;
    for(const auto& in:fn.code){
        if(in.op==NirOp::Try||in.op==NirOp::InlineAsm)return false;
        if(in.op==NirOp::AddressOf&&!in.text.empty())addressTaken.insert(in.text);
        if((in.op==NirOp::Load||in.op==NirOp::Store)&&in.isVolatile&&!in.text.empty())
            volatileNames.insert(in.text);
        if(in.op==NirOp::Load&&!in.text.empty())loadedNames.insert(in.text);
    }
    bool changed=false;
    for(auto& in:fn.code){
        if(in.op==NirOp::Store&&!in.text.empty()&&!in.isVolatile&&
           !addressTaken.count(in.text)&&!volatileNames.count(in.text)&&
           !loadedNames.count(in.text)){
            in.op=NirOp::Nop;
            in.args.clear();
            in.text.clear();
            changed=true;
        }
    }
    return changed;
}
bool propagatePostSsaIdentityCasts(NirFunction& fn){
    if(fn.code.empty()||fn.nextReg==0||fn.nextReg>500000)return false;
    std::vector<std::uint32_t> defCount(fn.nextReg,0);
    for(const auto& in:fn.code){
        if(in.dest){
            if(*in.dest>=fn.nextReg)return false;
            ++defCount[*in.dest];
        }
        for(Reg a:in.args)if(a>=fn.nextReg)return false;
    }
    const auto sameScalarType=[&](Reg dst,Reg src){
        if(dst>=fn.registerTypes.size()||src>=fn.registerTypes.size())return false;
        const auto dk=fn.registerTypes[dst].kind;
        const auto sk=operandType(fn,src);
        return dk==sk&&dk!=TypeKind::Void&&dk!=TypeKind::Unknown;
    };
    bool changed=false;
    // Global single-def identity Cast propagation
    std::vector<Reg> globalAlias(fn.nextReg);
    for(Reg r=0;r<fn.nextReg;++r)globalAlias[r]=r;
    for(const auto& in:fn.code){
        if(in.op==NirOp::Cast&&in.dest&&in.args.size()==1&&
           *in.dest!=in.args[0]&&sameScalarType(*in.dest,in.args[0])&&
           defCount[*in.dest]==1&&defCount[in.args[0]]==1){
            globalAlias[*in.dest]=in.args[0];
        }
    }
    const auto resolveGlobal=[&](Reg r){
        for(int step=0;step<16&&globalAlias[r]!=r;++step)r=globalAlias[r];
        return r;
    };
    for(auto& in:fn.code){
        for(auto& arg:in.args){
            const Reg root=resolveGlobal(arg);
            if(root!=arg){arg=root;changed=true;}
        }
    }
    // Superblock (single-predecessor trace) identity Cast copy propagation
    const std::size_t n=fn.code.size();
    std::vector<bool> blockStart(n,false);
    blockStart[0]=true;
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Jump){
            if(in.target<n)blockStart[in.target]=true;
            if(pc+1<n)blockStart[pc+1]=true;
        }else if(in.op==NirOp::JumpIfFalse){
            if(in.target<n)blockStart[in.target]=true;
        }else if((in.op==NirOp::Return||in.op==NirOp::Throw)&&pc+1<n){
            blockStart[pc+1]=true;
        }
    }
    std::unordered_map<Reg,Reg> localAlias;
    for(std::size_t pc=0;pc<n;++pc){
        if(blockStart[pc])localAlias.clear();
        auto& in=fn.code[pc];
        for(auto& arg:in.args){
            Reg cur=arg;
            for(int step=0;step<16;++step){
                auto it=localAlias.find(cur);
                if(it==localAlias.end())break;
                cur=it->second;
            }
            if(cur!=arg){arg=cur;changed=true;}
        }
        if(in.op==NirOp::Cast&&in.dest&&in.args.size()==1&&
           *in.dest==in.args[0]&&sameScalarType(*in.dest,in.args[0])){
            in.op=NirOp::Nop;in.dest.reset();in.args.clear();in.text.clear();
            changed=true;
            continue;
        }
        if(in.dest){
            const Reg d=*in.dest;
            localAlias.erase(d);
            for(auto it=localAlias.begin();it!=localAlias.end();){
                if(it->second==d)it=localAlias.erase(it);
                else ++it;
            }
            if(in.op==NirOp::Cast&&in.args.size()==1&&
               sameScalarType(d,in.args[0])&&d!=in.args[0]){
                localAlias[d]=in.args[0];
            }
        }
    }
    // Forward single-def identity Casts (dst = Cast(src)) when all uses occur
    // along acyclic paths from defPc before src can be redefined.
    std::vector<std::vector<std::size_t>> usePcs(fn.nextReg);
    for(std::size_t pc=0;pc<n;++pc){
        for(Reg a:fn.code[pc].args)if(a<fn.nextReg)usePcs[a].push_back(pc);
    }
    const Graph cfg=graphOf(fn);
    if(cfg.reachable.size()==cfg.spans.size()){
        auto blkRedefs=[&](std::size_t blk,Reg s){
            for(std::size_t k=cfg.spans[blk].first;k<cfg.spans[blk].second;++k)
                if(fn.code[k].dest&&*fn.code[k].dest==s)return true;
            return false;
        };
        for(std::size_t pc=0;pc<n;++pc){
            const auto& in=fn.code[pc];
            if(in.op!=NirOp::Cast||!in.dest||in.args.size()!=1)continue;
            const Reg d=*in.dest,s=in.args[0];
            if(d==s||!sameScalarType(d,s)||defCount[d]!=1||usePcs[d].empty())continue;
            if(defCount[s]<=1)continue; // already handled globally
            const std::size_t defBlk=cfg.owner[pc];
            bool redefAfterInDef=false;
            for(std::size_t k=pc+1;k<cfg.spans[defBlk].second;++k){
                if(fn.code[k].dest&&*fn.code[k].dest==s){redefAfterInDef=true;break;}
            }
            if(redefAfterInDef)continue;
            bool allSafe=true;
            for(std::size_t upc:usePcs[d]){
                const std::size_t ublk=cfg.owner[upc];
                if(ublk==defBlk){if(upc<=pc){allSafe=false;break;} continue;}
                if(!cfg.dominates[ublk][defBlk]){allSafe=false;break;}
                for(std::size_t pred:cfg.preds[ublk]){
                    if(!cfg.reachable[pred])continue;
                    if(pred==defBlk)continue;
                    if(cfg.dominates[pred][defBlk]&&!blkRedefs(pred,s)&&
                       cfg.preds[pred].size()==1&&cfg.preds[pred][0]==defBlk)continue;
                    allSafe=false;break;
                }
                if(!allSafe)break;
                for(std::size_t k=cfg.spans[ublk].first;k<upc;++k){
                    if(fn.code[k].dest&&*fn.code[k].dest==s){allSafe=false;break;}
                }
                if(!allSafe)break;
            }
            if(!allSafe)continue;
            for(std::size_t upc:usePcs[d]){
                for(auto& arg:fn.code[upc].args)if(arg==d){arg=s;changed=true;}
            }
        }
    }
    return changed;
}
bool foldLatchCopyDefs(NirFunction& fn){
    if(fn.code.size()<2||fn.nextReg==0||fn.nextReg>500000)return false;
    std::vector<std::uint32_t> defCount(fn.nextReg,0),useCount(fn.nextReg,0);
    std::vector<bool> jumpTargets(fn.code.size(),false);
    for(const auto& in:fn.code){
        if(in.dest){
            if(*in.dest>=fn.nextReg)return false;
            ++defCount[*in.dest];
        }
        for(Reg a:in.args){
            if(a>=fn.nextReg)return false;
            ++useCount[a];
        }
        if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&in.target<fn.code.size())
            jumpTargets[in.target]=true;
    }
    bool changed=false;
    for(std::size_t pc=0;pc+1<fn.code.size();++pc){
        if(jumpTargets[pc+1])continue;
        auto& opIn=fn.code[pc];
        auto& castIn=fn.code[pc+1];
        if(!opIn.dest||opIn.op==NirOp::Nop||opIn.op==NirOp::Jump||
           opIn.op==NirOp::JumpIfFalse||opIn.op==NirOp::Return||
           opIn.op==NirOp::Throw||opIn.op==NirOp::Call)continue;
        if(castIn.op!=NirOp::Cast||!castIn.dest||castIn.args.size()!=1||
           castIn.args[0]!=*opIn.dest)continue;
        const Reg tmp=*opIn.dest;
        const Reg phi=*castIn.dest;
        if(tmp==phi||defCount[tmp]!=1||useCount[tmp]!=1)continue;
        if(tmp>=fn.registerTypes.size()||phi>=fn.registerTypes.size())continue;
        if(fn.registerTypes[tmp].kind!=fn.registerTypes[phi].kind||
           fn.registerTypes[phi].kind==TypeKind::Void||
           fn.registerTypes[phi].kind==TypeKind::Unknown)continue;
        opIn.dest=phi;
        castIn.op=NirOp::Nop;
        castIn.dest.reset();
        castIn.args.clear();
        castIn.text.clear();
        changed=true;
    }
    return changed;
}
// 2x guarded loop unrolling. Every half still executes its original exit
// condition, so zero/odd trip counts, side effects and safety traps retain
// their exact evaluation order. Only single-entry, one-backedge structured
// loops with no internal branches or externally consumed virtual registers
// are eligible. This intentionally does NOT require a guessed trip count.
bool unrollGuardedLoop2x(NirFunction& fn){
    const std::size_t n=fn.code.size();
    if(n<6||n>4096)return false;
    const Graph cfg=graphOf(fn);
    if(!cfg.uniqueDefs||!cfg.validDominance)return false;
    std::vector<std::size_t> candidateBackedges;
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Try||in.op==NirOp::Throw||
           in.op==NirOp::InlineAsm)return false;
        if(in.op==NirOp::Jump&&in.target<pc){
            candidateBackedges.push_back(pc);
        }else if(in.op==NirOp::JumpIfFalse&&in.target<pc)
            return false;
    }
    if(candidateBackedges.empty())return false;
    std::size_t back=n;
    std::size_t header=n;
    std::size_t guard=n;
    std::size_t span=0;
    for(std::size_t candidateBack:candidateBackedges){
        const auto candidateHeader=fn.code[candidateBack].target;
        if(candidateHeader>=candidateBack)continue;
        const auto candidateSpan=candidateBack-candidateHeader;
        if(candidateSpan<3||candidateSpan>32||n+candidateSpan>4096)continue;
        // Verify no other backedges exist inside this loop (innermost check)
        bool innerBackedges=false;
        for(std::size_t b:candidateBackedges){
            if(b!=candidateBack&&b>candidateHeader&&b<candidateBack){
                innerBackedges=true;break;
            }
        }
        if(innerBackedges)continue;
        std::size_t candidateGuard=n;
        bool validControl=true;
        for(std::size_t pc=candidateHeader;pc<candidateBack;++pc){
            const auto& in=fn.code[pc];
            if(in.op==NirOp::JumpIfFalse){
                if(candidateGuard!=n||in.target!=candidateBack+1||in.args.size()!=1){
                    validControl=false;break;
                }
                candidateGuard=pc;
            }else if(in.op==NirOp::Jump||in.op==NirOp::Return||in.op==NirOp::Throw||
                     in.op==NirOp::LoadMemory||in.op==NirOp::StoreMemory){
                validControl=false;break;
            }
        }
        if(!validControl||candidateGuard==n||candidateGuard==candidateBack-1)continue;
        // Check no external jumps enter inside
        bool externalEntry=false;
        for(std::size_t pc=0;pc<n;++pc){
            if(pc>=candidateHeader&&pc<=candidateBack)continue;
            const auto& in=fn.code[pc];
            if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&
               in.target>candidateHeader&&in.target<=candidateBack){
                externalEntry=true;break;
            }
        }
        if(externalEntry)continue;
        back=candidateBack;
        header=candidateHeader;
        guard=candidateGuard;
        span=candidateSpan;
        break;
    }
    if(back==n||header==n||guard==n)return false;
    // An externally targeted instruction within the body must never be
    // entered via a path bypassing the loop's condition.
    for(std::size_t pc=0;pc<n;++pc){
        if(pc>=header&&pc<=back)continue;
        const auto& in=fn.code[pc];
        if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&
           in.target>header&&in.target<=back)return false;
    }
    // Reject virtual values defined by one iteration but consumed after
    // the loop. Otherwise a duplicated destination could change the
    // value visible to the exit on odd/even trip counts.
    std::unordered_map<Reg,Reg> fresh;
    Reg next=std::max(fn.nextReg,
        static_cast<Reg>(fn.registerTypes.size()));
    for(const auto& in:fn.code)if(in.dest){
        if(*in.dest==std::numeric_limits<Reg>::max())return false;
        next=std::max(next,static_cast<Reg>(*in.dest+1));
    }
    for(std::size_t pc=header;pc<back;++pc)
        if(fn.code[pc].dest){
            const Reg reg=*fn.code[pc].dest;
            for(std::size_t user=0;user<n;++user){
                if(user>=header&&user<=back)continue;
                if(std::find(fn.code[user].args.begin(),
                             fn.code[user].args.end(),reg)!=
                   fn.code[user].args.end())return false;
            }
            if(next==std::numeric_limits<Reg>::max())return false;
            fresh.emplace(reg,next++);
        }
    if(fresh.empty())return false;
    const auto oldSize=n;
    std::vector<NirInstruction> out;
    out.reserve(n+span);
    out.insert(out.end(),fn.code.begin(),fn.code.begin()+back);
    for(std::size_t pc=header;pc<back;++pc){
        NirInstruction clone=fn.code[pc];
        if(clone.dest)clone.dest=fresh.at(*clone.dest);
        for(auto& arg:clone.args){
            const auto it=fresh.find(arg);
            if(it!=fresh.end())arg=it->second;
        }
        if(clone.op==NirOp::JumpIfFalse)
            clone.target=back+span+1;
        out.push_back(std::move(clone));
    }
    out.insert(out.end(),fn.code.begin()+back,fn.code.end());
    // The copied condition targets the exit after the shifted backedge.
    // Every *original* jump to the old back/exit is remapped exactly once.
    for(std::size_t pc=0;pc<out.size();++pc){
        if(pc>=back&&pc<back+span)continue;
        auto& in=out[pc];
        if(in.op!=NirOp::Jump&&in.op!=NirOp::JumpIfFalse)continue;
        if(in.target>=back){
            if(in.target>oldSize)return false;
            in.target+=span;
        }
    }
    fn.registerTypes.resize(static_cast<std::size_t>(next));
    for(const auto& [original,copy]:fresh)
        fn.registerTypes[copy]=fn.registerTypes[original];
    fn.nextReg=next;
    fn.code=std::move(out);
    return true;
}
// General CFG-based scalar mem2reg for nonescaping named locals.
//
// analyzeScalarSsa already constructs stable store versions and join/loop
// Phi versions with a fixed-point solver. Turn that version graph into
// executable SSA, then destruct Phis on the exact predecessor edges.
// Unlike the old one-diamond/one-loop patterns, this handles multiple
// eligible variables, nested branches and multiple loop backedges.
//
// Fail closed for uninitialized paths, volatile/address-taken locals,
// incompatible types or unsupported Phi edges. Do not rewrite observable
// memory accesses unless EVERY reachable Load has a valid reaching value.
bool promoteGeneralScalarSsa(NirFunction& fn) {
    if(fn.code.empty()||fn.code.size()>30000)return false;
    // The full dominance/version analysis is unnecessary for the many
    // short single-assignment functions without any scalar local joins.
    // Preflight in linear time and skip the expensive CFG work unless a
    // named local has both a Store and a Load and the function branches.
    std::unordered_set<std::string> stores,loads;
    bool hasControlFlow=false;
    for(const auto& in:fn.code){
        if(in.op==NirOp::Store)stores.insert(in.text);
        else if(in.op==NirOp::Load)loads.insert(in.text);
        else if(in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)
            hasControlFlow=true;
    }
    if(!hasControlFlow)return false;
    bool useful=false;
    for(const auto& name:loads)
        if(stores.count(name)){useful=true;break;}
    if(!useful)return false;
    const Graph cfg=graphOf(fn);
    if(!cfg.uniqueDefs||!cfg.validDominance)return false;
    const auto analysis=analyzeScalarSsa(fn);
    if(!analysis.valid||analysis.variables.empty())return false;
    const std::size_t n=fn.code.size();
    const auto scalarCast=[](TypeKind kind)->const char*{
        switch(kind){
            case TypeKind::Int:return "int";
            case TypeKind::I8:return "i8";
            case TypeKind::I16:return "i16";
            case TypeKind::I32:return "i32";
            case TypeKind::I64:return "i64";
            case TypeKind::U8:return "u8";
            case TypeKind::U16:return "u16";
            case TypeKind::U32:return "u32";
            case TypeKind::U64:return "u64";
            case TypeKind::Usize:return "usize";
            case TypeKind::Isize:return "isize";
            case TypeKind::Bool:return "bool";
            default:return nullptr;
        }
    };
    std::unordered_set<std::string> excluded(fn.params.begin(),fn.params.end());
    for(const auto& in:fn.code){
        if(in.op==NirOp::InlineAsm||in.op==NirOp::Try)return false;
        if(in.op==NirOp::AddressOf)excluded.insert(in.text);
        if((in.op==NirOp::Load||in.op==NirOp::Store)&&in.isVolatile)
            excluded.insert(in.text);
    }
    std::unordered_map<std::size_t, const NirScalarPhi*> phiMap;
    for(const auto& phi : analysis.phis)
        phiMap.emplace(phi.version, &phi);
    std::vector<std::unordered_set<std::size_t>> candidatePhiVersions(analysis.variables.size());
    std::unordered_map<std::string,std::size_t> candidate;
    std::vector<Type> types(analysis.variables.size());
    std::vector<const char*> casts(analysis.variables.size(),nullptr);
    for(std::size_t v=0;v<analysis.variables.size();++v){
        const auto& name=analysis.variables[v];
        if(excluded.count(name))continue;
        bool valid=true,hasLoad=false,hasStore=false,typed=false;
        Type type;
        for(std::size_t pc=0;pc<n&&valid;++pc){
            const auto& in=fn.code[pc];
            if(in.text!=name)continue;
            TypeKind kind=TypeKind::Unknown;
            if(in.op==NirOp::Load){
                if(!in.dest||*in.dest>=fn.registerTypes.size()){
                    valid=false;break;
                }
                kind=fn.registerTypes[*in.dest].kind;
                hasLoad=true;
            }else if(in.op==NirOp::Store){
                if(in.args.size()!=1||
                   in.args[0]>=fn.registerTypes.size()){
                    valid=false;break;
                }
                kind=fn.registerTypes[in.args[0]].kind;
                hasStore=true;
            }else continue;
            if(!scalarCast(kind)){valid=false;break;}
            if(!typed){type.kind=kind;typed=true;}
            else if(type.kind!=kind){valid=false;break;}
        }
        if(!valid||!hasLoad||!hasStore)continue;
        std::unordered_set<std::size_t> livePhis;
        std::vector<std::size_t> worklist;
        for(std::size_t b=0;b<cfg.spans.size()&&valid;++b){
            if(!cfg.reachable[b])continue;
            std::size_t version=analysis.blockEntry[b][v];
            for(std::size_t pc=cfg.spans[b].first;pc<cfg.spans[b].second;++pc){
                const auto& in=fn.code[pc];
                if(in.text!=name)continue;
                if(in.op==NirOp::Load){
                    if(version==0){valid=false;break;}
                    if(version>n){
                        if(livePhis.insert(version).second)
                            worklist.push_back(version);
                    }
                }else if(in.op==NirOp::Store)version=pc+1;
            }
        }
        if(!valid)continue;
        while(!worklist.empty()&&valid){
            const auto cur=worklist.back();
            worklist.pop_back();
            const auto it=phiMap.find(cur);
            if(it==phiMap.end()){valid=false;break;}
            for(const auto& incoming:it->second->incoming){
                if(incoming.second==0){valid=false;break;}
                if(incoming.second>n){
                    if(livePhis.insert(incoming.second).second)
                        worklist.push_back(incoming.second);
                }
            }
        }
        if(!valid)continue;
        candidatePhiVersions[v]=std::move(livePhis);
        candidate.emplace(name,v);
        types[v]=type;
        casts[v]=scalarCast(type.kind);
    }
    if(candidate.empty())return false;
    NirFunction rewritten=fn;
    std::unordered_map<std::size_t,Reg> versions;
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Store&&candidate.count(in.text))
            versions.emplace(pc+1,in.args[0]);
    }
    Reg next=std::max(rewritten.nextReg,
                      static_cast<Reg>(rewritten.registerTypes.size()));
    for(const auto& in:fn.code)
        if(in.dest){
            if(*in.dest==std::numeric_limits<Reg>::max())return false;
            next=std::max(next,static_cast<Reg>(*in.dest+1));
        }
    // Stable Phi destination for every selected (block, local) version.
    for(const auto& phi:analysis.phis){
        if(!candidate.count(phi.variable))continue;
        const auto v=candidate.at(phi.variable);
        if(!candidatePhiVersions[v].count(phi.version))continue;
        if(next==std::numeric_limits<Reg>::max())return false;
        versions.emplace(phi.version,next);
        // registerTypes is indexed by Reg; resize before writing.
        if(rewritten.registerTypes.size()<=next)
            rewritten.registerTypes.resize(static_cast<std::size_t>(next)+1);
        rewritten.registerTypes[next]=types[v];
        ++next;
    }
    std::vector<NirPhiNode> phis;
    for(const auto& phi:analysis.phis){
        const auto it=candidate.find(phi.variable);
        if(it==candidate.end())continue;
        const auto v=it->second;
        if(!candidatePhiVersions[v].count(phi.version))continue;
        NirPhiNode node;
        node.block=phi.block;
        node.dest=versions.at(phi.version);
        node.type=types[v];
        for(const auto& [pred,version]:phi.incoming){
            const auto value=versions.find(version);
            if(value==versions.end())return false;
            node.incoming.emplace_back(pred,value->second);
        }
        phis.push_back(std::move(node));
    }
    for(std::size_t b=0;b<cfg.spans.size();++b){
        if(!cfg.reachable[b])continue;
        // Track the reaching version in O(1) per instruction instead of
        // rescanning the block for every Load in long array/loop kernels.
        auto reaching=analysis.blockEntry[b];
        for(std::size_t pc=cfg.spans[b].first;pc<cfg.spans[b].second;++pc){
            auto& in=rewritten.code[pc];
            const auto found=candidate.find(in.text);
            if(found==candidate.end())continue;
            const auto v=found->second;
            if(in.op==NirOp::Load){
                const auto value=versions.find(reaching[v]);
                if(value==versions.end())return false;
                in.op=NirOp::Cast;
                in.args={value->second};
                in.type=types[v];
                in.text=casts[v];
            }else if(in.op==NirOp::Store){
                reaching[v]=pc+1;
                in.op=NirOp::Nop;
                in.args.clear();
                in.text.clear();
            }
        }
    }
    rewritten.nextReg=next;
    // Empty-Phi regions are still promoted: ordinary copies replace loads.
    // General Phi destruction refuses malformed critical/fallthrough edges
    // without modifying rewritten; keep the original function on failure.
    if(!phis.empty()&&!lowerPhiNodes(rewritten,phis))return false;
    constants(rewritten);
    dce(rewritten);
    fn=std::move(rewritten);
    return true;
}

bool promoteImmutableLocalPointers(NirFunction& fn) {
    std::unordered_map<std::string, std::size_t> storeCounts;
    std::unordered_map<std::string, Reg> singleStoreReg;
    std::unordered_set<std::string> addressTaken;
    std::unordered_set<std::string> invalidCandidate;
    std::unordered_set<std::string> seenLoads;
    bool branched = false;
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& in = fn.code[pc];
        if (in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse ||
            in.op == NirOp::Return || in.op == NirOp::Throw ||
            in.op == NirOp::Try || in.op == NirOp::InlineAsm) {
            branched = true;
        }
        if (in.op == NirOp::AddressOf) {
            addressTaken.insert(in.text);
        } else if (in.op == NirOp::Load) {
            seenLoads.insert(in.text);
            if (in.isVolatile) invalidCandidate.insert(in.text);
        } else if (in.op == NirOp::Store) {
            ++storeCounts[in.text];
            if (branched || in.isVolatile || seenLoads.count(in.text))
                invalidCandidate.insert(in.text);
            if (in.args.size() == 1) {
                const Reg src = in.args[0];
                const auto kind = operandType(fn, src);
                bool isPointerProducing = (kind == TypeKind::Pointer);
                if (!isPointerProducing) {
                    for (std::size_t defPc = 0; defPc < pc; ++defPc) {
                        const auto& defIn = fn.code[defPc];
                        if (defIn.dest && *defIn.dest == src &&
                            (defIn.op == NirOp::StackAlloc ||
                             defIn.op == NirOp::PtrOffset ||
                             defIn.op == NirOp::SliceData ||
                             defIn.op == NirOp::AddressOf)) {
                            isPointerProducing = true;
                            break;
                        }
                    }
                }
                if (isPointerProducing) singleStoreReg[in.text] = src;
                else invalidCandidate.insert(in.text);
            } else {
                invalidCandidate.insert(in.text);
            }
        }
    }
    std::unordered_map<std::string, Reg> candidatePointers;
    for (const auto& [name, count] : storeCounts) {
        if (count == 1 && !addressTaken.count(name) && !invalidCandidate.count(name)) {
            const auto it = singleStoreReg.find(name);
            if (it != singleStoreReg.end()) candidatePointers.emplace(name, it->second);
        }
    }
    if (candidatePointers.empty()) return false;
    std::unordered_map<Reg, Reg> replacements;
    bool changed = false;
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        auto& in = fn.code[pc];
        if (in.op == NirOp::Load && in.dest) {
            const auto it = candidatePointers.find(in.text);
            if (it != candidatePointers.end()) {
                replacements[*in.dest] = it->second;
                in.op = NirOp::Nop;
                in.dest.reset();
                in.args.clear();
                in.text.clear();
                changed = true;
            }
        }
    }
    if (replacements.empty()) return changed;
    const auto resolve = [&](Reg r) {
        while (true) {
            auto it = replacements.find(r);
            if (it == replacements.end() || it->second == r) break;
            r = it->second;
        }
        return r;
    };
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        auto& in = fn.code[pc];
        for (auto& arg : in.args) {
            arg = resolve(arg);
        }
    }
    return changed;
}

bool cleanupPostSsa(NirFunction& fn) {
    if (fn.code.empty()) return false;
    bool changed = false;
    // 1. Optimistic fixed-point constant propagation across multi-def Phi copies.
    enum class Kind { Unknown, Const, Overdefined };
    struct Lattice {
        Kind kind = Kind::Unknown;
        std::int64_t val = 0;
    };
    std::vector<Lattice> lat(fn.nextReg);
    std::vector<bool> isParam(fn.nextReg, false);
    const auto widthPreservingCast = [&](const NirInstruction& in) -> bool {
        if (in.op != NirOp::Cast || in.args.size() != 1 || !in.dest) return false;
        const auto dstKind = in.type.kind;
        const auto srcKind = in.args[0] < fn.registerTypes.size()
            ? fn.registerTypes[in.args[0]].kind : TypeKind::Unknown;
        auto is64 = [](TypeKind k) {
            return k == TypeKind::Int || k == TypeKind::I64 ||
                   k == TypeKind::U64 || k == TypeKind::Usize ||
                   k == TypeKind::Isize;
        };
        return (is64(dstKind) && is64(srcKind)) ||
               (dstKind == srcKind && (dstKind == TypeKind::Bool ||
                dstKind == TypeKind::Pointer));
    };
    auto meet = [&](Reg dst, Kind k, std::int64_t v) -> bool {
        if (dst >= lat.size()) return false;
        auto& cur = lat[dst];
        if (k == Kind::Unknown) return false;
        if (cur.kind == Kind::Overdefined) return false;
        if (k == Kind::Overdefined) {
            cur.kind = Kind::Overdefined;
            return true;
        }
        if (cur.kind == Kind::Unknown) {
            cur.kind = Kind::Const;
            cur.val = v;
            return true;
        }
        if (cur.val != v) {
            cur.kind = Kind::Overdefined;
            return true;
        }
        return false;
    };
    for (int iter = 0; iter < 16; ++iter) {
        bool updated = false;
        for (const auto& in : fn.code) {
            if (!in.dest || *in.dest >= lat.size()) continue;
            const Reg d = *in.dest;
            if (in.op == NirOp::Const) {
                if (auto v = std::get_if<std::int64_t>(&in.literal)) {
                    if (meet(d, Kind::Const, *v)) updated = true;
                } else {
                    if (meet(d, Kind::Overdefined, 0)) updated = true;
                }
            } else if (widthPreservingCast(in)) {
                const Reg s = in.args[0];
                if (s < lat.size()) {
                    if (lat[s].kind != Kind::Unknown) {
                        if (meet(d, lat[s].kind, lat[s].val)) updated = true;
                    }
                } else {
                    if (meet(d, Kind::Overdefined, 0)) updated = true;
                }
            } else {
                if (meet(d, Kind::Overdefined, 0)) updated = true;
            }
        }
        if (!updated) break;
    }
    for (auto& in : fn.code) {
        if (in.dest && *in.dest < lat.size() &&
            lat[*in.dest].kind == Kind::Const &&
            in.op != NirOp::Const) {
            const auto v = lat[*in.dest].val;
            in.op = NirOp::Const;
            in.args.clear();
            in.text.clear();
            in.literal = v;
            changed = true;
        }
    }

    // 2. Deduplicate block-local redundant identity Cast instructions:
    //    if `%d1 = cast T %src` and later `%d2 = cast T %src` in the same
    //    basic block (with `%src` unmodified and `%d2` single-def & local-only),
    //    rewrite uses of `%d2` to `%d1`.
    std::vector<unsigned> defs(fn.nextReg, 0);
    for (const auto& in : fn.code)
        if (in.dest && *in.dest < defs.size()) ++defs[*in.dest];
    std::vector<bool> leader(fn.code.size(), false);
    leader[0] = true;
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& in = fn.code[pc];
        if ((in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse) &&
            in.target < fn.code.size())
            leader[in.target] = true;
        if ((in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse ||
             in.op == NirOp::Return || in.op == NirOp::Throw) &&
            pc + 1 < fn.code.size())
            leader[pc + 1] = true;
    }
    std::vector<std::size_t> blockOf(fn.code.size(), 0);
    std::size_t curBlock = 0;
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        if (pc > 0 && leader[pc]) ++curBlock;
        blockOf[pc] = curBlock;
    }
    std::vector<bool> usedOutsideDefBlock(fn.nextReg, false);
    std::vector<std::size_t> singleDefBlock(fn.nextReg, fn.code.size());
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& in = fn.code[pc];
        if (in.dest && *in.dest < defs.size() && defs[*in.dest] == 1)
            singleDefBlock[*in.dest] = blockOf[pc];
    }
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        for (Reg r : fn.code[pc].args) {
            if (r < defs.size() &&
                (defs[r] != 1 || singleDefBlock[r] != blockOf[pc]))
                usedOutsideDefBlock[r] = true;
        }
    }
    std::unordered_map<Reg, std::pair<Reg, TypeKind>> activeCopy;
    std::unordered_map<Reg, Reg> rewrite;
    for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
        if (leader[pc]) activeCopy.clear();
        auto& in = fn.code[pc];
        for (Reg& arg : in.args) {
            auto it = rewrite.find(arg);
            if (it != rewrite.end()) {
                arg = it->second;
                changed = true;
            }
        }
        if (in.dest) {
            const Reg d = *in.dest;
            for (auto it = activeCopy.begin(); it != activeCopy.end();) {
                if (it->first == d || it->second.first == d)
                    it = activeCopy.erase(it);
                else
                    ++it;
            }
        }
        if (widthPreservingCast(in) && in.dest &&
            *in.dest < defs.size() && defs[*in.dest] == 1) {
            const Reg src = in.args[0];
            const TypeKind dstKind = in.type.kind;
            auto prev = activeCopy.find(src);
            if (prev != activeCopy.end() && prev->second.second == dstKind &&
                !usedOutsideDefBlock[*in.dest]) {
                rewrite[*in.dest] = prev->second.first;
                in.op = NirOp::Nop;
                in.dest.reset();
                in.args.clear();
                in.text.clear();
                changed = true;
            } else {
                activeCopy[src] = std::make_pair(*in.dest, dstKind);
            }
        }
    }
    return changed;
}

void pipeline(NirFunction& fn, OptimizationLevel level) {
    if (level == OptimizationLevel::O0) return;
    // Eliminate duplicate expressions before conventional DCE discards their
    // first (temporarily unused) producer. Pass order is observable here.
    if(level==OptimizationLevel::O2||level==OptimizationLevel::O3||
       level==OptimizationLevel::Oz){
        promoteImmutableLocalPointers(fn);
        promoteLocalLoads(fn);
        // Keep the canonical typed Load only when whole-memory versions
        // agree across all control-flow paths.
        eliminateRepeatedStackLoads(fn);
        localGvn(fn);
    }
    const int rounds = level == OptimizationLevel::O3 ? 3 :
                       level == OptimizationLevel::O2 ? 2 : 1;
    for (int r = 0; r < rounds; ++r) {
        const bool a = constants(fn);
        const bool b = dce(fn);
        if (!a && !b) break;
    }
    // Gate new branch simplification at O2+. O1 retains legacy behavior.
    if (level == OptimizationLevel::O2 || level == OptimizationLevel::O3 ||
        level == OptimizationLevel::Oz) {
        for (int iteration = 0; iteration < 3; ++iteration) {
            const bool a = sparseConstants(fn);
            const bool b = foldBranches(fn);
            const bool c = unreachable(fn);
            const bool d = threadJumps(fn);
            const bool e = globalGvn(fn) || localGvn(fn);
            const bool f = eliminateRepeatedStackLoads(fn);
            const bool g = integerStrengthReduction(fn);
            const bool h = constants(fn);
            const bool i = dce(fn);
            if (!a && !b && !c && !d && !e && !f && !g && !h && !i) break;
        }
    }
    // Bounds proofs depend on final CFG shape. Running two dominance
    // computations inside each SCCP/DCE round multiplied compile-time cost
    // without exposing any new facts, since these passes only remove checks.
    if(level==OptimizationLevel::O2||level==OptimizationLevel::O3||
       level==OptimizationLevel::Oz){
        if(std::any_of(fn.code.begin(),fn.code.end(),
            [](const NirInstruction& in){return in.op==NirOp::CheckBounds;})){
            // Neither proof alters CFG edges or register definitions. Reuse
            // one dominance matrix instead of building it twice.
            const Graph g=graphOf(fn);
            if(g.uniqueDefs&&g.validDominance){
                const bool a=eliminateDominatedChecks(fn,g);
                const bool b=eliminateGuardedBounds(fn,g);
                if(a||b)dce(fn);
            }
        }
    }
    if(level==OptimizationLevel::O3) scheduleLocalConstants(fn);
    if(level==OptimizationLevel::O3) {
        // Repeatedly hoist nontrapping, invariant integer arithmetic and
        // literals from structured loops. Each move removes one candidate
        // from the loop; cap iterations to bound compile-time overhead.
        const auto cap=std::min<std::size_t>(64,fn.code.size());
        for(std::size_t k=0;k<cap&&hoistLoopLiteral(fn);++k)
            dce(fn);
    }
    if (level == OptimizationLevel::Oz) dce(fn);
    // Transform at most one structured loop per function, after all
    // dominance-dependent optimizations and before lowering branch Phis.
    if(level==OptimizationLevel::O3)unrollGuardedLoop2x(fn);
    // Emit branch-edge scalar Phi copies only after dominance-sensitive SSA
    // optimizer passes have finished. Any later unique-def analysis must
    // first rebuild actual SSA from these lowered edge definitions.
    if(level==OptimizationLevel::O2||level==OptimizationLevel::O3||
       level==OptimizationLevel::Oz){
        // Both transforms lower Phi values into edge copies; run LAST.
        // General mem2reg is enabled at the fully optimizing O3 level.
        // O2/Oz retain the previously qualified narrow Phi transforms.
        // Both paths use the same safety-checked predecessor-edge lowering.
        bool promoted = false;
        if(level==OptimizationLevel::O3)
            promoted = promoteGeneralScalarSsa(fn);
        if(!promoted){
            if(!lowerSingleLoopPhi(fn))lowerStraightDiamondPhi(fn);
        }else{
            for(int pass=0;pass<3;++pass){
                const bool s=eliminateDeadLocalStores(fn);
                const bool a=cleanupPostSsa(fn);
                const bool c2=propagatePostSsaIdentityCasts(fn);
                const bool b=constants(fn);
                const bool c=globalGvn(fn);
                const bool d=integerStrengthReduction(fn);
                const bool e=threadJumps(fn);
                const bool f=foldBranches(fn);
                const bool g=unreachable(fn);
                const bool h=dce(fn);
                if(!s&&!a&&!c2&&!b&&!c&&!d&&!e&&!f&&!g&&!h)break;
            }
            if(foldLatchCopyDefs(fn))dce(fn);
        }
    }
}
}
// General edge-based destruction of EXPLICIT typed scalar Phi nodes.
//
// Critical edges are split into their own blocks. Taken conditional edges
// jump directly to a new block; fall-through edges are redirected through a
// newly inserted Jump immediately after their predecessor's terminator.
// Every edge first saves ALL incoming sources into fresh typed temporaries,
// and only then writes Phi destinations, resolving parallel-copy cycles.
// The same algorithm supports join diamonds and loop-carried values without
// guessing their predecessors from instruction order.
bool lowerPhiNodes(NirFunction& fn,const std::vector<NirPhiNode>& phis){
    if(phis.empty())return true;
    if(fn.code.empty()||fn.code.size()>100000)return false;
    const Graph g=graphOf(fn);
    if(!g.uniqueDefs||!g.validDominance)return false;
    const std::size_t n=fn.code.size();
    const auto ending=fn.code.back().op;
    if(ending!=NirOp::Return&&ending!=NirOp::Throw&&ending!=NirOp::Jump)
        return false; // never fall through into appended edge stubs
    for(const auto& in:fn.code)
        if((in.op==NirOp::Jump||in.op==NirOp::JumpIfFalse)&&
           in.target>=n)return false;
    const auto castName=[](TypeKind kind)->const char*{
        switch(kind){
            case TypeKind::Int:return "int";
            case TypeKind::I8:return "i8";
            case TypeKind::I16:return "i16";
            case TypeKind::I32:return "i32";
            case TypeKind::I64:return "i64";
            case TypeKind::U8:return "u8";
            case TypeKind::U16:return "u16";
            case TypeKind::U32:return "u32";
            case TypeKind::U64:return "u64";
            case TypeKind::Usize:return "usize";
            case TypeKind::Isize:return "isize";
            case TypeKind::Bool:return "bool";
            default:return nullptr;
        }
    };
    struct Copy {Reg dest,source;Type type;std::string cast;};
    struct Edge {
        std::size_t pred=0,succ=0,tail=0;
        bool fallthrough=false;
        std::vector<Copy> copies;
        std::size_t stub=0;
    };
    using Key=std::pair<std::size_t,std::size_t>;
    std::map<Key,Edge> edges;
    std::unordered_set<Reg> destinations;
    const std::size_t blocks=g.spans.size();
    for(const auto& phi:phis){
        if(phi.block==0||phi.block>=blocks||
           !g.reachable[phi.block]||!castName(phi.type.kind)||
           phi.dest>=fn.registerTypes.size()||
           fn.registerTypes[phi.dest].kind!=phi.type.kind||
           g.definitions.count(phi.dest)||
           !destinations.insert(phi.dest).second)return false;
        const auto& preds=g.preds[phi.block];
        std::size_t reachablePreds=0;
        for(const auto p:preds)if(g.reachable[p])++reachablePreds;
        if(reachablePreds==0||phi.incoming.size()!=reachablePreds)return false;
        std::unordered_set<std::size_t> seen;
        for(const auto& [predecessor,value]:phi.incoming){
            if(predecessor>=blocks||!g.reachable[predecessor]||
               std::find(preds.begin(),preds.end(),predecessor)==preds.end()||
               !seen.insert(predecessor).second||
               value>=fn.registerTypes.size()||
               fn.registerTypes[value].kind!=phi.type.kind)return false;
            const Key key{predecessor,phi.block};
            auto& edge=edges[key];
            if(edge.copies.empty()){
                edge.pred=predecessor;
                edge.succ=phi.block;
                edge.tail=g.spans[predecessor].second-1;
                const auto& terminator=fn.code[edge.tail];
                const auto start=g.spans[phi.block].first;
                const auto after=g.spans[predecessor].second;
                const bool taken=(terminator.op==NirOp::Jump||
                                  terminator.op==NirOp::JumpIfFalse)&&
                                 terminator.target==start;
                const bool fall=(terminator.op==NirOp::JumpIfFalse||
                                 (terminator.op!=NirOp::Return&&
                                  terminator.op!=NirOp::Throw&&
                                  terminator.op!=NirOp::Jump))&&
                                after==start;
                if(taken==fall)return false; // missing or ambiguous edge
                edge.fallthrough=fall;
            }
            edge.copies.push_back({phi.dest,value,phi.type,
                                   castName(phi.type.kind)});
        }
    }
    // Each join's incoming edge receives all Phis for that join. In
    // particular partial copies from different Phi groups are forbidden.
    std::unordered_map<std::size_t,std::size_t> perBlock;
    for(const auto& phi:phis)++perBlock[phi.block];
    for(const auto& [key,edge]:edges)
        if(edge.copies.size()!=perBlock.at(edge.succ))return false;
    NirFunction result=fn;
    Reg next=std::max(fn.nextReg,
        static_cast<Reg>(fn.registerTypes.size()));
    for(const auto& in:fn.code)if(in.dest){
        if(*in.dest==std::numeric_limits<Reg>::max())return false;
        next=std::max(next,static_cast<Reg>(*in.dest+1));
    }
    std::unordered_map<std::size_t,Key> fallthroughEdges;
    std::unordered_map<std::size_t,Key> jumpEdges;
    for(const auto& [key,edge]:edges){
        if(edge.fallthrough){
            if(!fallthroughEdges.emplace(edge.tail,key).second)return false;
        }else if(fn.code[edge.tail].op==NirOp::Jump){
            if(!jumpEdges.emplace(edge.tail,key).second)return false;
        }
    }
    auto emitEdgeCopies=[&](const Edge& edge, std::vector<NirInstruction>& out)->bool{
        std::unordered_set<Reg> edgeDests;
        for(const auto& copy:edge.copies)edgeDests.insert(copy.dest);
        bool edgeNeedsStaging=false;
        for(const auto& copy:edge.copies){
            if(copy.source!=copy.dest && edgeDests.count(copy.source)){
                edgeNeedsStaging=true;
                break;
            }
        }
        std::vector<Reg> staged;
        if(edgeNeedsStaging){
            for(const auto& copy:edge.copies){
                if(copy.source==copy.dest){
                    staged.push_back(copy.source);
                    continue;
                }
                if(next==std::numeric_limits<Reg>::max())return false;
                const Reg temporary=next++;
                result.registerTypes.resize(static_cast<std::size_t>(next));
                result.registerTypes[temporary]=copy.type;
                NirInstruction save;
                save.op=NirOp::Cast;save.dest=temporary;
                save.args={copy.source};save.type=copy.type;
                save.text=copy.cast;
                out.push_back(std::move(save));
                staged.push_back(temporary);
            }
        }
        for(std::size_t i=0;i<edge.copies.size();++i){
            const auto& copy=edge.copies[i];
            if(copy.source==copy.dest)continue;
            const Reg source=edgeNeedsStaging?staged[i]:copy.source;
            if(source==copy.dest)continue;
            NirInstruction assign;
            assign.op=NirOp::Cast;
            assign.dest=copy.dest;
            assign.args={source};
            assign.type=copy.type;
            assign.text=copy.cast;
            out.push_back(std::move(assign));
        }
        return true;
    };
    std::vector<NirInstruction> rebuilt;
    rebuilt.reserve(n+edges.size()*8);
    std::vector<std::size_t> remap(n+1,0);
    std::unordered_map<std::size_t,std::size_t> jumpInstructionPos;
    std::vector<std::pair<std::size_t,std::size_t>> insertedFallthroughJumps;
    for(std::size_t pc=0;pc<n;++pc){
        const auto itJump=jumpEdges.find(pc);
        if(itJump!=jumpEdges.end()){
            remap[pc]=rebuilt.size();
            if(!emitEdgeCopies(edges.at(itJump->second),rebuilt))return false;
            jumpInstructionPos[pc]=rebuilt.size();
            rebuilt.push_back(fn.code[pc]);
        }else{
            remap[pc]=rebuilt.size();
            rebuilt.push_back(fn.code[pc]);
            const auto itFall=fallthroughEdges.find(pc);
            if(itFall!=fallthroughEdges.end()){
                const auto& edge=edges.at(itFall->second);
                if(!emitEdgeCopies(edge,rebuilt))return false;
                insertedFallthroughJumps.push_back({rebuilt.size(),edge.succ});
                NirInstruction jump;jump.op=NirOp::Jump;
                rebuilt.push_back(std::move(jump));
            }
        }
    }
    remap[n]=rebuilt.size();
    for(auto& [key,edge]:edges){
        if(edge.fallthrough||fn.code[edge.tail].op==NirOp::Jump)continue;
        edge.stub=rebuilt.size();
        if(!emitEdgeCopies(edge,rebuilt))return false;
        NirInstruction branch;
        branch.op=NirOp::Jump;
        branch.target=remap[g.spans[edge.succ].first];
        rebuilt.push_back(std::move(branch));
    }
    for(std::size_t pc=0;pc<n;++pc){
        const auto itPos=jumpInstructionPos.find(pc);
        const std::size_t targetPos=itPos!=jumpInstructionPos.end()?itPos->second:remap[pc];
        auto& in=rebuilt[targetPos];
        if(in.op!=NirOp::Jump&&in.op!=NirOp::JumpIfFalse)continue;
        const auto original=in.target;
        const auto key=Key{g.owner[pc],g.owner[original]};
        const auto it=edges.find(key);
        if(it!=edges.end()&&it->second.stub!=0)
            in.target=it->second.stub;
        else in.target=remap[original];
    }
    for(const auto& [pos,succ]:insertedFallthroughJumps){
        rebuilt[pos].target=remap[g.spans[succ].first];
    }
    result.nextReg=next;
    result.code=std::move(rebuilt);
    fn=std::move(result);
    return true;
}
NirScalarSsa analyzeScalarSsa(const NirFunction& fn){
    NirScalarSsa result;
    const Graph g=graphOf(fn);
    const std::size_t n=fn.code.size(),blocks=g.spans.size();
    if(!g.uniqueDefs||!g.validDominance)return result;
    // No modelled exceptional edge exists for Try. Address-taken locals
    // can be changed by aliasing writes that Store versions do not see.
    std::unordered_set<std::string> excluded;
    std::set<std::string> names;
    for(const auto& in:fn.code){
        if(in.op==NirOp::Try||in.op==NirOp::InlineAsm)return result;
        if(in.op==NirOp::AddressOf)
            excluded.insert(in.text);
        if((in.op==NirOp::Load||in.op==NirOp::Store)&&in.isVolatile)
            excluded.insert(in.text);
        if((in.op==NirOp::Load||in.op==NirOp::Store)&&
           !in.text.empty())names.insert(in.text);
    }
    for(const auto& name:excluded)names.erase(name);
    if(names.size()>512||n>1000000)return result;
    result.variables.assign(names.begin(),names.end());
    const std::size_t count=result.variables.size();
    result.blockEntry.assign(blocks,std::vector<std::size_t>(count,0));
    result.blockExit.assign(blocks,std::vector<std::size_t>(count,0));
    if(!count){result.valid=true;return result;}
    std::unordered_map<std::string,std::size_t> nameIndex;
    for(std::size_t i=0;i<count;++i)nameIndex.emplace(result.variables[i],i);
    const auto phiVersion=[&](std::size_t block,std::size_t v){
        return n+1+block*count+v;
    };
    // Every named local is a distinct conservative scalar partition.
    // A Store creates a stable version; equal predecessor versions pass
    // through a join, and unequal versions construct a stable Phi.
    bool changed=true;
    std::size_t iteration=0;
    const std::size_t limit=std::max<std::size_t>(8,blocks*8+8);
    while(changed&&iteration++<limit){
        changed=false;
        for(std::size_t b=0;b<blocks;++b){
            if(!g.reachable[b])continue;
            std::vector<std::size_t> in(count,0);
            if(b!=0){
                bool first=true;
                for(const auto pred:g.preds[b]){
                    if(!g.reachable[pred])continue;
                    if(first){in=result.blockExit[pred];first=false;}
                    else for(std::size_t v=0;v<count;++v)
                        if(in[v]!=result.blockExit[pred][v])
                            in[v]=phiVersion(b,v);
                }
            }
            auto out=in;
            for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc){
                const auto& ins=fn.code[pc];
                if(ins.op!=NirOp::Store)continue;
                const auto it=nameIndex.find(ins.text);
                if(it!=nameIndex.end())out[it->second]=pc+1;
            }
            if(in!=result.blockEntry[b]||out!=result.blockExit[b]){
                result.blockEntry[b]=std::move(in);
                result.blockExit[b]=std::move(out);
                changed=true;
            }
        }
    }
    if(changed)return result; // fail closed on nonconvergent cyclic CFG
    for(std::size_t b=1;b<blocks;++b){
        if(!g.reachable[b])continue;
        for(std::size_t v=0;v<count;++v){
            if(result.blockEntry[b][v]!=phiVersion(b,v))continue;
            NirScalarPhi phi;
            phi.block=static_cast<BlockId>(b);
            phi.variable=result.variables[v];
            phi.version=phiVersion(b,v);
            for(const auto pred:g.preds[b])
                if(g.reachable[pred])
                    phi.incoming.emplace_back(
                        static_cast<BlockId>(pred),result.blockExit[pred][v]);
            result.phis.push_back(std::move(phi));
        }
    }
    result.valid=true;
    return result;
}
NirMemorySsa analyzeMemorySsa(const NirFunction& fn){
    NirMemorySsa result;
    const Graph g=graphOf(fn);
    const std::size_t n=fn.code.size(),count=g.spans.size();
    result.beforeInstruction.assign(n,0);
    result.afterInstruction.assign(n,0);
    result.blockEntry.assign(count,0);
    result.blockExit.assign(count,0);
    if(!g.uniqueDefs||!g.validDominance)return result;
    // The current CFG has no exceptional-successor edges for Try. Do not
    // offer memory proofs when it could skip an unmodelled write.
    if(std::any_of(fn.code.begin(),fn.code.end(),
        [](const NirInstruction& in){return in.op==NirOp::Try;}))
        return result;
    const auto phiVersion=[&](std::size_t b){return n+1+b;};
    const auto entryFor=[&](std::size_t b){
        if(b==0)return std::size_t{0};
        bool first=true;
        std::size_t incoming=0;
        for(const auto pred:g.preds[b]){
            if(!g.reachable[pred])continue;
            if(first){incoming=result.blockExit[pred];first=false;}
            else if(incoming!=result.blockExit[pred])return phiVersion(b);
        }
        return first?std::size_t{0}:incoming;
    };
    // Versions are stable instruction IDs, not iteration counters. The
    // fixed point converges across backedges without manufacturing a new
    // version on every trip through a loop.
    bool changed=true;
    while(changed){
        changed=false;
        for(std::size_t b=0;b<count;++b){
            if(!g.reachable[b])continue;
            const auto entering=entryFor(b);
            std::size_t leaving=entering;
            for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc)
                if(memoryClobber(fn.code[pc]))leaving=pc+1;
            if(entering!=result.blockEntry[b]||
               leaving!=result.blockExit[b]){
                result.blockEntry[b]=entering;
                result.blockExit[b]=leaving;
                changed=true;
            }
        }
    }
    for(std::size_t b=0;b<count;++b){
        if(!g.reachable[b])continue;
        if(b!=0&&result.blockEntry[b]==phiVersion(b)){
            NirMemoryPhi phi;
            phi.block=static_cast<BlockId>(b);
            phi.version=phiVersion(b);
            for(const auto pred:g.preds[b])if(g.reachable[pred])
                phi.incoming.push_back({
                    static_cast<BlockId>(pred),result.blockExit[pred]});
            result.phis.push_back(std::move(phi));
        }
        auto version=result.blockEntry[b];
        for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc){
            result.beforeInstruction[pc]=version;
            if(memoryClobber(fn.code[pc]))version=pc+1;
            result.afterInstruction[pc]=version;
        }
    }
    result.valid=true;
    return result;
}
// Memory-SSA-gated common subexpression elimination for identical nonvolatile
// loads of the SAME pointer register from a NONESCAPING stack allocation.
// Same-version dominance guarantees that no intervening write, alias-unknown
// call, atomic/fence or divergent memory-Phi has invalidated the first load.
NirMemorySsa analyzeMemorySsaForPointer(const NirFunction& fn,Reg pointer){
    NirMemorySsa result;
    const Graph g=graphOf(fn);
    const std::size_t n=fn.code.size(),blocks=g.spans.size();
    result.beforeInstruction.assign(n,0);
    result.afterInstruction.assign(n,0);
    result.blockEntry.assign(blocks,0);
    result.blockExit.assign(blocks,0);
    if(!g.uniqueDefs||!g.validDominance)return result;
    if(std::any_of(fn.code.begin(),fn.code.end(),
       [](const NirInstruction& in){
           return in.op==NirOp::Try||in.op==NirOp::InlineAsm;
       }))return result;
    const NirAliasAnalysis alias(fn);
    if(alias.escapes(pointer))return result;
    const auto invalidates=[&](const NirInstruction& in){
        // Volatile writes are ordering barriers even if a separate address
        // partition is provably disjoint from this stack allocation.
        if(in.isVolatile)return true;
        if(in.op==NirOp::StoreMemory){
            if(in.args.empty())return true;
            // NoAlias is strong only for two distinct, nonescaping stack
            // allocation roots and on an acyclic graph. Otherwise retain
            // the conservative generic write barrier.
            return alias.query(pointer,in.args[0])!=AliasRelation::NoAlias;
        }
        return memoryClobber(in);
    };
    const auto phiVersion=[&](std::size_t b){return n+1+b;};
    const auto entryFor=[&](std::size_t b){
        if(b==0)return std::size_t{0};
        bool first=true;
        std::size_t version=0;
        for(const auto pred:g.preds[b]){
            if(!g.reachable[pred])continue;
            if(first){version=result.blockExit[pred];first=false;}
            else if(version!=result.blockExit[pred])
                return phiVersion(b);
        }
        return first?std::size_t{0}:version;
    };
    bool changed=true;
    std::size_t iterations=0;
    while(changed&&iterations++<blocks*8+8){
        changed=false;
        for(std::size_t b=0;b<blocks;++b){
            if(!g.reachable[b])continue;
            const auto incoming=entryFor(b);
            auto outgoing=incoming;
            for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc)
                if(invalidates(fn.code[pc]))outgoing=pc+1;
            if(incoming!=result.blockEntry[b]||
               outgoing!=result.blockExit[b]){
                result.blockEntry[b]=incoming;
                result.blockExit[b]=outgoing;
                changed=true;
            }
        }
    }
    if(changed)return result;
    for(std::size_t b=0;b<blocks;++b){
        if(!g.reachable[b])continue;
        if(b!=0&&result.blockEntry[b]==phiVersion(b)){
            NirMemoryPhi phi;
            phi.block=static_cast<BlockId>(b);
            phi.version=phiVersion(b);
            for(const auto pred:g.preds[b])
                if(g.reachable[pred])
                    phi.incoming.push_back({
                        static_cast<BlockId>(pred),result.blockExit[pred]});
            result.phis.push_back(std::move(phi));
        }
        auto current=result.blockEntry[b];
        for(std::size_t pc=g.spans[b].first;pc<g.spans[b].second;++pc){
            result.beforeInstruction[pc]=current;
            if(invalidates(fn.code[pc]))current=pc+1;
            result.afterInstruction[pc]=current;
        }
    }
    result.valid=true;
    return result;
}
NirAliasAnalysis::NirAliasAnalysis(const NirFunction& fn) {
    const auto cfg=graphOf(fn);
    if(!cfg.uniqueDefs||!cfg.validDominance)return;
    ssaValid_=true;
    for(std::size_t b=0;b<cfg.edges.size();++b)
        for(auto to:cfg.edges[b])if(to<=b)hasBackedge_=true;
    for(const auto& i:fn.code)
        if(i.op==NirOp::StackAlloc&&i.dest)roots_[*i.dest]=*i.dest;
    // Propagate roots through pointer-producing NIR once per edge instead
    // of rescanning the entire function to a fixed point. The old repeated
    // full scan could approach O(N^2) when definitions are visited in an
    // inconvenient order. This worklist is monotone and stops on cycles.
    std::unordered_map<Reg,std::vector<Reg>> derived;
    for(const auto& in:fn.code){
        if(!in.dest||in.args.empty())continue;
        if(in.op==NirOp::PtrOffset||in.op==NirOp::MakeSlice||
           in.op==NirOp::SliceData)
            derived[in.args[0]].push_back(*in.dest);
    }
    std::vector<Reg> pending;
    pending.reserve(roots_.size());
    for(const auto& root:roots_)pending.push_back(root.first);
    for(std::size_t offset=0;offset<pending.size();++offset){
        const auto source=pending[offset];
        const auto edge=derived.find(source);
        if(edge==derived.end())continue;
        for(const auto dest:edge->second){
            if(roots_.emplace(dest,roots_.at(source)).second)
                pending.push_back(dest);
        }
    }
    for(const auto& i:fn.code) {
        for(std::size_t p=0;p<i.args.size();++p){
            const auto it=roots_.find(i.args[p]);
            if(it==roots_.end())continue;
            if(p==0&&(i.op==NirOp::LoadMemory||i.op==NirOp::CheckNonNull||
                i.op==NirOp::StoreMemory||i.op==NirOp::PtrOffset||
                i.op==NirOp::MakeSlice||i.op==NirOp::SliceData))continue;
            escapingRoots_.insert(it->second);
        }
    }
}
bool NirAliasAnalysis::escapes(Reg pointer) const {
    const auto it=roots_.find(pointer);
    return it==roots_.end() || escapingRoots_.count(it->second)>0;
}
AliasRelation NirAliasAnalysis::query(Reg a, Reg b) const {
    if(a==b)return ssaValid_ ? AliasRelation::MustAlias : AliasRelation::MayAlias;
    const auto left=roots_.find(a),right=roots_.find(b);
    if(left==roots_.end()||right==roots_.end()||hasBackedge_)
        return AliasRelation::MayAlias;
    if(left->second!=right->second && !escapingRoots_.count(left->second) &&
       !escapingRoots_.count(right->second))return AliasRelation::NoAlias;
    return AliasRelation::MayAlias;
}
// Read-only optimizer readiness evidence: candidate counts never claim a pass
// actually vectorized, removed an allocation or changed a target schedule.
OptimizationCapabilities inspectOptimizations(const NirFunction& fn) {
    const Graph g=graphOf(fn); OptimizationCapabilities out;
    out.uniqueVirtualRegisterDefinitions=g.uniqueDefs;
    out.allDefinitionsDominateUses=g.validDominance&&g.uniqueDefs;
    out.basicBlocks=g.spans.size();
    for(std::size_t b=0;b<g.edges.size();++b)
        for(std::size_t succ:g.edges[b])if(succ<=b&&g.dominates[b][succ])
            ++out.naturalBackedges;
    std::unordered_set<Reg> pointerRoots;
    for(const auto& i:fn.code)
        if(i.op==NirOp::StackAlloc&&i.dest)
            pointerRoots.insert(*i.dest);
    // Mark escaped stack roots in one pass over instruction arguments.
    // Previously each StackAlloc rescanned the entire function, turning
    // resource-intensive compiler workloads into quadratic analysis.
    // Preserve the exact same conservative escape/use-site conditions.
    std::unordered_set<Reg> escaping;
    for(const auto& in:fn.code)
        for(std::size_t index=0;index<in.args.size();++index){
            const Reg used=in.args[index];
            if(!pointerRoots.count(used))continue;
            if(index==0&&(in.op==NirOp::LoadMemory||
                           in.op==NirOp::CheckNonNull||
                           in.op==NirOp::StoreMemory))continue;
            escaping.insert(used);
        }
    out.nonEscapingStackAllocations=pointerRoots.size()-escaping.size();
    // Count literal candidates inside lexical backedge spans with a
    // difference array. The previous nested scan visited every instruction
    // for every literal and every backedge (quadratic on large generated NIR).
    // This is read-only reporting, not proof of legal loop-invariant motion.
    const auto n=fn.code.size();
    std::vector<std::int64_t> coverage(n+1,0);
    for(std::size_t pc=0;pc<n;++pc){
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Jump&&in.target<pc){
            ++coverage[in.target];
            --coverage[pc];
        }
    }
    std::int64_t inside=0;
    for(std::size_t pc=0;pc<n;++pc){
        inside+=coverage[pc];
        const auto& in=fn.code[pc];
        if(in.op==NirOp::Binary && safeIntResult(in) &&
           (in.text=="+"||in.text=="*"))
            ++out.candidateVectorOperations;
        if(in.op==NirOp::Const&&in.dest&&inside>0)
            out.candidateLoopConstants+=static_cast<std::size_t>(inside);
    }
    return out;
}
// Safe inliner for zero-argument constant functions and small, pure,
// single-block leaf functions. Never inlines potentially throwing, trapping
// or effectful operations.
void PassManager::optimize(NirProgram& p) const {
    if(level_==OptimizationLevel::O0)return;
    if (level_ == OptimizationLevel::O2 || level_ == OptimizationLevel::O3 ||
        level_ == OptimizationLevel::Oz) {
        std::unordered_map<std::string, NirValue> candidates;
        std::unordered_set<std::string> ambiguous;
        std::unordered_map<std::string, std::size_t> nameCounts;
        for (const auto& fn : p.functions) {
            if (!fn.name.empty()) ++nameCounts[fn.name];
        }
        for (const auto& [name, count] : nameCounts) {
            if (count > 1) ambiguous.insert(name);
        }
        for (const auto& fn : p.functions) {
            if (fn.name.empty() || fn.isExtern || !fn.params.empty() ||
                !fn.paramTypes.empty() || fn.code.size() != 2 ||
                ambiguous.count(fn.name)) continue;
            const auto& a = fn.code[0];
            const auto& b = fn.code[1];
            if (a.op != NirOp::Const || !a.dest ||
                std::holds_alternative<std::monostate>(a.literal) ||
                b.op != NirOp::Return || b.args.size() != 1 ||
                b.args.front() != *a.dest) continue;
            candidates.emplace(fn.name, a.literal);
        }
        std::unordered_map<std::string, const NirFunction*> leafCandidates;
        for (const auto& fn : p.functions) {
            if (fn.name.empty() || fn.isExtern || !fn.genericParams.empty() ||
                !fn.partitions.empty() || fn.params.size() > 6 ||
                fn.code.size() < 2 || fn.code.size() > 16 ||
                candidates.count(fn.name) || ambiguous.count(fn.name))
                continue;
            std::unordered_set<std::string> knownVars(
                fn.params.begin(), fn.params.end());
            if (knownVars.size() != fn.params.size()) continue;
            std::unordered_set<Reg> definedRegs;
            bool eligible = true;
            bool sawReturn = false;
            for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
                const auto& in = fn.code[pc];
                if (sawReturn) {
                    if (in.op != NirOp::Nop &&
                        !(in.op == NirOp::Return && in.args.empty())) {
                        eligible = false;
                        break;
                    }
                    continue;
                }
                if (in.isVolatile) { eligible = false; break; }
                for (Reg arg : in.args) {
                    if (!definedRegs.count(arg)) {
                        eligible = false;
                        break;
                    }
                }
                if (!eligible) break;
                if (in.dest) {
                    if (!definedRegs.insert(*in.dest).second) {
                        eligible = false;
                        break;
                    }
                }
                switch (in.op) {
                case NirOp::Nop:
                    break;
                case NirOp::Const:
                    if (!in.dest ||
                        std::holds_alternative<std::monostate>(in.literal))
                        eligible = false;
                    break;
                case NirOp::Load:
                    if (!in.dest || !knownVars.count(in.text))
                        eligible = false;
                    break;
                case NirOp::Store:
                    if (in.args.size() != 1 || in.text.empty())
                        eligible = false;
                    else
                        knownVars.insert(in.text);
                    break;
                case NirOp::Unary:
                    if (!in.dest || in.args.size() != 1)
                        eligible = false;
                    break;
                case NirOp::Binary:
                    if (!in.dest || in.args.size() != 2 ||
                        in.text == "/" || in.text == "%" ||
                        in.type.kind == TypeKind::String)
                        eligible = false;
                    break;
                case NirOp::Cast:
                    if (!in.dest || in.args.size() != 1 ||
                        in.type.kind == TypeKind::Float ||
                        (in.args[0] < fn.registerTypes.size() &&
                         fn.registerTypes[in.args[0]].kind == TypeKind::Float))
                        eligible = false;
                    break;
                case NirOp::Return:
                    if (in.args.size() != 1) eligible = false;
                    sawReturn = true;
                    break;
                default:
                    eligible = false;
                    break;
                }
                if (!eligible) break;
            }
            if (eligible && sawReturn)
                leafCandidates.emplace(fn.name, &fn);
        }
        auto scalarCastName = [](TypeKind kind) -> const char* {
            switch (kind) {
            case TypeKind::Int: return "int";
            case TypeKind::I8: return "i8";
            case TypeKind::I16: return "i16";
            case TypeKind::I32: return "i32";
            case TypeKind::I64: return "i64";
            case TypeKind::U8: return "u8";
            case TypeKind::U16: return "u16";
            case TypeKind::U32: return "u32";
            case TypeKind::U64: return "u64";
            case TypeKind::Usize: return "usize";
            case TypeKind::Isize: return "isize";
            case TypeKind::Bool: return "bool";
            default: return nullptr;
            }
        };
        auto inlineFunctions = [&](NirFunction& fn) {
            for (auto& in : fn.code) {
                if (in.op != NirOp::Call || !in.dest || !in.args.empty()) continue;
                auto found = candidates.find(in.text);
                if (found == candidates.end()) continue;
                in.op = NirOp::Const;
                in.literal = found->second;
                in.text.clear();
            }
            if (leafCandidates.empty() || fn.code.size() > 8192) return;
            bool hasCandidateCall = false;
            for (const auto& in : fn.code) {
                if (in.op == NirOp::Call && in.dest && in.text != fn.name &&
                    leafCandidates.count(in.text)) {
                    hasCandidateCall = true;
                    break;
                }
            }
            if (!hasCandidateCall) return;
            Reg nextReg = std::max(
                fn.nextReg, static_cast<Reg>(fn.registerTypes.size()));
            for (const auto& in : fn.code) {
                if (in.dest)
                    nextReg = std::max(nextReg, static_cast<Reg>(*in.dest + 1));
            }
            const std::size_t n = fn.code.size();
            std::vector<NirInstruction> rebuilt;
            rebuilt.reserve(n + 32);
            std::vector<std::size_t> remap(n + 1, 0);
            std::vector<std::pair<Reg, Type>> addedTypes;
            bool modified = false;
            for (std::size_t pc = 0; pc < n; ++pc) {
                remap[pc] = rebuilt.size();
                const auto& callIn = fn.code[pc];
                if (callIn.op != NirOp::Call || !callIn.dest ||
                    callIn.text == fn.name) {
                    rebuilt.push_back(callIn);
                    continue;
                }
                const auto it = leafCandidates.find(callIn.text);
                if (it == leafCandidates.end() ||
                    it->second->params.size() != callIn.args.size()) {
                    rebuilt.push_back(callIn);
                    continue;
                }
                const NirFunction& callee = *it->second;
                std::unordered_map<std::string, Reg> env;
                for (std::size_t k = 0; k < callee.params.size(); ++k)
                    env[callee.params[k]] = callIn.args[k];
                std::unordered_map<Reg, Reg> regMap;
                std::vector<NirInstruction> emitted;
                std::vector<std::pair<Reg, Type>> siteTypes;
                Reg siteNext = nextReg;
                std::optional<Reg> retSource;
                bool ok = true;
                for (const auto& cin : callee.code) {
                    if (cin.op == NirOp::Return) {
                        if (cin.args.size() == 1 && regMap.count(cin.args[0]))
                            retSource = regMap.at(cin.args[0]);
                        else
                            ok = false;
                        break;
                    }
                    if (cin.op == NirOp::Nop) continue;
                    if (cin.op == NirOp::Load) {
                        auto envIt = env.find(cin.text);
                        if (envIt == env.end() || !cin.dest) {
                            ok = false;
                            break;
                        }
                        regMap[*cin.dest] = envIt->second;
                        continue;
                    }
                    if (cin.op == NirOp::Store) {
                        if (cin.args.size() != 1 || !regMap.count(cin.args[0])) {
                            ok = false;
                            break;
                        }
                        env[cin.text] = regMap.at(cin.args[0]);
                        continue;
                    }
                    if (!cin.dest || siteNext == std::numeric_limits<Reg>::max()) {
                        ok = false;
                        break;
                    }
                    const Reg fresh = siteNext++;
                    Type rType = (*cin.dest < callee.registerTypes.size() &&
                                  callee.registerTypes[*cin.dest].kind != TypeKind::Unknown)
                        ? callee.registerTypes[*cin.dest]
                        : cin.type;
                    siteTypes.emplace_back(fresh, rType);
                    regMap[*cin.dest] = fresh;
                    NirInstruction clone = cin;
                    clone.dest = fresh;
                    for (auto& arg : clone.args) {
                        auto mIt = regMap.find(arg);
                        if (mIt == regMap.end()) { ok = false; break; }
                        arg = mIt->second;
                    }
                    if (!ok) break;
                    emitted.push_back(std::move(clone));
                }
                if (!ok || !retSource) {
                    rebuilt.push_back(callIn);
                    continue;
                }
                bool boundDest = false;
                for (std::size_t idx = emitted.size(); idx-- > 0;) {
                    if (emitted[idx].dest && *emitted[idx].dest == *retSource) {
                        bool usedLater = false;
                        for (std::size_t after = idx + 1; after < emitted.size(); ++after) {
                            if (std::find(emitted[after].args.begin(),
                                          emitted[after].args.end(),
                                          *retSource) != emitted[after].args.end()) {
                                usedLater = true;
                                break;
                            }
                        }
                        if (!usedLater) {
                            emitted[idx].dest = *callIn.dest;
                            boundDest = true;
                        }
                        break;
                    }
                }
                if (!boundDest) {
                    Type resType = callIn.type.kind != TypeKind::Unknown
                        ? callIn.type
                        : callee.resultType;
                    const char* castStr = scalarCastName(resType.kind);
                    if (!castStr) {
                        rebuilt.push_back(callIn);
                        continue;
                    }
                    NirInstruction copy;
                    copy.op = NirOp::Cast;
                    copy.dest = *callIn.dest;
                    copy.args = {*retSource};
                    copy.type = resType;
                    copy.text = castStr;
                    emitted.push_back(std::move(copy));
                }
                nextReg = siteNext;
                for (const auto& entry : siteTypes)
                    addedTypes.push_back(entry);
                for (auto& ins : emitted)
                    rebuilt.push_back(std::move(ins));
                modified = true;
            }
            if (!modified) return;
            remap[n] = rebuilt.size();
            for (auto& in : rebuilt) {
                if (in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse)
                    in.target = remap[std::min(in.target, n)];
            }
            if (fn.registerTypes.size() < nextReg)
                fn.registerTypes.resize(static_cast<std::size_t>(nextReg));
            for (const auto& [r, t] : addedTypes) {
                if (r < fn.registerTypes.size())
                    fn.registerTypes[r] = t;
            }
            fn.nextReg = std::max(fn.nextReg, nextReg);
            fn.code = std::move(rebuilt);
        };
        auto runParallel = [&](auto&& fn) {
            const std::size_t count = p.functions.size();
            if (count < 8 || jobs_ == 1) {
                for (std::size_t i = 0; i < count; ++i) fn(i);
                return;
            }
            std::size_t workers = jobs_;
            if (workers == 0) {
                const unsigned hw = std::thread::hardware_concurrency();
                workers = hw > 0 ? static_cast<std::size_t>(hw) : 1;
            }
            workers = std::min<std::size_t>(workers, count);
            if (workers <= 1) {
                for (std::size_t i = 0; i < count; ++i) fn(i);
                return;
            }
            std::atomic<std::size_t> next{0};
            std::vector<std::thread> threads;
            threads.reserve(workers - 1);
            auto worker = [&]() {
                for (;;) {
                    const std::size_t idx = next.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= count) break;
                    fn(idx);
                }
            };
            for (std::size_t w = 1; w < workers; ++w) threads.emplace_back(worker);
            worker();
            for (auto& t : threads) t.join();
        };
        inlineFunctions(p.entry);
        runParallel([&](std::size_t i) {
            if (!leafCandidates.count(p.functions[i].name))
                inlineFunctions(p.functions[i]);
        });
    }
    pipeline(p.entry, level_);
    {
        const std::size_t count = p.functions.size();
        if (count < 8 || jobs_ == 1) {
            for (auto& fn : p.functions) pipeline(fn, level_);
        } else {
            std::size_t workers = jobs_;
            if (workers == 0) {
                const unsigned hw = std::thread::hardware_concurrency();
                workers = hw > 0 ? static_cast<std::size_t>(hw) : 1;
            }
            workers = std::min<std::size_t>(workers, count);
            if (workers <= 1) {
                for (auto& fn : p.functions) pipeline(fn, level_);
            } else {
                std::atomic<std::size_t> next{0};
                std::vector<std::thread> threads;
                threads.reserve(workers - 1);
                auto worker = [&]() {
                    for (;;) {
                        const std::size_t idx = next.fetch_add(1, std::memory_order_relaxed);
                        if (idx >= count) break;
                        pipeline(p.functions[idx], level_);
                    }
                };
                for (std::size_t w = 1; w < workers; ++w) threads.emplace_back(worker);
                worker();
                for (auto& t : threads) t.join();
            }
        }
    }
}
void Optimizer::optimize(NirProgram&p)const{optimize(p,OptimizationLevel::O1,0);}
void Optimizer::optimize(NirProgram&p,OptimizationLevel level)const{optimize(p,level,0);}
void Optimizer::optimize(NirProgram&p,OptimizationLevel level,std::size_t jobs)const{PassManager(level,jobs).optimize(p);}
void Optimizer::optimize(NirFunction&fn,OptimizationLevel level)const{pipeline(fn,level);}
void Optimizer::optimizeFunction(NirFunction&fn)const{pipeline(fn,OptimizationLevel::O1);} } // namespace noe
