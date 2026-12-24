#include "noe.hpp"
#include "../../Include/noqeri/checked_regions.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace noe {
namespace {
std::vector<std::unique_ptr<std::uint8_t[]>> allocations;
thread_local detail::CheckedRegions checkedRegions;
thread_local bool checkedMemory=false;
struct CheckedRun {
    explicit CheckedRun(bool enabled){checkedRegions.clear();checkedMemory=enabled;}
    ~CheckedRun(){checkedRegions.clear();checkedMemory=false;}
};
// Explicit ownership for typed strings stored in aggregate record fields.
// Do not dereference untrusted integer pointers as C strings.
std::unordered_map<std::uintptr_t,std::string> aggregateStrings;
std::mutex atomicMutex;
std::unordered_map<std::int64_t,std::vector<NirValue>> growingIntLists;
std::int64_t nextGrowingIntList=1;
constexpr std::size_t maxGrowingElements=1000000;

bool truthyValue(const NirValue&v){if(auto p=std::get_if<bool>(&v))return*p;if(auto p=std::get_if<std::int64_t>(&v))return*p!=0;if(auto p=std::get_if<double>(&v))return*p!=0.0;if(auto p=std::get_if<std::string>(&v))return!p->empty();return false;}
std::int64_t asInt(const NirValue&v){if(auto p=std::get_if<std::int64_t>(&v))return*p;if(auto p=std::get_if<bool>(&v))return*p?1:0;if(std::holds_alternative<std::monostate>(v))return 0;throw std::runtime_error("integer or pointer value required");}
double asDouble(const NirValue&v){if(auto p=std::get_if<double>(&v))return*p;if(auto p=std::get_if<std::int64_t>(&v))return static_cast<double>(*p);throw std::runtime_error("numeric value required");}

bool checkedOverflowEnabled(){
    static const bool enabled=[](){
        const char* value=std::getenv("NOQERI_CHECKED_OVERFLOW");
        if(!value)return false;
        const std::string text(value);
        return text=="1"||text=="true"||text=="on"||text=="yes";
    }();
    return enabled;
}

std::int64_t wrapped(std::uint64_t value){std::int64_t out=0;std::memcpy(&out,&value,sizeof(out));return out;}
// Values are stored in the generic signed 64-bit NIR variant, but narrow
// integer operations must wrap and sign/zero extend to their declared type.
// Work in unsigned bit-patterns; signed narrowing casts may be undefined.
std::int64_t typedBits(std::int64_t value,TypeKind kind){
    unsigned width=64;
    bool sign=false;
    switch(kind){
        case TypeKind::U8:width=8;break;
        case TypeKind::U16:width=16;break;
        case TypeKind::U32:width=32;break;
        case TypeKind::I8:width=8;sign=true;break;
        case TypeKind::I16:width=16;sign=true;break;
        case TypeKind::I32:width=32;sign=true;break;
        default:return value;
    }
    const std::uint64_t mask=(std::uint64_t{1}<<width)-1;
    std::uint64_t bits=static_cast<std::uint64_t>(value)&mask;
    if(sign&&(bits&(std::uint64_t{1}<<(width-1))))bits|=~mask;
    return wrapped(bits);
}
bool unsignedOperand(TypeKind k){
    return k==TypeKind::U8||k==TypeKind::U16||
           k==TypeKind::U32||k==TypeKind::U64||k==TypeKind::Usize;
}

std::int64_t addInt(std::int64_t a,std::int64_t b){
    if(checkedOverflowEnabled()){
        if((b>0&&a>std::numeric_limits<std::int64_t>::max()-b)||(b<0&&a<std::numeric_limits<std::int64_t>::min()-b))throw std::runtime_error("checked integer overflow in addition");
        return a+b;
    }
    return wrapped(static_cast<std::uint64_t>(a)+static_cast<std::uint64_t>(b));
}
std::int64_t subInt(std::int64_t a,std::int64_t b){
    if(checkedOverflowEnabled()){
        if((b<0&&a>std::numeric_limits<std::int64_t>::max()+b)||(b>0&&a<std::numeric_limits<std::int64_t>::min()+b))throw std::runtime_error("checked integer overflow in subtraction");
        return a-b;
    }
    return wrapped(static_cast<std::uint64_t>(a)-static_cast<std::uint64_t>(b));
}
bool mulOverflows(std::int64_t a,std::int64_t b){
    if(a==0||b==0)return false;
    const auto min=std::numeric_limits<std::int64_t>::min();
    const auto max=std::numeric_limits<std::int64_t>::max();
    if(a==-1)return b==min;
    if(b==-1)return a==min;
    if(a>0){if(b>0)return a>max/b;return b<min/a;}
    if(b>0)return a<min/b;
    return a<max/b;
}
std::int64_t mulInt(std::int64_t a,std::int64_t b){
    if(checkedOverflowEnabled()&&mulOverflows(a,b))throw std::runtime_error("checked integer overflow in multiplication");
    if(checkedOverflowEnabled())return a*b;
    return wrapped(static_cast<std::uint64_t>(a)*static_cast<std::uint64_t>(b));
}
std::int64_t divInt(std::int64_t a,std::int64_t b){
    if(b==0)throw std::runtime_error("integer division by zero");
    if(a==std::numeric_limits<std::int64_t>::min()&&b==-1){if(checkedOverflowEnabled())throw std::runtime_error("checked integer overflow in division");return a;}
    return a/b;
}
std::int64_t modInt(std::int64_t a,std::int64_t b){
    if(b==0)throw std::runtime_error("integer remainder by zero");
    if(a==std::numeric_limits<std::int64_t>::min()&&b==-1)return 0;
    return a%b;
}
std::int64_t negateInt(std::int64_t value){
    if(value==std::numeric_limits<std::int64_t>::min()){if(checkedOverflowEnabled())throw std::runtime_error("checked integer overflow in negation");return value;}
    return-value;
}

NirValue binary(const std::string&op,const NirValue&a,const NirValue&b){if(auto x=std::get_if<std::int64_t>(&a))if(auto y=std::get_if<std::int64_t>(&b)){if(op=="+")return addInt(*x,*y);if(op=="-")return subInt(*x,*y);if(op=="*")return mulInt(*x,*y);if(op=="/")return divInt(*x,*y);if(op=="%")return modInt(*x,*y);if(op=="&")return wrapped(static_cast<std::uint64_t>(*x)&static_cast<std::uint64_t>(*y));if(op=="|")return wrapped(static_cast<std::uint64_t>(*x)|static_cast<std::uint64_t>(*y));if(op=="^")return wrapped(static_cast<std::uint64_t>(*x)^static_cast<std::uint64_t>(*y));if(op=="<<")return wrapped(static_cast<std::uint64_t>(*x)<<(static_cast<std::uint64_t>(*y)&63ULL));if(op==">>")return(*x>>(static_cast<unsigned>(static_cast<std::uint64_t>(*y)&63ULL)));if(op=="==")return*x==*y;if(op=="!=")return*x!=*y;if(op=="<")return*x<*y;if(op=="<=")return*x<=*y;if(op==">")return*x>*y;if(op==">=")return*x>=*y;}if((std::holds_alternative<double>(a)||std::holds_alternative<std::int64_t>(a))&&(std::holds_alternative<double>(b)||std::holds_alternative<std::int64_t>(b))){double x=asDouble(a),y=asDouble(b);if(op=="+")return x+y;if(op=="-")return x-y;if(op=="*")return x*y;if(op=="/")return x/y;if(op=="==")return x==y;if(op=="!=")return x!=y;if(op=="<")return x<y;if(op=="<=")return x<=y;if(op==">")return x>y;if(op==">=")return x>=y;}if(auto x=std::get_if<std::string>(&a))if(auto y=std::get_if<std::string>(&b)){if(op=="+")return*x+*y;if(op=="==")return*x==*y;if(op=="!=")return*x!=*y;}if(auto x=std::get_if<bool>(&a))if(auto y=std::get_if<bool>(&b)){
    if(op=="==")return *x==*y;
    if(op=="!=")return *x!=*y;
}// A typed pointer-null comparison may reach the reference runtime with
// null represented by monostate and the pointer as a numeric ABI address.
if(op=="=="||op=="!="){
    const bool leftNull=std::holds_alternative<std::monostate>(a);
    const bool rightNull=std::holds_alternative<std::monostate>(b);
    if(leftNull && std::holds_alternative<std::int64_t>(b)) {
        const bool eq=std::get<std::int64_t>(b)==0;
        return op=="==" ? eq : !eq;
    }
    if(rightNull && std::holds_alternative<std::int64_t>(a)) {
        const bool eq=std::get<std::int64_t>(a)==0;
        return op=="==" ? eq : !eq;
    }
    // A boolean emitted as an ABI scalar must retain its truth value
    // when compared with a bool literal or other runtime bool.
    if(auto x=std::get_if<bool>(&a))if(auto y=std::get_if<std::int64_t>(&b)) {
        const bool eq=(*x==(*y!=0));
        return op=="==" ? eq : !eq;
    }
    if(auto x=std::get_if<std::int64_t>(&a))if(auto y=std::get_if<bool>(&b)) {
        const bool eq=((*x!=0)==*y);
        return op=="==" ? eq : !eq;
    }
}
if(std::holds_alternative<std::monostate>(a)&&std::holds_alternative<std::monostate>(b)){
    if(op=="==")return true;
    if(op=="!=")return false;
}if(op=="&&")return truthyValue(a)&&truthyValue(b);if(op=="||")return truthyValue(a)||truthyValue(b);throw std::runtime_error("unsupported binary operation "+op+" (left="+std::to_string(a.index())+", right="+std::to_string(b.index())+")");}
// NIR comparison results have Boolean type; signedness comes from the
// LEFT operand. The native backend follows that same rule, including
// unsigned 64-bit division/modulo for values above INT64_MAX.
NirValue typedBinary(const std::string& op,const NirValue& a,
                     const NirValue& b,TypeKind operand,TypeKind result){
    const auto x=std::get_if<std::int64_t>(&a);
    const auto y=std::get_if<std::int64_t>(&b);
    if(x&&y&&unsignedOperand(operand)){
        const auto lhs=static_cast<std::uint64_t>(*x);
        const auto rhs=static_cast<std::uint64_t>(*y);
        if(op=="<")return lhs<rhs;
        if(op=="<=")return lhs<=rhs;
        if(op==">")return lhs>rhs;
        if(op==">=")return lhs>=rhs;
        if(op=="/"||op=="%"){
            if(rhs==0)throw std::runtime_error(
                op=="/"?"integer division by zero":
                        "integer remainder by zero");
            return typedBits(wrapped(op=="/"?lhs/rhs:lhs%rhs),result);
        }
        if(op=="+")return typedBits(wrapped(lhs+rhs),result);
        if(op=="-")return typedBits(wrapped(lhs-rhs),result);
        if(op=="*")return typedBits(wrapped(lhs*rhs),result);
        if(op=="&")return typedBits(wrapped(lhs&rhs),result);
        if(op=="|")return typedBits(wrapped(lhs|rhs),result);
        if(op=="^")return typedBits(wrapped(lhs^rhs),result);
        if(op=="<<")return typedBits(wrapped(lhs<<(rhs&63ULL)),result);
        if(op==">>")return typedBits(wrapped(lhs>>(rhs&63ULL)),result);
    }
    NirValue value=binary(op,a,b);
    if(x&&y&&(op=="+"||op=="-"||op=="*"||op=="/"||op=="%"||op=="&"||op=="|"||op=="^"||op=="<<"||op==">>"))
        return typedBits(asInt(value),result);
    return value;
}
std::uint64_t rawLoad(std::uintptr_t address,std::size_t width,bool vol){if(address==0)throw std::runtime_error("null pointer dereference");
    if(checkedMemory){
        try { checkedRegions.require(address,width); }
        catch(const std::exception&) { throw std::runtime_error("checked load outside a live allocation: address="+std::to_string(address)+", width="+std::to_string(width)); }
        if(vol&&(width==2||width==4||width==8)&&address%width)throw std::runtime_error("unaligned volatile load");
        if(!vol){
            switch(width){
                case 1:{std::uint8_t v;std::memcpy(&v,reinterpret_cast<const void*>(address),1);return v;}
                case 2:{std::uint16_t v;std::memcpy(&v,reinterpret_cast<const void*>(address),2);return v;}
                case 4:{std::uint32_t v;std::memcpy(&v,reinterpret_cast<const void*>(address),4);return v;}
                case 8:{std::uint64_t v;std::memcpy(&v,reinterpret_cast<const void*>(address),8);return v;}
                default:return static_cast<std::uint64_t>(address);
            }
        }
    }
    switch(width){case 1:return vol?*reinterpret_cast<volatile std::uint8_t*>(address):*reinterpret_cast<std::uint8_t*>(address);case 2:return vol?*reinterpret_cast<volatile std::uint16_t*>(address):*reinterpret_cast<std::uint16_t*>(address);case 4:return vol?*reinterpret_cast<volatile std::uint32_t*>(address):*reinterpret_cast<std::uint32_t*>(address);case 8:return vol?*reinterpret_cast<volatile std::uint64_t*>(address):*reinterpret_cast<std::uint64_t*>(address);default:return static_cast<std::uint64_t>(address);}}
void rawStore(std::uintptr_t address,std::size_t width,std::uint64_t value,bool vol){if(address==0)throw std::runtime_error("null pointer store");
    if(checkedMemory){
        try { checkedRegions.require(address,width); }
        catch(const std::exception&) { throw std::runtime_error("checked store outside a live allocation: address="+std::to_string(address)+", width="+std::to_string(width)); }
        if(vol&&(width==2||width==4||width==8)&&address%width)throw std::runtime_error("unaligned volatile store");
        if(!vol){
            switch(width){
                case 1:{auto v=static_cast<std::uint8_t>(value);std::memcpy(reinterpret_cast<void*>(address),&v,1);return;}
                case 2:{auto v=static_cast<std::uint16_t>(value);std::memcpy(reinterpret_cast<void*>(address),&v,2);return;}
                case 4:{auto v=static_cast<std::uint32_t>(value);std::memcpy(reinterpret_cast<void*>(address),&v,4);return;}
                case 8:{std::memcpy(reinterpret_cast<void*>(address),&value,8);return;}
                default:
                    if(value){checkedRegions.require(static_cast<std::uintptr_t>(value),width);std::memmove(reinterpret_cast<void*>(address),reinterpret_cast<const void*>(static_cast<std::uintptr_t>(value)),width);}
                    else std::memset(reinterpret_cast<void*>(address),0,width);
                    return;
            }
        }
        if(width!=1&&width!=2&&width!=4&&width!=8)throw std::runtime_error("unsupported volatile memory width");
    }
    switch(width){case 1:if(vol)*reinterpret_cast<volatile std::uint8_t*>(address)=static_cast<std::uint8_t>(value);else*reinterpret_cast<std::uint8_t*>(address)=static_cast<std::uint8_t>(value);break;case 2:if(vol)*reinterpret_cast<volatile std::uint16_t*>(address)=static_cast<std::uint16_t>(value);else*reinterpret_cast<std::uint16_t*>(address)=static_cast<std::uint16_t>(value);break;case 4:if(vol)*reinterpret_cast<volatile std::uint32_t*>(address)=static_cast<std::uint32_t>(value);else*reinterpret_cast<std::uint32_t*>(address)=static_cast<std::uint32_t>(value);break;case 8:if(vol)*reinterpret_cast<volatile std::uint64_t*>(address)=static_cast<std::uint64_t>(value);else*reinterpret_cast<std::uint64_t*>(address)=static_cast<std::uint64_t>(value);break;default:if(value==0){std::memset(reinterpret_cast<void*>(address),0,width);}else{std::memcpy(reinterpret_cast<void*>(address),reinterpret_cast<const void*>(static_cast<std::uintptr_t>(value)),width);}break;}}
std::uintptr_t allocateBytes(std::size_t bytes){
    const auto size=std::max<std::size_t>(bytes,1);
    auto p=std::make_unique<std::uint8_t[]>(size);std::memset(p.get(),0,size);
    auto address=reinterpret_cast<std::uintptr_t>(p.get());allocations.push_back(std::move(p));
    if(checkedMemory)checkedRegions.add(address,size);
    return address;
}
}

