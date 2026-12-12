#include "noqeri/wasm_backend.hpp"

#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace noe {
namespace {

using Bytes = std::vector<unsigned char>;

void uleb(Bytes& out, std::uint32_t value) {
    do {
        unsigned char byte = static_cast<unsigned char>(value & 0x7fU);
        value >>= 7;
        if (value) byte |= 0x80U;
        out.push_back(byte);
    } while (value);
}

void sleb(Bytes& out, std::int64_t value) {
    bool more = true;
    while (more) {
        unsigned char byte = static_cast<unsigned char>(value & 0x7f);
        const bool sign = (byte & 0x40U) != 0;
        value >>= 7;
        more = !((value == 0 && !sign) || (value == -1 && sign));
        if (more) byte |= 0x80U;
        out.push_back(byte);
    }
}

void name(Bytes& out, const std::string& value) {
    uleb(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

enum class ValType : unsigned char { I32 = 0x7f, I64 = 0x7e, F64 = 0x7c };

std::optional<ValType> wasmType(const Type& type) {
    switch (type.kind) {
        case TypeKind::Bool:
        case TypeKind::I8: case TypeKind::I16: case TypeKind::I32:
        case TypeKind::U8: case TypeKind::U16: case TypeKind::U32:
            return ValType::I32;
        case TypeKind::I64: case TypeKind::U64: case TypeKind::Int:
            return ValType::I64;
        case TypeKind::Isize: case TypeKind::Usize: case TypeKind::Pointer:
            return ValType::I32; // wasm32 data model
        case TypeKind::Float: return ValType::F64;
        default: return std::nullopt;
    }
}

bool isUnsigned(TypeKind kind) {
    return kind == TypeKind::U8 || kind == TypeKind::U16 || kind == TypeKind::U32 ||
           kind == TypeKind::U64 || kind == TypeKind::Usize;
}

struct FunctionLayout {
    std::vector<ValType> params;
    std::vector<ValType> locals;
    std::unordered_map<std::string, std::uint32_t> variables;
    std::vector<std::uint32_t> registers;
};

void pushLocal(Bytes& code, std::uint32_t index) {
    code.push_back(0x20); // local.get
    uleb(code, index);
}

void setLocal(Bytes& code, std::uint32_t index) {
    code.push_back(0x21); // local.set
    uleb(code, index);
}

bool addLayout(const NirFunction& fn, FunctionLayout& layout, Diagnostics& d) {
    for (const auto& type : fn.paramTypes) {
        const auto value = wasmType(type);
        if (!value) {
            d.error("NQR-WASM1001", {}, "WASM backend cannot represent parameter type '" + type.name() + "'",
                    "use scalar integers, booleans, floats, or pointers in a WASM export");
            return false;
        }
        layout.params.push_back(*value);
    }
    layout.registers.resize(fn.nextReg);
    for (Reg reg = 0; reg < fn.nextReg; ++reg) {
        Type type;
        if (reg < fn.registerTypes.size()) type = fn.registerTypes[reg];
        const auto value = wasmType(type);
        if (!value) {
            d.error("NQR-WASM1002", {}, "WASM backend cannot represent NIR register r" + std::to_string(reg),
                    "the direct backend currently accepts only scalar NIR registers");
            return false;
        }
        layout.registers[reg] = static_cast<std::uint32_t>(layout.params.size() + layout.locals.size());
        layout.locals.push_back(*value);
    }
    for (std::size_t i = 0; i < fn.params.size() && i < layout.params.size(); ++i)
        layout.variables.emplace(fn.params[i], static_cast<std::uint32_t>(i));
    for (const auto& instruction : fn.code) {
        if (instruction.op != NirOp::Store && instruction.op != NirOp::Load && instruction.op != NirOp::AddressOf)
            continue;
        if (instruction.text.empty()) continue;
        if (layout.variables.count(instruction.text)) continue;
        Type type = instruction.type;
        if (instruction.op == NirOp::Store && !instruction.args.empty() && instruction.args[0] < fn.registerTypes.size())
            type = fn.registerTypes[instruction.args[0]];
        if (instruction.op == NirOp::Load && instruction.type.kind == TypeKind::Unknown) {
            type = Type{};
            type.kind = TypeKind::I64;
        }
        const auto value = wasmType(type);
        if (!value) {
            d.error("NQR-WASM1003", {}, "WASM backend cannot represent local '" + instruction.text + "'",
                    "aggregate locals and address-taking locals require a host memory ABI");
            return false;
        }
        layout.variables.emplace(instruction.text,
            static_cast<std::uint32_t>(layout.params.size() + layout.locals.size()));
        layout.locals.push_back(*value);
    }
    return true;
}

const Type& registerType(const NirFunction& fn, Reg reg) {
    static const Type unknown{};
    return reg < fn.registerTypes.size() ? fn.registerTypes[reg] : unknown;
}

bool emitConst(Bytes& code, const NirInstruction& in, ValType type, Diagnostics& d) {
    if (const auto* value = std::get_if<std::int64_t>(&in.literal)) {
        if (type == ValType::I32) {
            code.push_back(0x41); sleb(code, static_cast<std::int32_t>(*value));
        } else if (type == ValType::I64) {
            code.push_back(0x42); sleb(code, *value);
        } else {
            d.error("NQR-WASM1004", {}, "integer literal cannot initialize an f64 register"); return false;
        }
        return true;
    }
    if (const auto* value = std::get_if<bool>(&in.literal)) {
        if (type != ValType::I32) { d.error("NQR-WASM1005", {}, "boolean literal has a non-integer WASM type"); return false; }
        code.push_back(0x41); sleb(code, *value ? 1 : 0); return true;
    }
    if (const auto* value = std::get_if<double>(&in.literal)) {
        if (type != ValType::F64) { d.error("NQR-WASM1006", {}, "float literal has a non-f64 WASM type"); return false; }
        code.push_back(0x44);
        unsigned char raw[sizeof(double)]; std::memcpy(raw, value, sizeof(raw));
        code.insert(code.end(), raw, raw + sizeof(raw)); return true;
    }
    d.error("NQR-WASM1007", {}, "WASM backend rejects string and opaque constants",
            "use the JS/WASM island ABI for strings until linear-memory lowering is available");
    return false;
}

bool emitBinary(Bytes& code, const NirInstruction& in, ValType type, const NirFunction& fn, Diagnostics& d) {
    if (in.args.size() != 2) { d.error("NQR-WASM1008", {}, "malformed NIR binary instruction"); return false; }
    const bool comparison = in.text == "==" || in.text == "!=" || in.text == "<" || in.text == "<=" ||
                            in.text == ">" || in.text == ">=";
    const TypeKind source = registerType(fn, in.args[0]).kind;
    if (type == ValType::F64) {
        static const std::map<std::string, unsigned char> ops{
            {"+",static_cast<unsigned char>(0xa0)},{"-",static_cast<unsigned char>(0xa1)},
            {"*",static_cast<unsigned char>(0xa2)},{"/",static_cast<unsigned char>(0xa3)},
            {"==",static_cast<unsigned char>(0x61)},{"!=",static_cast<unsigned char>(0x62)},
            {"<",static_cast<unsigned char>(0x63)},{">",static_cast<unsigned char>(0x64)},
            {"<=",static_cast<unsigned char>(0x65)},{">=",static_cast<unsigned char>(0x66)}};
        auto it = ops.find(in.text); if (it == ops.end()) { d.error("NQR-WASM1009", {}, "unsupported f64 operator '" + in.text + "'"); return false; }
        code.push_back(it->second); return true;
    }
    const bool wide = type == ValType::I64;
    const unsigned char base = wide ? 0x7c : 0x6a;
    if (!comparison) {
        std::map<std::string, unsigned char> ops{{"+",base},{"-",static_cast<unsigned char>(base+1)},{"*",static_cast<unsigned char>(base+2)},
            {"/",static_cast<unsigned char>(base+(isUnsigned(source)?4:3))},{"%",static_cast<unsigned char>(base+(isUnsigned(source)?6:5))},{"&",static_cast<unsigned char>(base+7)},
            {"|",static_cast<unsigned char>(base+8)},{"^",static_cast<unsigned char>(base+9)},{"<<",static_cast<unsigned char>(base+10)},
            {">>",static_cast<unsigned char>(base+(isUnsigned(source)?12:11))}};
        if (in.text == "&&") ops["&&"] = static_cast<unsigned char>(base+7);
        if (in.text == "||") ops["||"] = static_cast<unsigned char>(base+8);
        auto it = ops.find(in.text); if (it == ops.end()) { d.error("NQR-WASM1010", {}, "unsupported integer operator '" + in.text + "'"); return false; }
        code.push_back(it->second); return true;
    }
    unsigned char op = 0;
    if (in.text == "==") op = wide ? 0x51 : 0x46;
    else if (in.text == "!=") op = wide ? 0x52 : 0x47;
    else if (in.text == "<") op = wide ? (isUnsigned(source) ? 0x54 : 0x53) : (isUnsigned(source) ? 0x49 : 0x48);
    else if (in.text == ">") op = wide ? (isUnsigned(source) ? 0x56 : 0x55) : (isUnsigned(source) ? 0x4b : 0x4a);
    else if (in.text == "<=") op = wide ? (isUnsigned(source) ? 0x58 : 0x57) : (isUnsigned(source) ? 0x4d : 0x4c);
    else if (in.text == ">=") op = wide ? (isUnsigned(source) ? 0x5a : 0x59) : (isUnsigned(source) ? 0x4f : 0x4e);
    else { d.error("NQR-WASM1011", {}, "unsupported comparison operator '" + in.text + "'"); return false; }
    code.push_back(op); return true;
}

bool emitFunction(const NirFunction& fn, const std::unordered_map<std::string, std::uint32_t>& indices,
                  Bytes& body, Diagnostics& d) {
    FunctionLayout layout;
    if (!addLayout(fn, layout, d)) return false;
    Bytes code;
    auto get = [&](Reg reg) -> bool {
        if (reg >= layout.registers.size()) { d.error("NQR-WASM1012", {}, "NIR register is out of range"); return false; }
        pushLocal(code, layout.registers[reg]); return true;
    };
    auto set = [&](std::optional<Reg> reg) -> bool {
        if (!reg) { d.error("NQR-WASM1013", {}, "value-producing NIR instruction has no destination"); return false; }
        setLocal(code, layout.registers[*reg]); return true;
    };
    for (const auto& in : fn.code) {
        if (in.op == NirOp::Jump || in.op == NirOp::JumpIfFalse) {
            d.error("NQR-WASM1014", {}, "direct WASM backend currently rejects unstructured control flow",
                    "lower this function to the structured WASM control-flow subset before emission"); return false;
        }
        if (in.op == NirOp::Const) {
            if (!in.dest || *in.dest >= layout.registers.size()) return false;
            const auto type = wasmType(registerType(fn, *in.dest));
            if (!type || !emitConst(code, in, *type, d) || !set(in.dest)) return false;
        } else if (in.op == NirOp::Load) {
            const auto it = layout.variables.find(in.text); if (it == layout.variables.end()) { d.error("NQR-WASM1015", {}, "unknown NIR local '" + in.text + "'"); return false; }
            code.push_back(0x20); uleb(code, it->second); if (!set(in.dest)) return false;
        } else if (in.op == NirOp::Store) {
            if (in.args.size() != 1) { d.error("NQR-WASM1016", {}, "malformed NIR store"); return false; }
            if (!get(in.args[0])) return false;
            const auto it = layout.variables.find(in.text);
            if (it == layout.variables.end()) { d.error("NQR-WASM1017", {}, "unknown NIR local '" + in.text + "'"); return false; }
            setLocal(code, it->second);
        } else if (in.op == NirOp::Unary) {
            if (in.args.size() != 1) return false;
            const auto type = wasmType(in.type); if (!type) { d.error("NQR-WASM1018", {}, "unsupported unary result type"); return false; }
            if (in.text == "-") {
                if (*type == ValType::F64) { code.push_back(0x44); double zero=0; unsigned char raw[8]; std::memcpy(raw,&zero,8); code.insert(code.end(),raw,raw+8); }
                else { code.push_back(*type == ValType::I64 ? 0x42 : 0x41); sleb(code,0); }
                if (!get(in.args[0])) return false;
                code.push_back(*type == ValType::F64 ? 0xa1 : (*type == ValType::I64 ? 0x7d : 0x6b));
            } else {
                if (!get(in.args[0])) return false;
                if (in.text == "!") code.push_back(*type == ValType::I64 ? 0x50 : 0x45);
                else if (in.text == "~") { code.push_back(*type == ValType::I64 ? 0x42 : 0x41); sleb(code,-1); code.push_back(*type == ValType::I64 ? 0x85 : 0x73); }
                else { d.error("NQR-WASM1019", {}, "unsupported unary operator '" + in.text + "'"); return false; }
            }
            
            if (!set(in.dest)) return false;
        } else if (in.op == NirOp::Binary) {
            const auto type = wasmType(in.type); const auto operandType = in.args.empty() ? std::optional<ValType>{} : wasmType(registerType(fn,in.args[0])); if (!type || !operandType || in.args.size()!=2 || !get(in.args[0]) || !get(in.args[1]) || !emitBinary(code,in,*operandType,fn,d) || !set(in.dest)) return false;
        } else if (in.op == NirOp::Cast) {
            if (in.args.size()!=1 || !get(in.args[0])) return false;
            const auto from=wasmType(registerType(fn,in.args[0])), to=wasmType(in.type);
            if (!from||!to) { d.error("NQR-WASM1020", {}, "unsupported cast type"); return false; }
            if (*from != *to) { d.error("NQR-WASM1021", {}, "non-identity scalar casts are not yet lowered directly to WASM", "use an explicit scalar type already represented by the target WASM value type"); return false; }
            if (!set(in.dest)) return false;
        } else if (in.op == NirOp::Call) {
            const auto target=indices.find(in.text); if (target==indices.end()) { d.error("NQR-WASM1022", {}, "WASM call target is not a Noqeri function: '"+in.text+"'"); return false; }
            for (const auto arg:in.args) if (!get(arg)) return false;
            code.push_back(0x10); uleb(code,target->second); if (in.dest && !set(in.dest)) return false;
        } else if (in.op == NirOp::Return) {
            if (!in.args.empty() && !get(in.args[0])) return false;
            code.push_back(0x0f);
        } else if (in.op == NirOp::Nop) {
        } else {
            d.error("NQR-WASM1023", {}, "NIR operation is not supported by the direct WASM backend",
                    "memory, aggregate, atomic, exception and host-effect lowering remain explicit follow-up ABI work"); return false;
        }
    }
    code.push_back(0x0b);
    Bytes payload;
    // Locals are encoded as a vector of (run length, value type) groups.  Do
    // not include the parameter locals here; their indices precede this list.
    std::size_t at = 0; std::vector<std::pair<std::size_t, ValType>> groups;
    while (at < layout.locals.size()) {
        const auto type=layout.locals[at]; std::size_t count=0;
        while(at+count<layout.locals.size()&&layout.locals[at+count]==type)++count;
        groups.emplace_back(count,type); at+=count;
    }
    uleb(payload, static_cast<std::uint32_t>(groups.size()));
    for (const auto& [count,type] : groups) { uleb(payload,static_cast<std::uint32_t>(count)); payload.push_back(static_cast<unsigned char>(type)); }
    payload.insert(payload.end(), code.begin(), code.end()); body.clear(); uleb(body, static_cast<std::uint32_t>(payload.size())); body.insert(body.end(), payload.begin(), payload.end()); return true;
}

} // namespace

std::string WasmBackend::emitModule(const NirProgram& program, Diagnostics& diagnostics) const {
    std::vector<const NirFunction*> functions; functions.push_back(&program.entry); for (const auto& fn:program.functions) functions.push_back(&fn);
    std::unordered_map<std::string,std::uint32_t> indices;
    for (std::size_t i=0;i<functions.size();++i) { if (functions[i]->name.empty()) { diagnostics.error("NQR-WASM1024",{},"WASM function has no name"); return {}; } if (!indices.emplace(functions[i]->name,static_cast<std::uint32_t>(i)).second) { diagnostics.error("NQR-WASM1025",{},"duplicate WASM function name '"+functions[i]->name+"'"); return {}; } }
    Bytes types; uleb(types,static_cast<std::uint32_t>(functions.size()));
    for (const auto* fn:functions) { types.push_back(0x60); uleb(types,static_cast<std::uint32_t>(fn->paramTypes.size())); for(const auto& t:fn->paramTypes) { const auto v=wasmType(t); if(!v){ diagnostics.error("NQR-WASM1026",{},"unsupported WASM parameter type"); return {}; } types.push_back(static_cast<unsigned char>(*v)); } const auto r=wasmType(fn->resultType); if(fn->resultType.kind==TypeKind::Void||fn->resultType.kind==TypeKind::Unknown) uleb(types,0); else { if(!r){ diagnostics.error("NQR-WASM1027",{},"unsupported WASM return type"); return {}; } uleb(types,1); types.push_back(static_cast<unsigned char>(*r)); } }
    Bytes module{0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00};
    auto section=[&](unsigned char id,const Bytes& payload){ module.push_back(id); uleb(module,static_cast<std::uint32_t>(payload.size())); module.insert(module.end(),payload.begin(),payload.end()); };
    section(1,types); Bytes function; uleb(function,static_cast<std::uint32_t>(functions.size())); for(std::size_t i=0;i<functions.size();++i) uleb(function,static_cast<std::uint32_t>(i)); section(3,function);
    Bytes exports; std::vector<std::pair<std::string,std::uint32_t>> names; names.emplace_back("noqeri_entry",0); for(std::size_t i=1;i<functions.size();++i) if(functions[i]->isExport) names.emplace_back(functions[i]->abiName.empty()?functions[i]->name:functions[i]->abiName,static_cast<std::uint32_t>(i)); uleb(exports,static_cast<std::uint32_t>(names.size())); for(const auto& [n,i]:names){name(exports,n);exports.push_back(0x00);uleb(exports,i);} section(7,exports);
    Bytes bodies; uleb(bodies,static_cast<std::uint32_t>(functions.size())); for(const auto* fn:functions){Bytes body;if(!emitFunction(*fn,indices,body,diagnostics))return {};bodies.insert(bodies.end(),body.begin(),body.end());} section(10,bodies); return std::string(reinterpret_cast<const char*>(module.data()),module.size());
}

bool WasmBackend::emitModule(const NirProgram& program,const std::filesystem::path& output,Diagnostics& diagnostics) const { const auto bytes=emitModule(program,diagnostics); if(bytes.empty()||diagnostics.hasErrors())return false; std::error_code ec; if(!output.parent_path().empty())std::filesystem::create_directories(output.parent_path(),ec); if(ec){diagnostics.error("NQR-WASM1028",{},"cannot create WASM output directory: "+ec.message());return false;} std::ofstream out(output,std::ios::binary|std::ios::trunc); out.write(bytes.data(),static_cast<std::streamsize>(bytes.size())); if(!out){diagnostics.error("NQR-WASM1029",{},"cannot write WASM output: "+output.string());return false;} return true; }

} // namespace noe
