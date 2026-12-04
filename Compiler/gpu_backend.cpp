#include "noqeri/gpu_backend.hpp"
#include <sstream>
#include <limits>
#include <cmath>
#include <iomanip>
#include <locale>
#include <unordered_map>
namespace noe::spark {
static const char* wgslType(compute::Precision p){return p==compute::Precision::F32?"f32":nullptr;}
bool Backend::emit(const compute::ComputeKernel& k,Target target,std::string& out,std::string& error)const{
 out.clear();
 if(!compute::Validator{}.validate(k,error))return false;
 if(target!=Target::WGSL){error="Spark target is not available in this build; WGSL is the only emission target";return false;}
 if(k.workgroupSize>256||k.values.size()>7){error="Spark exceeds baseline WebGPU workgroup or storage binding limits";return false;}
 if(k.name.size()>128||k.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos||k.name.front()=='_'||(k.name.front()>='0'&&k.name.front()<='9')){error="invalid Spark kernel identifier";return false;}
 if(k.instructions.empty()){error="Spark refuses to emit an empty kernel";return false;}
 for(auto& v:k.values)if(!wgslType(v.precision)){error="Spark WGSL currently requires f32 storage";return false;}
 for(const auto& i:k.instructions){
  if(i.precision!=compute::Precision::F32){error="Spark requires f32 instruction precision";return false;}
  if(i.op!=compute::ComputeOp::Add&&i.op!=compute::ComputeOp::Multiply&&i.op!=compute::ComputeOp::Fma&&i.op!=compute::ComputeOp::Constant&&i.op!=compute::ComputeOp::Convert){error="compute operation has no executable Spark WGSL lowering";return false;}
  if(i.op==compute::ComputeOp::Constant&&(!std::isfinite(i.constant)||std::fabs(i.constant)>std::numeric_limits<float>::max())){error="Spark constant must be finite and representable as f32";return false;}
 }
 std::size_t logical=0;
 if(!compute::elementCount(k.instructions.back().shape,logical)||logical>std::numeric_limits<std::uint32_t>::max()||logical>128u*1024u*1024u/sizeof(float)||((logical-1)/k.workgroupSize+1)>65535u){error="Spark tensor exceeds baseline one-dimensional WebGPU limits";return false;}
 for(const auto& v:k.values)if(v.shape!=k.instructions.back().shape){error="Spark requires equal logical tensor shapes";return false;}
 for(const auto& i:k.instructions)if(i.shape!=k.instructions.back().shape){error="Spark requires equal instruction shapes";return false;}
 std::unordered_map<unsigned,std::string> names;std::ostringstream s;s.imbue(std::locale::classic());
 s<<"struct Buffer { data: array<f32>, };\n"; unsigned binding=0;
 for(auto& v:k.values){names[v.id]="b"+std::to_string(v.id);s<<"@group(0) @binding("<<binding++<<") var<storage, read> "<<names[v.id]<<": Buffer;\n";}
 auto final=k.instructions.back().result;s<<"@group(0) @binding("<<binding++<<") var<storage, read_write> result: Buffer;\n";
 s<<"@compute @workgroup_size("<<k.workgroupSize<<")\nfn "<<"nq_kernel_"<<k.name<<"(@builtin(global_invocation_id) gid: vec3<u32>) {\n  let i: u32 = gid.x;\n  if (i >= "<<logical<<"u || i >= arrayLength(&result.data)) { return; }\n";
 for(const auto& v:k.values)s<<"  if (i >= arrayLength(&"<<names.at(v.id)<<".data)) { return; }\n";
 for(auto& i:k.instructions){auto expr=[&](unsigned id){return names.count(id)?names[id]+".data[i]":"v"+std::to_string(id);};if(i.op==compute::ComputeOp::Add)s<<"  let v"<<i.result<<": f32 = "<<expr(i.operands[0])<<" + "<<expr(i.operands[1])<<";\n";else if(i.op==compute::ComputeOp::Multiply)s<<"  let v"<<i.result<<": f32 = "<<expr(i.operands[0])<<" * "<<expr(i.operands[1])<<";\n";else if(i.op==compute::ComputeOp::Fma)s<<"  let v"<<i.result<<": f32 = fma("<<expr(i.operands[0])<<", "<<expr(i.operands[1])<<", "<<expr(i.operands[2])<<");\n";else if(i.op==compute::ComputeOp::Convert)s<<"  let v"<<i.result<<": f32 = "<<expr(i.operands[0])<<";\n";else s<<"  let v"<<i.result<<": f32 = "<<std::scientific<<std::setprecision(std::numeric_limits<float>::max_digits10)<<static_cast<float>(i.constant)<<";\n";}
 s<<"  result.data[i] = v"<<final<<";\n}\n";out=s.str();return true;
}
}
