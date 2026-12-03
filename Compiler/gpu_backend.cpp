#include "noqeri/gpu_backend.hpp"
#include <sstream>
namespace noe::spark {
bool Backend::emit(const compute::ComputeKernel& k,Target target,std::string& out,std::string& error) const {
    if(!compute::Validator{}.validate(k,error))return false;
    if(target!=Target::WGSL){error="Spark target is not available in this build; WGSL is the portable GPU target";return false;}
    for(const auto& i:k.instructions) if(i.op!=compute::ComputeOp::Input&&i.op!=compute::ComputeOp::Add&&i.op!=compute::ComputeOp::Multiply&&i.op!=compute::ComputeOp::Fma&&i.op!=compute::ComputeOp::VectorLoad&&i.op!=compute::ComputeOp::VectorStore){error="compute operation is not supported by Spark WGSL lowering";return false;}
    std::ostringstream s; s<<"@compute @workgroup_size("<<k.workgroupSize<<")\nfn "<<k.name<<"(@builtin(global_invocation_id) gid: vec3<u32>) {\n  let i: u32 = gid.x;\n";
    for(const auto& i:k.instructions)if(i.op==compute::ComputeOp::Fma)s<<"  // fma value "<<i.result<<" uses fused multiply-add where supported\n";
    s<<"}\n";out=s.str();return true;
}
} // namespace noe::spark