std::string Interpreter::valueToString(const NirValue&v)const{if(std::holds_alternative<std::monostate>(v))return"null";if(auto p=std::get_if<std::int64_t>(&v))return std::to_string(*p);if(auto p=std::get_if<double>(&v))return std::to_string(*p);if(auto p=std::get_if<bool>(&v))return*p?"true":"false";return std::get<std::string>(v);}
int Interpreter::run(const NirProgram&p){CheckedRun checkedRun(checked_);try{
    if(!p.entry.partitions.empty())throw std::runtime_error("PGAS partitions require a distributed backend; local interpreter is disabled");
    for(const auto&fn:p.functions)if(!fn.partitions.empty())throw std::runtime_error("PGAS partitions require a distributed backend; local interpreter is disabled");
    allocations.clear();aggregateStrings.clear();growingIntLists.clear();runFunction(p,p.entry,{});aggregateStrings.clear();allocations.clear();growingIntLists.clear();return 0;}catch(const std::exception&e){aggregateStrings.clear();allocations.clear();growingIntLists.clear();std::cerr<<"NQR-R4000: runtime error: "<<e.what()<<"\n";return 1;}}
int Interpreter::runNamedInt(const NirProgram& p,const std::string& name,const std::vector<NirValue>& args) {
    CheckedRun checkedRun(checked_);
    try {
        allocations.clear(); aggregateStrings.clear(); growingIntLists.clear();
        const NirFunction* target=nullptr;
        for(const auto& fn:p.functions) if(fn.name==name) { target=&fn; break; }
        if(!target || target->isExtern || target->params.size()!=args.size()) throw std::runtime_error("native NQSV entry unavailable");
        const auto result=runFunction(p,*target,args);
        const auto* value=std::get_if<std::int64_t>(&result);
        if(!value) throw std::runtime_error("native NQSV entry returned noninteger");
        const bool success=*value>=0;
        aggregateStrings.clear(); allocations.clear(); growingIntLists.clear();
        if(!success) std::cerr<<"NQR-NQSV: invalid data, unsupported profile, or capacity/I/O error ("<<*value<<")\n";
        return success?0:1;
    } catch(const std::exception& e) {
        aggregateStrings.clear(); allocations.clear(); growingIntLists.clear();
        std::cerr<<"NQR-NQSV: "<<e.what()<<"\n"; return 1;
    }
}
NirValue Interpreter::runFunction(const NirProgram&p,const NirFunction&fn,const std::vector<NirValue>&argv){
    if(fn.isExtern)throw std::runtime_error("cannot directly interpret extern function "+fn.name);
    std::unordered_map<std::string,NirValue>vars;
    // AddressOf exposes the storage address to Noqeri. unordered_map may
    // relocate every value on insertion, which turns a valid earlier borrow
    // into a dangling pointer during checked execution. map node addresses
    // are stable until that node is erased; cells live for this whole frame.
    std::map<std::string,std::uint64_t>cells;
    std::unordered_set<std::string>addressTaken;std::vector<NirValue>regs(fn.nextReg);
    detail::CheckedFrame checkedFrame(checkedRegions);
    // Allocation identity is a checked-interpreter fact, not release-runtime
    // state. Keep it attached to registers and named storage so a pointer
    // copied through a local or a call cannot silently reacquire a different
    // allocation.
    std::vector<std::optional<detail::CheckedRegions::AllocationId>> pointerAllocations;
    if(checkedMemory)pointerAllocations.resize(fn.nextReg);
    std::unordered_map<std::string,std::optional<detail::CheckedRegions::AllocationId>> pointerVariables;
    auto checkPointerProvenance=[&](Reg reg,std::uintptr_t address,std::size_t width){
        if(!checkedMemory)return;
        if(!address||!width)throw std::runtime_error("checked pointer access has an empty address or extent");
        const auto actual=checkedRegions.allocationId(address,width);
        if(reg<pointerAllocations.size()&&pointerAllocations[reg]&&*pointerAllocations[reg]!=actual)
            throw std::runtime_error("checked pointer allocation identity changed");
    };
    std::vector<bool> defined(checkedMemory?fn.nextReg:0,false);
    for(std::size_t i=0;i<fn.params.size()&&i<argv.size();++i){
        vars[fn.params[i]]=argv[i];
        if(std::holds_alternative<std::int64_t>(argv[i])){
            const auto value=static_cast<std::uint64_t>(std::get<std::int64_t>(argv[i]));
            cells[fn.params[i]]=value;
            if(checkedMemory&&i<fn.paramTypes.size()&&fn.paramTypes[i].kind==TypeKind::Pointer&&value)
                pointerVariables[fn.params[i]]=checkedRegions.allocationId(static_cast<std::uintptr_t>(value),1);
        }
    }
    std::size_t pc=0;
    while(pc<fn.code.size()){
        const auto&i=fn.code[pc];auto get=[&](Reg r)->const NirValue&{if(r>=regs.size())throw std::runtime_error("invalid NIR register");if(checkedMemory&&!defined[r])throw std::runtime_error("read of uninitialized NIR register");return regs[r];};
        if(checkedMemory&&i.dest)pointerAllocations[*i.dest].reset();
        switch(i.op){
            case NirOp::Const:regs[*i.dest]=i.literal;break;
            case NirOp::Load:{
                if(addressTaken.count(i.text)){
                    const TypeKind loadKind=(i.type.kind!=TypeKind::Unknown)?i.type.kind:
                        ((*i.dest<fn.registerTypes.size())?fn.registerTypes[*i.dest].kind:TypeKind::Unknown);
                    if(loadKind==TypeKind::String){
                        const auto bits=cells[i.text];
                        if(bits==0)regs[*i.dest]=std::string{};
                        else{
                            const auto owned=aggregateStrings.find(static_cast<std::uintptr_t>(bits));
                            if(owned==aggregateStrings.end())throw std::runtime_error("string variable contains an unmanaged pointer");
                            regs[*i.dest]=owned->second;
                        }
                    }else if(loadKind==TypeKind::Bool){
                        regs[*i.dest]=(cells[i.text]!=0);
                    }else{
                        regs[*i.dest]=static_cast<std::int64_t>(cells[i.text]);
                    }
                }
                else {auto it=vars.find(i.text);if(it==vars.end())throw std::runtime_error("undefined variable "+i.text);regs[*i.dest]=it->second;}
                if(checkedMemory&&i.type.kind==TypeKind::Pointer){
                    const auto value=static_cast<std::uintptr_t>(asInt(regs[*i.dest]));
                    if(value){
                        auto known=pointerVariables.find(i.text);
                        if(known!=pointerVariables.end()&&known->second)pointerAllocations[*i.dest]=*known->second;
                        else pointerAllocations[*i.dest]=checkedRegions.allocationId(value,1);
                    }
                }
                break;
            }
            case NirOp::Store:{
                const auto& source=get(i.args[0]);vars[i.text]=source;
                if(auto n=std::get_if<std::int64_t>(&vars[i.text])){
                    cells[i.text]=static_cast<std::uint64_t>(*n);
                    if(checkedMemory&&i.args[0]<fn.registerTypes.size()&&fn.registerTypes[i.args[0]].kind==TypeKind::Pointer&&*n)
                        pointerVariables[i.text]=checkedRegions.allocationId(static_cast<std::uintptr_t>(*n),1);
                }else if(auto b=std::get_if<bool>(&vars[i.text]))cells[i.text]=*b?1:0;
                else if(auto s=std::get_if<std::string>(&vars[i.text])){
                    if(addressTaken.count(i.text)){
                        const auto owned=allocateBytes(s->size()+1);
                        if(!s->empty())std::memcpy(reinterpret_cast<void*>(owned),s->data(),s->size());
                        aggregateStrings.emplace(owned,*s);
                        cells[i.text]=static_cast<std::uint64_t>(owned);
                    }
                }
                break;
            }
            case NirOp::AddressOf:{const bool first=addressTaken.insert(i.text).second;if(first){std::uint64_t initBits=0;auto vit=vars.find(i.text);if(vit!=vars.end()){if(auto n=std::get_if<std::int64_t>(&vit->second))initBits=static_cast<std::uint64_t>(*n);else if(auto b=std::get_if<bool>(&vit->second))initBits=*b?1:0;else if(auto s=std::get_if<std::string>(&vit->second)){if(!s->empty()){const auto owned=allocateBytes(s->size()+1);std::memcpy(reinterpret_cast<void*>(owned),s->data(),s->size());aggregateStrings.emplace(owned,*s);initBits=static_cast<std::uint64_t>(owned);}}}cells.try_emplace(i.text,initBits);}const auto address=reinterpret_cast<std::uintptr_t>(&cells[i.text]);if(checkedMemory&&first)checkedFrame.add(address,sizeof(std::uint64_t));regs[*i.dest]=static_cast<std::int64_t>(address);if(checkedMemory)pointerAllocations[*i.dest]=checkedRegions.allocationId(address,sizeof(std::uint64_t));break;}
            case NirOp::LoadMemory:{
                const auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));
                checkPointerProvenance(i.args[0],address,i.width);
                const auto bits=rawLoad(address,i.width,i.isVolatile);
                if(i.type.kind==TypeKind::String){
                    if(i.width!=sizeof(std::uintptr_t))throw std::runtime_error("unsupported string memory width");
                    if(bits==0)regs[*i.dest]=std::string{};
                    else {
                        const auto owned=aggregateStrings.find(static_cast<std::uintptr_t>(bits));
                        if(owned==aggregateStrings.end())throw std::runtime_error("string field contains an unmanaged pointer");
                        regs[*i.dest]=owned->second;
                    }
                }else if(i.type.kind==TypeKind::Float){
                    if(i.width!=sizeof(double))throw std::runtime_error("unsupported float memory width");
                    double value=0.0;
                    std::memcpy(&value,&bits,sizeof(value));
                    regs[*i.dest]=value;
                }else if(i.type.kind==TypeKind::Bool){
                    regs[*i.dest]=(bits!=0);
                }else {
                    regs[*i.dest]=typedBits(wrapped(bits),i.type.kind);
                    if(checkedMemory&&i.type.kind==TypeKind::Pointer&&bits)
                        pointerAllocations[*i.dest]=checkedRegions.allocationId(static_cast<std::uintptr_t>(bits),1);
                }
                break;
            }
            case NirOp::StoreMemory:{
                const auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));
                checkPointerProvenance(i.args[0],address,i.width);
                const NirValue& source=get(i.args[1]);
                std::uint64_t bits=0;
                if(auto text=std::get_if<std::string>(&source)){
                    if(i.width!=sizeof(std::uintptr_t))throw std::runtime_error("unsupported string memory width");
                    if(text->size()>1024*1024)throw std::runtime_error("string field exceeds the 1 MiB interpreter limit");
                    const auto owned=allocateBytes(text->size()+1);
                    std::memcpy(reinterpret_cast<void*>(owned),text->data(),text->size());
                    aggregateStrings.emplace(owned,*text);
                    bits=static_cast<std::uint64_t>(owned);
                }else if(auto value=std::get_if<double>(&source)){
                    if(i.width!=sizeof(double))throw std::runtime_error("unsupported float memory width");
                    std::memcpy(&bits,value,sizeof(bits));
                }else bits=static_cast<std::uint64_t>(asInt(source));
                rawStore(address,i.width,bits,i.isVolatile);
                break;
            }
            case NirOp::PtrOffset:{std::int64_t base=asInt(get(i.args[0]));std::int64_t delta=static_cast<std::int64_t>(i.target);if(i.args.size()>1)delta=mulInt(asInt(get(i.args[1])),static_cast<std::int64_t>(i.width));regs[*i.dest]=addInt(base,delta);if(checkedMemory&&i.args[0]<pointerAllocations.size())pointerAllocations[*i.dest]=pointerAllocations[i.args[0]];break;}
            case NirOp::StackAlloc:{const auto address=allocateBytes(i.width);regs[*i.dest]=static_cast<std::int64_t>(address);if(checkedMemory)pointerAllocations[*i.dest]=checkedRegions.allocationId(address,i.width);break;}
            case NirOp::MakeSlice:{
                const auto data=static_cast<std::uintptr_t>(asInt(get(i.args[0])));
                const auto length=asInt(get(i.args[1]));
                if(length<0||!i.width||static_cast<std::uint64_t>(length)>std::numeric_limits<std::size_t>::max()/i.width)
                    throw std::runtime_error("invalid slice extent");
                const auto bytes=static_cast<std::size_t>(length)*i.width;
                if(bytes&&!data)throw std::runtime_error("nonempty null slice");
                if(checkedMemory&&bytes)checkedRegions.require(data,bytes);
                auto descriptor=allocateBytes(16);rawStore(descriptor,8,data,false);rawStore(descriptor+8,8,static_cast<std::uint64_t>(length),false);regs[*i.dest]=static_cast<std::int64_t>(descriptor);if(checkedMemory)pointerAllocations[*i.dest]=checkedRegions.allocationId(descriptor,16);break;
            }
            case NirOp::SliceData:{auto descriptor=static_cast<std::uintptr_t>(asInt(get(i.args[0])));checkPointerProvenance(i.args[0],descriptor,16);const auto data=static_cast<std::uintptr_t>(rawLoad(descriptor,8,false));regs[*i.dest]=static_cast<std::int64_t>(data);if(checkedMemory&&data)pointerAllocations[*i.dest]=checkedRegions.allocationId(data,1);break;}
            case NirOp::SliceLen:{auto descriptor=static_cast<std::uintptr_t>(asInt(get(i.args[0])));checkPointerProvenance(i.args[0],descriptor,16);regs[*i.dest]=static_cast<std::int64_t>(rawLoad(descriptor+8,8,false));break;}
            case NirOp::CheckNonNull:{if(i.args.empty()||asInt(get(i.args[0]))==0)throw std::runtime_error("null pointer or slice access");break;}
            case NirOp::CheckBounds:{if(i.args.size()<2)throw std::runtime_error("malformed bounds check");const auto index=asInt(get(i.args[0]));const auto length=asInt(get(i.args[1]));if(index<0||length<0||index>=length)throw std::runtime_error("index out of bounds: index="+std::to_string(index)+", length="+std::to_string(length));break;}
            case NirOp::AtomicLoad:{std::lock_guard<std::mutex> lock(atomicMutex);auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));checkPointerProvenance(i.args[0],address,i.width);regs[*i.dest]=static_cast<std::int64_t>(rawLoad(address,i.width,true));break;}
            case NirOp::AtomicStore:{std::lock_guard<std::mutex> lock(atomicMutex);auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));checkPointerProvenance(i.args[0],address,i.width);rawStore(address,i.width,static_cast<std::uint64_t>(asInt(get(i.args[1]))),true);break;}
            case NirOp::AtomicExchange:{std::lock_guard<std::mutex> lock(atomicMutex);auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));checkPointerProvenance(i.args[0],address,i.width);auto old=rawLoad(address,i.width,true);rawStore(address,i.width,static_cast<std::uint64_t>(asInt(get(i.args[1]))),true);regs[*i.dest]=static_cast<std::int64_t>(old);break;}
            case NirOp::AtomicCompareExchange:{std::lock_guard<std::mutex> lock(atomicMutex);auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));checkPointerProvenance(i.args[0],address,i.width);auto old=rawLoad(address,i.width,true);auto expected=static_cast<std::uint64_t>(asInt(get(i.args[1])));if(old==expected)rawStore(address,i.width,static_cast<std::uint64_t>(asInt(get(i.args[2]))),true);regs[*i.dest]=static_cast<std::int64_t>(old);break;}
            case NirOp::AtomicFence:std::atomic_thread_fence(std::memory_order_seq_cst);if(i.dest)regs[*i.dest]=std::monostate{};break;
            case NirOp::Intrinsic:{
                if(i.text=="x86.rdtsc"||i.text=="x86.rdtscp"){
                    auto now=std::chrono::high_resolution_clock::now().time_since_epoch().count();
                    regs[*i.dest]=static_cast<std::int64_t>(now);
                }else if(i.text=="compiler.fence"||i.text=="cpu.mfence"||i.text=="cpu.lfence"||i.text=="cpu.sfence"||
                         i.text=="arm.dmb"||i.text=="arm.dsb"||i.text=="arm.isb"){
                    std::atomic_thread_fence(std::memory_order_seq_cst);
                    if(i.dest)regs[*i.dest]=std::monostate{};
                }else if(i.text=="x86.pause"||i.text=="x86.nop"||i.text=="cpu.prefetch"||i.text=="arm.yield"||i.text=="arm.sev"){
                    if(i.dest)regs[*i.dest]=std::monostate{};
                }else if(i.text=="cpu.popcnt"){
                    std::uint64_t v=static_cast<std::uint64_t>(asInt(get(i.args[0])));
                    std::uint64_t cnt=0; while(v){v&=(v-1);++cnt;}
                    regs[*i.dest]=static_cast<std::int64_t>(cnt);
                }else if(i.text=="cpu.clz"){
                    std::uint64_t v=static_cast<std::uint64_t>(asInt(get(i.args[0])));
                    std::uint64_t cnt=0; if(v==0)cnt=64; else while((v&(1ULL<<63))==0){v<<=1;++cnt;}
                    regs[*i.dest]=static_cast<std::int64_t>(cnt);
                }else if(i.text=="cpu.ctz"){
                    std::uint64_t v=static_cast<std::uint64_t>(asInt(get(i.args[0])));
                    std::uint64_t cnt=0; if(v==0)cnt=64; else while((v&1ULL)==0){v>>=1;++cnt;}
                    regs[*i.dest]=static_cast<std::int64_t>(cnt);
                }else if(i.text=="cpu.bswap32"){
                    std::uint32_t v=static_cast<std::uint32_t>(asInt(get(i.args[0])));
                    std::uint32_t r=((v&0xFFu)<<24)|((v&0xFF00u)<<8)|((v&0xFF0000u)>>8)|((v&0xFF000000u)>>24);
                    regs[*i.dest]=static_cast<std::int64_t>(r);
                }else if(i.text=="cpu.bswap64"){
                    std::uint64_t v=static_cast<std::uint64_t>(asInt(get(i.args[0])));
                    std::uint64_t r=((v&0xFFULL)<<56)|((v&0xFF00ULL)<<40)|((v&0xFF0000ULL)<<24)|((v&0xFF000000ULL)<<8)|
                                    ((v&0xFF00000000ULL)>>8)|((v&0xFF0000000000ULL)>>24)|((v&0xFF000000000000ULL)>>40)|((v&0xFF00000000000000ULL)>>56);
                    regs[*i.dest]=static_cast<std::int64_t>(r);
                }else if(i.text=="cpu.rotl64"){
                    std::uint64_t v=static_cast<std::uint64_t>(asInt(get(i.args[0])));
                    unsigned s=static_cast<unsigned>(asInt(get(i.args[1])))&63u;
                    regs[*i.dest]=static_cast<std::int64_t>(s?(v<<s)|(v>>(64-s)):v);
                }else if(i.text=="cpu.rotr64"){
                    std::uint64_t v=static_cast<std::uint64_t>(asInt(get(i.args[0])));
                    unsigned s=static_cast<unsigned>(asInt(get(i.args[1])))&63u;
                    regs[*i.dest]=static_cast<std::int64_t>(s?(v>>s)|(v<<(64-s)):v);
                }else if(i.text=="x86.cpuid_eax"||i.text=="x86.cpuid_ebx"||i.text=="x86.cpuid_ecx"||i.text=="x86.cpuid_edx"){
                    regs[*i.dest]=std::int64_t{0};
                }else if(i.text.rfind("atomic.fetch_",0)==0){
                    std::lock_guard<std::mutex> lock(atomicMutex);
                    auto address=static_cast<std::uintptr_t>(asInt(get(i.args[0])));
                    checkPointerProvenance(i.args[0],address,i.width);
                    const auto old=rawLoad(address,i.width,true);
                    const auto delta=static_cast<std::uint64_t>(asInt(get(i.args[1])));
                    std::uint64_t next=old;
                    if(i.text=="atomic.fetch_add")next=old+delta;
                    else if(i.text=="atomic.fetch_sub")next=old-delta;
                    else if(i.text=="atomic.fetch_and")next=old&delta;
                    else if(i.text=="atomic.fetch_or")next=old|delta;
                    else if(i.text=="atomic.fetch_xor")next=old^delta;
                    rawStore(address,i.width,next,true);
                    regs[*i.dest]=static_cast<std::int64_t>(old);
                }else if(i.text=="x86.halt"||i.text=="x86.cli"||i.text=="x86.sti"||i.text=="x86.ud2"||
                         i.text=="x86.wbinvd"||i.text=="x86.invlpg"||i.text=="x86.clflush"||
                         i.text.rfind("x86.in",0)==0||i.text.rfind("x86.out",0)==0||
                         i.text.rfind("x86.read_cr",0)==0||i.text=="x86.write_cr3"||
                         i.text=="x86.rdmsr"||i.text=="x86.wrmsr"||i.text=="arm.wfi"||i.text=="arm.wfe"){
                    throw std::runtime_error(i.text+" is a privileged/hardware intrinsic not executable in the reference interpreter");
                }else throw std::runtime_error("unknown intrinsic "+i.text);
                break;
            }
            case NirOp::InlineAsm:if(i.dest)regs[*i.dest]=std::monostate{};break;
            case NirOp::Try:{auto value=asInt(get(i.args[0]));if(value<0)return NirValue(value);regs[*i.dest]=value;break;}
            case NirOp::Throw:{auto code=asInt(get(i.args[0]));return NirValue(code<0?code:-(code+1));}
            case NirOp::Cast:{
                auto v=get(i.args[0]);
                Type t=typeFromName(i.text);
                if(t.kind==TypeKind::Float){
                    if(auto n=std::get_if<std::int64_t>(&v)){
                        const auto sourceKind=i.args[0]<fn.registerTypes.size()
                            ?fn.registerTypes[i.args[0]].kind:TypeKind::Unknown;
                        Type source;source.kind=sourceKind;
                        regs[*i.dest]=source.isInteger()&&
                            (sourceKind==TypeKind::U64||sourceKind==TypeKind::Usize)
                            ?static_cast<double>(static_cast<std::uint64_t>(*n))
                            :static_cast<double>(*n);
                    }else regs[*i.dest]=asDouble(v);
                }else if(t.isInteger()){
                    if(auto f=std::get_if<double>(&v)){
                        const auto width=static_cast<int>(t.size()*8);
                        const bool unsignedTarget=t.kind==TypeKind::U8||
                            t.kind==TypeKind::U16||t.kind==TypeKind::U32||
                            t.kind==TypeKind::U64||t.kind==TypeKind::Usize;
                        const long double truncated=std::trunc(static_cast<long double>(*f));
                        const long double lower=unsignedTarget?0.0L:
                            -std::ldexp(1.0L,width-1);
                        const long double upper=std::ldexp(1.0L,
                            unsignedTarget?width:width-1);
                        if(!std::isfinite(*f)||truncated<lower||truncated>=upper)
                            throw std::runtime_error("floating-point cast out of integer range");
                        const std::uint64_t bits=unsignedTarget
                            ?static_cast<std::uint64_t>(truncated)
                            :static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated));
                        std::int64_t signedBits=0;
                        std::memcpy(&signedBits,&bits,sizeof(bits));
                        regs[*i.dest]=typedBits(signedBits,t.kind);
                    }else regs[*i.dest]=typedBits(asInt(v),t.kind);
                }else if(t.kind==TypeKind::Pointer){
                    regs[*i.dest]=asInt(v);
                    if(checkedMemory&&i.args[0]<pointerAllocations.size()&&pointerAllocations[i.args[0]])
                        pointerAllocations[*i.dest]=pointerAllocations[i.args[0]];
                }
                else regs[*i.dest]=v;
                break;
            }
            case NirOp::Unary:{auto v=get(i.args[0]);if(i.text=="!")regs[*i.dest]=!truthyValue(v);else if(i.text=="~"){regs[*i.dest]=typedBits(wrapped(~static_cast<std::uint64_t>(asInt(v))),i.type.kind);}else if(i.text=="-"){if(auto n=std::get_if<std::int64_t>(&v))regs[*i.dest]=typedBits(negateInt(*n),i.type.kind);else regs[*i.dest]=-asDouble(v);}else regs[*i.dest]=v;break;}
            case NirOp::Binary:{
                const auto kind=i.args[0]<fn.registerTypes.size()?
                    fn.registerTypes[i.args[0]].kind:TypeKind::Unknown;
                try{
                    regs[*i.dest]=typedBinary(i.text,get(i.args[0]),get(i.args[1]),
                                             kind,i.type.kind);
                }catch(const std::runtime_error& e){
                    throw std::runtime_error(std::string(e.what())+" in '"+fn.name+"' pc="+std::to_string(pc));
                }
                break;
            }
            case NirOp::Call:case NirOp::EffectCall:{std::vector<NirValue>a;for(auto r:i.args)a.push_back(get(r));auto user=std::find_if(p.functions.begin(),p.functions.end(),[&](const auto&x){return x.name==i.text&&!x.isExtern;});if(user!=p.functions.end()){regs[*i.dest]=runFunction(p,*user,a);if(checkedMemory&&user->resultType.kind==TypeKind::Pointer){const auto value=static_cast<std::uintptr_t>(asInt(regs[*i.dest]));if(value)pointerAllocations[*i.dest]=checkedRegions.allocationId(value,1);}break;}
                if(i.text.rfind("nq_internal_interp_",0)==0){
                    if(i.text=="nq_internal_interp_join"){
                        if(a.size()!=2||!std::holds_alternative<std::string>(a[0])||
                           !std::holds_alternative<std::string>(a[1]))
                            throw std::runtime_error("invalid interpolation join");
                        const auto&left=std::get<std::string>(a[0]);
                        const auto&right=std::get<std::string>(a[1]);
                        if(left.size()>1048576||right.size()>1048576-left.size())
                            throw std::runtime_error("interpolated output exceeds 1 MiB");
                        regs[*i.dest]=left+right;
                    }else{
                        if(a.size()!=1)throw std::runtime_error("invalid interpolation operand");
                        if(i.text=="nq_internal_interp_float")
                            regs[*i.dest]=std::to_string(asDouble(a[0]));
                        else if(i.text=="nq_internal_interp_bool")
                            regs[*i.dest]=truthyValue(a[0])?std::string("true"):std::string("false");
                        else if(i.text=="nq_internal_interp_u64")
                            regs[*i.dest]=std::to_string(static_cast<std::uint64_t>(asInt(a[0])));
                        else if(i.text=="nq_internal_interp_i64")
                            regs[*i.dest]=std::to_string(asInt(a[0]));
                        else throw std::runtime_error("unknown interpolation operation");
                    }
                    break;
                }
                if(i.text=="nq_list_new"){
                    if(nextGrowingIntList==std::numeric_limits<std::int64_t>::max())
                        throw std::runtime_error("growable list ID space exhausted");
                    const auto id=nextGrowingIntList++;
                    growingIntLists.emplace(id,std::vector<NirValue>{});
                    regs[*i.dest]=id;break;
                }
                if(i.text=="nq_list_append"||i.text=="nq_list_length"||i.text=="nq_list_close"||i.text=="nq_list_clone"||i.text=="nq_list_at"||i.text=="nq_list_set"||i.text=="nq_list_pop"||i.text=="nq_list_clear"){
                    if(a.empty())throw std::runtime_error("growable list handle missing");
                    const auto id=asInt(a[0]);
                    if(i.text=="nq_list_close"&&id==0){regs[*i.dest]=std::int64_t{0};break;}
                    auto it=growingIntLists.find(id);
                    if(it==growingIntLists.end())throw std::runtime_error("growable list has been released or is invalid");
                    if(i.text=="nq_list_clone"){
                        if(nextGrowingIntList==std::numeric_limits<std::int64_t>::max())
                            throw std::runtime_error("growable list ID space exhausted");
                        const auto cloneId=nextGrowingIntList++;
                        growingIntLists.emplace(cloneId,it->second);regs[*i.dest]=cloneId;
                    }else if(i.text=="nq_list_pop"){
                        if(a.size()!=1)throw std::runtime_error("growable list pop accepts no arguments");
                        if(it->second.empty())throw std::runtime_error("cannot pop an empty growable list");
                        regs[*i.dest]=it->second.back();
                        it->second.pop_back();
                    }else if(i.text=="nq_list_clear"){
                        if(a.size()!=1)throw std::runtime_error("growable list clear accepts no arguments");
                        it->second.clear();regs[*i.dest]=std::int64_t{0};
                    }else if(i.text=="nq_list_set"){
                        if(a.size()!=3)throw std::runtime_error("growable list set requires an index and value");
                        const auto at=asInt(a[1]);
                        if(at<0 || static_cast<std::uint64_t>(at)>=it->second.size())
                            throw std::runtime_error("growable list assignment out of bounds");
                        const auto value=a[2];
                        it->second[static_cast<std::size_t>(at)]=value;
                        regs[*i.dest]=value;
                    }else if(i.text=="nq_list_at"){
                        if(a.size()!=2)throw std::runtime_error("growable list index requires one integer");
                        const auto at=asInt(a[1]);
                        if(at<0 || static_cast<std::uint64_t>(at)>=it->second.size())
                            throw std::runtime_error("growable list index out of bounds");
                        regs[*i.dest]=it->second[static_cast<std::size_t>(at)];
                    }else if(i.text=="nq_list_append"){
                        if(a.size()!=2)throw std::runtime_error("growable list append requires one value");
                        if(it->second.size()>=maxGrowingElements)
                            throw std::runtime_error("growable list reached the one-million-element cap");
                        it->second.push_back(a[1]);regs[*i.dest]=std::int64_t{0};
                    }else if(i.text=="nq_list_length"){
                        regs[*i.dest]=static_cast<std::int64_t>(it->second.size());
                    }else{
                        growingIntLists.erase(it);regs[*i.dest]=std::int64_t{0};
                    }
                    break;
                }
                std::string error;if(i.text=="host"||i.text=="abi"){if(a.empty()||!std::holds_alternative<std::string>(a[0]))throw std::runtime_error(i.text+" requires a string service name");std::string service=std::get<std::string>(a[0]);std::vector<NirValue>serviceArgs(a.begin()+1,a.end());std::optional<NirValue>result;if(host_)result=callNoqeriAbi(host_,service,serviceArgs,error);if(!result)result=callNoqeriAbi(defaultNoqeriAbi(),service,serviceArgs,error);if(!result)throw std::runtime_error(error.empty()?"unknown ABI service "+service:error);regs[*i.dest]=*result;break;}std::optional<NirValue>result;if(host_)result=callNoqeriAbi(host_,i.text,a,error);if(!result)result=callNoqeriAbi(defaultNoqeriAbi(),i.text,a,error);if(!result)throw std::runtime_error(error.empty()?"unknown function "+i.text:error);regs[*i.dest]=*result;break;}
            case NirOp::Jump:pc=i.target;continue;
            case NirOp::JumpIfFalse:if(!truthyValue(get(i.args[0]))){pc=i.target;continue;}break;
            case NirOp::Return:return i.args.empty()?NirValue(std::monostate{}):get(i.args[0]);
            case NirOp::Nop:break;
        }
        if(checkedMemory&&i.dest)defined.at(*i.dest)=true;
        ++pc;
    }
    return std::monostate{};
}
} // namespace noe
