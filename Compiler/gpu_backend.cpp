#include "noqeri/gpu_backend.hpp"
#include <sstream>
#include <unordered_map>
namespace noe::spark {
static const char* wgslType(compute::Precision p){return p==compute::Precision::F32?"f32":nullptr;}
bool Backend::emit(const compute::ComputeKernel& k,Target target,std::string& out,std::string& error)const{
 if(!compute::Validator{}.validate(k,error))return false;
 if(target!=Target::WGSL){error="Spark target is not available in this build; WGSL is the only executable target";return false;}
 if(k.instructions.empty()){error="Spark refuses to emit an empty kernel";return false;}
 for(auto& v:k.values)if(!wgslType(v.precision)){error="Spark WGSL currently requires f32 storage";return false;}
 for(auto& i:k.instructions)if(i.op!=compute::ComputeOp::Add&&i.op!=compute::ComputeOp::Multiply&&i.op!=compute::ComputeOp::Fma){error="compute operation has no executable Spark WGSL lowering";return false;}
 std::unordered_map<unsigned,std::string> names;std::ostringstream s;
 s<<"struct Buffer { data: array<f32>, };\n"; unsigned binding=0;
 for(auto& v:k.values){names[v.id]="b"+std::to_string(v.id);s<<"@group(0) @binding("<<binding++<<") var<storage, read> "<<names[v.id]<<": Buffer;\n";}
 auto final=k.instructions.back().result;s<<"@group(0) @binding("<<binding++<<") var<storage, read_write> result: Buffer;\n";
 s<<"@compute @workgroup_size("<<k.workgroupSize<<")\nfn "<<k.name<<"(@builtin(global_invocation_id) gid: vec3<u32>) {\n  let i: u32 = gid.x;\n  if (i >= arrayLength(&result.data)) { return; }\n";
 for(auto& i:k.instructions){auto expr=[&](unsigned id){return names.count(id)?names[id]+".data[i]":"v"+std::to_string(id);};if(i.op==compute::ComputeOp::Add)s<<"  let v"<<i.result<<": f32 = "<<expr(i.operands[0])<<" + "<<expr(i.operands[1])<<";\n";else if(i.op==compute::ComputeOp::Multiply)s<<"  let v"<<i.result<<": f32 = "<<expr(i.operands[0])<<" * "<<expr(i.operands[1])<<";\n";else s<<"  let v"<<i.result<<": f32 = fma("<<expr(i.operands[0])<<", "<<expr(i.operands[1])<<", "<<expr(i.operands[2])<<");\n";}
 s<<"  result.data[i] = v"<<final<<";\n}\n";out=s.str();return true;
}
}
