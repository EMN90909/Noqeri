#include "noe.hpp"
#include "shader_backend.hpp"
#include "noqeri/compute_lowering.hpp"
#include "noqeri/gpu_backend.hpp"
#include "noqeri/rev.hpp"
#include "noqeri/wasm_backend.hpp"
#include "noqeri/diagnostic_catalog.inc"
#include <iomanip>
#include <locale>
#include <cmath>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdint>
#if !defined(_WIN32)
#include <unistd.h>
#else
#include <process.h>
#endif
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace noe;

namespace {
class Sha256 {
public:
    Sha256() { reset(); }
    void update(const unsigned char* data, std::size_t len) {
        for (std::size_t i = 0; i < len; ++i) {
            buffer_[bufferLength_++] = data[i];
            if (bufferLength_ == 64) { transform(); bitLength_ += 512; bufferLength_ = 0; }
        }
    }
    std::string finish() {
        std::size_t i = bufferLength_;
        buffer_[i++] = 0x80;
        if (i > 56) { while (i < 64) buffer_[i++] = 0; transform(); i = 0; }
        while (i < 56) buffer_[i++] = 0;
        bitLength_ += static_cast<std::uint64_t>(bufferLength_) * 8;
        for (int j = 7; j >= 0; --j) buffer_[i++] = static_cast<unsigned char>((bitLength_ >> (j * 8)) & 0xff);
        transform();
        std::ostringstream out; out << std::hex << std::setfill('0');
        for (auto word : state_) out << std::setw(8) << word;
        return out.str();
    }
private:
    static std::uint32_t rotr(std::uint32_t x, std::uint32_t n) { return (x >> n) | (x << (32 - n)); }
    void reset() { state_ = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u}; bufferLength_ = 0; bitLength_ = 0; }
    void transform() {
        static constexpr std::array<std::uint32_t,64> k = {0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
        std::uint32_t w[64]{};
        for (std::size_t i = 0; i < 16; ++i) w[i] = (static_cast<std::uint32_t>(buffer_[i*4])<<24) | (static_cast<std::uint32_t>(buffer_[i*4+1])<<16) | (static_cast<std::uint32_t>(buffer_[i*4+2])<<8) | buffer_[i*4+3];
        for (std::size_t i = 16; i < 64; ++i) { auto s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3); auto s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10); w[i]=w[i-16]+s0+w[i-7]+s1; }
        auto a=state_[0],b=state_[1],c=state_[2],d=state_[3],e=state_[4],f=state_[5],g=state_[6],h=state_[7];
        for (std::size_t i=0;i<64;++i) { auto s1=rotr(e,6)^rotr(e,11)^rotr(e,25); auto ch=(e&f)^((~e)&g); auto t1=h+s1+ch+k[i]+w[i]; auto s0=rotr(a,2)^rotr(a,13)^rotr(a,22); auto maj=(a&b)^(a&c)^(b&c); auto t2=s0+maj; h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2; }
        state_[0]+=a;state_[1]+=b;state_[2]+=c;state_[3]+=d;state_[4]+=e;state_[5]+=f;state_[6]+=g;state_[7]+=h;
    }
    std::array<std::uint32_t,8> state_{}; std::array<unsigned char,64> buffer_{}; std::size_t bufferLength_=0; std::uint64_t bitLength_=0;
};

std::string sha256Hex(const std::string& value) { Sha256 sha; sha.update(reinterpret_cast<const unsigned char*>(value.data()), value.size()); return sha.finish(); }

std::string nativeTarget() {
    const char* arch=nullptr;
#if defined(_M_ARM64)||defined(__aarch64__)
    arch="aarch64";
#elif defined(_M_ARM)||defined(__arm__)
    arch="armv7";
#elif defined(_M_IX86)||defined(__i386__)
    arch="i686";
#elif defined(_M_X64)||defined(__x86_64__)
    arch="x86_64";
#elif defined(__riscv) && __riscv_xlen == 64
    arch="riscv64";
#endif
    if(!arch)return NOQERI_DEFAULT_TARGET;
    const std::string a(arch);
#if defined(__MINGW32__)
    return a+"-w64-windows-gnu";
#elif defined(_WIN32)
    return a+"-pc-windows-msvc";
#elif defined(__ANDROID__)
    return a+"-linux-android";
#elif defined(__APPLE__)
    return a+"-apple-darwin";
#elif defined(__FreeBSD__)
    return a+"-unknown-freebsd";
#elif defined(__OpenBSD__)
    return a+"-unknown-openbsd";
#elif defined(__NetBSD__)
    return a+"-unknown-netbsd";
#elif defined(__linux__)
#if defined(__arm__) && !defined(__ARM_PCS_VFP)
    return a+"-unknown-linux-gnueabi";
#elif defined(__arm__)
    return a+"-unknown-linux-gnueabihf";
#else
    return a+"-unknown-linux-gnu";
#endif
#else
    (void)a;
    return NOQERI_DEFAULT_TARGET;
#endif
}
void usage() {
    std::cout << "noqeri " << NOQERI_COMPILER_VERSION << "\nusage: noqeri <command> [options]\n\n"
              << "  new <name> [dir] [--web]         create a Noqeri project (add --web for CoC web layout)\n"
              << "  gen <resource|model|route|migration> <Name> [field:type ...]  scaffold web artifacts\n"
              << "  lex <file>                        print lexer tokens\n"
              << "  check [file] [-O...] [--json|--format=json|nqon] show errors in text, JSON, or NQON\n"
              << "  rev <record|replay|inspect|verify|diff|fork|effect-schema|gantry-run> ... Replayable Effect Virtualization\n"
              << "  explain <CODE> [--format=json|nqon] explain a diagnostic rule, cause, and fix\n"
              << "  nir [file] [-O...]                lower module graph to typed NIR\n"
              << "  compute-wgsl <file> <function> <elements> <out.wgsl>  lift pure float code to Spark f32\n"
              << "  compute-run <file> <function> <elements> <input-csv>...  execute reference f64 kernel\n"
              << "  run [file] [-O...]                execute through reference runtime\n"
              << "  build [file] [assembly] [-O...]   emit target assembly (add --remote for Build cloud)\n"
              << "  build-exe [file] [output] [-O...] compile a host executable via C\n"
              << "  build-lib [file] [lib.so|a] [-O...] compile a native shared or static library via C\n"
              << "  build flags: --dev --release --target native --embed=<file> --thinlto -j <N> --time-passes\n"
              << "  pkg pack|publish|add|install|resolve|vendor|audit ...  native registry package tools\n"
              << "  emit-c [file] [out.c] [-O...]     emit checked portable C11 for native compilation\n"
              << "  nqri [file] [module.nqri]          emit portable NQRI module\n"
              << "  wasm [file] [module.wasm]          emit direct scalar NIR-to-WASM module\n"
              << "  bootstrap-seed <file.noqeri> [out] emit trusted Stage-1 NQRI seed\n"
              << "  web [file] [module.mjs]            emit checked browser ES module\n"
              << "  ai train|predict|agent ...          offline CPU training and bounded agent tools\n"
              << "  web compile <app-dir> <binary>     compile JS-free full-stack native executable\n"
              << "  web build <app-dir> <output>       emit static HTML/CSS routes\n"
              << "  web frontend <app-dir> <output>    short static frontend build\n"
              << "  web build-app <app> <output>       emit an application frontend bundle\n"
              << "  web serve-app <app-dir> [port]     launch native form/action server (local only)\n"
              << "  web app <file.noqeri> [port]       short full-stack app command\n"
              << "  web backend <file.noqeri> [port]   short backend command\n"
              << "  web drivers                       inspect native database adapter availability\n"
              << "  shader [file] [out.wgsl] --stage=compute|fragment|vertex  emit WebGPU WGSL\n"
              << "  db <script.nqd> [data.nqdb]       legacy NoqeriDB compatibility (not NoeSQL)\n"
              << "  sql <NoeSQL-command> [args...]    use canonical native NoeSQL engine (NOESQL_BIN)\n"
              << "  stress [dir] [--full]             stress-test compiler, libraries and NoqeriDB\n"
              << "  assemble <asm> <object> [target]  run assembler adapter without a shell\n"
              << "  link <output> <object...>          link objects; add --static for Loom single-binary output\n"
              << "  targets                           list compiler target contracts\n"
              << "  toolchain                         show Etch/Leash/Loom/LLVM capabilities\n"
              << "  format <file> [--style=compact|readable|preserve] [--check] canonical-format source\n"
              << "  manifest [file]                   read project.nqon\n"
              << "  lock [file]                       generate content-addressed noqeri.lock\n"
              << "  audit [dir]                       verify lock integrity and review capabilities\n"
              << "  test [dir] [--checked]            compile and run .noqeri tests\n"
              << "  doctor [dir]                      verify repository health\n"
              << "  release-check [dir]               repository production checks\n"
              << "  lsp                               run JSON-RPC language server\n\n"
              << "optimization: -O0 -O1 -O2 -O3 -Os -Oz\n"
              << "backend flags: --backend=llvm|c --isa=generic|sse4.2|avx2|avx512|neon --thinlto --static|--dynamic\n"
              << "safety: --safe requires explicit unsafe blocks; --unsafe retains legacy trusted mode\n";
}

std::optional<OptimizationLevel> parseOptimization(const std::string& arg) {
    if (arg == "-O0") return OptimizationLevel::O0;
    if (arg == "-O1") return OptimizationLevel::O1;
    if (arg == "-O2") return OptimizationLevel::O2;
    if (arg == "-O3") return OptimizationLevel::O3;
    if (arg == "-Os") return OptimizationLevel::Os;
    if (arg == "-Oz") return OptimizationLevel::Oz;
    return std::nullopt;
}

CompileOptions optionsFromArgs(int argc, char** argv, const std::string& target) {
    CompileOptions options;
    options.target = target.empty() ? NOQERI_DEFAULT_TARGET : target;
    if(argc>=2&&std::string(argv[1])=="check")options.optimization=OptimizationLevel::O0;
    // Loom is the default for host executables. Library/object/assembly
    // emission remains dynamic-neutral and can still be selected explicitly.
    if (argc >= 2 && std::string(argv[1]) == "build-exe") options.staticLink = true;
    for (int i = 2; i < argc; ++i) {
        if (auto level = parseOptimization(argv[i])) options.optimization = *level;
        else if (std::string(argv[i]) == "--dev") { options.optimization=OptimizationLevel::O0; options.release=false; options.thinLto=false; }
        else if (std::string(argv[i]).rfind("--isa=", 0) == 0) options.isa = std::string(argv[i]).substr(6);
        else if (std::string(argv[i])=="--target" && i+1<argc) { options.target=std::string(argv[++i]); if(options.target=="native")options.target=nativeTarget(); }
        else if (std::string(argv[i]).rfind("--target=",0)==0) { options.target=std::string(argv[i]).substr(9); if(options.target=="native")options.target=nativeTarget(); }
        else if (std::string(argv[i]) == "--release") { options.release=true; options.optimization=OptimizationLevel::O3; options.thinLto=true; }
        else if (std::string(argv[i]).rfind("--embed=",0)==0) options.embeddedAssets.emplace_back(std::string(argv[i]).substr(8));
        else if (std::string(argv[i])=="--embed" && i+1<argc) options.embeddedAssets.emplace_back(argv[++i]);
        else if (std::string(argv[i]) == "--thinlto") options.thinLto = true;
        else if (std::string(argv[i]) == "--static") options.staticLink = true;
        else if (std::string(argv[i]) == "--dynamic") options.staticLink = false;
        else if (std::string(argv[i]) == "--freestanding") options.freestanding = true;
        else if (std::string(argv[i]) == "--visibility=hidden") options.visibilityHidden = true;
        else if (std::string(argv[i]).rfind("--linker-script=", 0) == 0) options.linkerScript = std::string(argv[i]).substr(16);
        else if (std::string(argv[i]) == "--linker-script" && i + 1 < argc) options.linkerScript = argv[++i];
        else if (std::string(argv[i]).rfind("--map=", 0) == 0) options.mapFile = std::string(argv[i]).substr(6);
        else if (std::string(argv[i]) == "--map" && i + 1 < argc) options.mapFile = argv[++i];
        else if (std::string(argv[i]).rfind("--libc=", 0) == 0) {
            const auto libc = std::string(argv[i]).substr(7);
#if defined(_WIN32)
            _putenv_s("NOQERI_LIBC", libc.c_str());
#else
            setenv("NOQERI_LIBC", libc.c_str(), 1);
#endif
        }
        else if (std::string(argv[i]) == "--safe") options.allowUnsafe = false;
        else if (std::string(argv[i]) == "--unsafe") options.allowUnsafe = true;
        else if (std::string(argv[i]) == "--time-passes") options.timePasses = true;
        else if (std::string(argv[i]) == "--no-parallel") { options.parallel = false; options.jobs = 1; }
        else if (std::string(argv[i]).rfind("--jobs=", 0) == 0) {
            options.jobs = static_cast<std::size_t>(std::max(0, std::atoi(std::string(argv[i]).substr(7).c_str())));
            if (options.jobs == 1) options.parallel = false;
        }
        else if ((std::string(argv[i]) == "-j" || std::string(argv[i]) == "--jobs") && i + 1 < argc) {
            options.jobs = static_cast<std::size_t>(std::max(0, std::atoi(argv[++i])));
            if (options.jobs == 1) options.parallel = false;
        }
        else if (std::string(argv[i]).rfind("-j", 0) == 0 && std::string(argv[i]).size() > 2 && std::isdigit(static_cast<unsigned char>(argv[i][2]))) {
            options.jobs = static_cast<std::size_t>(std::max(0, std::atoi(argv[i] + 2)));
            if (options.jobs == 1) options.parallel = false;
        }
    }
    return options;
}

struct SourceSelection {
    std::filesystem::path source;
    std::string projectName;
    std::string target = NOQERI_DEFAULT_TARGET;
};

std::string trimStr(std::string s) {
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

std::string mapCOrZigType(std::string raw, bool forReturn) {
    raw = trimStr(raw);
    if (raw.empty() || raw == "void") return forReturn ? "" : "u8";
    // Strip leading qualifiers
    auto stripPrefix = [&](const std::string& p) {
        if (raw.rfind(p, 0) == 0) raw = trimStr(raw.substr(p.size()));
    };
    stripPrefix("const ");
    stripPrefix("struct ");
    stripPrefix("enum ");
    stripPrefix("volatile ");
    // Zig slice/many-item/c-pointer
    if (raw.rfind("[*c]", 0) == 0) {
        std::string inner = trimStr(raw.substr(4));
        if (inner.rfind("const ", 0) == 0) inner = trimStr(inner.substr(6));
        return "*" + mapCOrZigType(inner, false);
    }
    if (raw.rfind("[*]", 0) == 0) {
        std::string inner = trimStr(raw.substr(3));
        if (inner.rfind("const ", 0) == 0) inner = trimStr(inner.substr(6));
        return "*" + mapCOrZigType(inner, false);
    }
    if (!raw.empty() && raw[0] == '*') {
        std::string inner = trimStr(raw.substr(1));
        if (inner.rfind("const ", 0) == 0) inner = trimStr(inner.substr(6));
        if (inner == "u8" || inner == "void" || inner == "anyopaque") return "*u8";
        return "*" + mapCOrZigType(inner, false);
    }
    if (!raw.empty() && raw.back() == '*') {
        std::string base = trimStr(raw.substr(0, raw.size() - 1));
        stripPrefix("const ");
        if (base == "char") return "string";
        if (base == "void") return "*u8";
        return "*" + mapCOrZigType(base, false);
    }
    if (raw == "bool") return "bool";
    if (raw == "i8" || raw == "int8_t" || raw == "signed char") return "i8";
    if (raw == "u8" || raw == "uint8_t" || raw == "unsigned char" || raw == "char") return "u8";
    if (raw == "i16" || raw == "int16_t" || raw == "short") return "i16";
    if (raw == "u16" || raw == "uint16_t" || raw == "unsigned short") return "u16";
    if (raw == "i32" || raw == "int32_t" || raw == "int") return "i32";
    if (raw == "u32" || raw == "uint32_t" || raw == "unsigned int" || raw == "unsigned") return "u32";
    if (raw == "i64" || raw == "int64_t" || raw == "long long" || raw == "long" || raw == "ssize_t" || raw == "intptr_t") return "i64";
    if (raw == "u64" || raw == "uint64_t" || raw == "unsigned long long" || raw == "unsigned long" || raw == "uintptr_t") return "u64";
    if (raw == "usize" || raw == "size_t") return "usize";
    if (raw == "isize" || raw == "ptrdiff_t") return "isize";
    if (raw == "f32" || raw == "float") return "f32";
    if (raw == "f64" || raw == "double") return "float";
    return "*u8";
}

int runBindgen(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: noqeri bindgen <header.h|hpp|zig> [-o <out.noqeri>]\n";
        return 2;
    }
    std::filesystem::path inputPath = argv[2];
    std::filesystem::path outPath;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) outPath = argv[++i];
        else if (arg.rfind("--out=", 0) == 0) outPath = arg.substr(6);
    }
    std::ifstream in(inputPath, std::ios::binary);
    if (!in) {
        std::cerr << "NQR-K5130: cannot open header/source for bindgen: " << inputPath << "\n";
        return 1;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string content = ss.str();

    // Strip /* ... */ and // ... comments
    content = std::regex_replace(content, std::regex("/\\*[^*]*\\*+(?:[^/*][^*]*\\*+)*/"), " ");
    content = std::regex_replace(content, std::regex("//[^\n]*"), "");

    std::ostringstream out;
    out << "// Auto-generated by `noqeri bindgen` from " << inputPath.filename().string() << "\n\n";
    int count = 0;

    if (inputPath.extension() == ".zig") {
        std::regex zigRe("export\\s+fn\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*\\(([^)]*)\\)\\s*([^\\{\\n]+)");
        auto it = std::sregex_iterator(content.begin(), content.end(), zigRe);
        auto end = std::sregex_iterator();
        for (; it != end; ++it) {
            const std::string fnName = (*it)[1].str();
            const std::string paramsStr = trimStr((*it)[2].str());
            const std::string retRaw = trimStr((*it)[3].str());
            const std::string retMapped = mapCOrZigType(retRaw, true);
            out << "@abi(\"C\") extern function " << fnName << "(";
            if (!paramsStr.empty()) {
                std::stringstream ps(paramsStr);
                std::string item;
                bool first = true;
                int idx = 0;
                while (std::getline(ps, item, ',')) {
                    item = trimStr(item);
                    if (item.empty()) continue;
                    auto colon = item.find(':');
                    std::string pname = colon != std::string::npos ? trimStr(item.substr(0, colon)) : ("arg" + std::to_string(idx));
                    std::string ptype = colon != std::string::npos ? trimStr(item.substr(colon + 1)) : item;
                    if (!first) out << ", ";
                    out << pname << ": " << mapCOrZigType(ptype, false);
                    first = false;
                    ++idx;
                }
            }
            out << ")";
            if (!retMapped.empty()) out << ": " << retMapped;
            out << "\n";
            ++count;
        }
    } else {
        // Strip preprocessor directives and extern "C" wrappers
        content = std::regex_replace(content, std::regex("#[^\n]*"), "");
        content = std::regex_replace(content, std::regex("extern\\s+\"C\"\\s*\\{"), "");
        std::regex cRe("([A-Za-z_][A-Za-z0-9_\\s\\*]+?)\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*\\(([^;{}]*)\\)\\s*;");
        auto it = std::sregex_iterator(content.begin(), content.end(), cRe);
        auto end = std::sregex_iterator();
        for (; it != end; ++it) {
            std::string retRaw = trimStr((*it)[1].str());
            if (retRaw.rfind("typedef", 0) == 0 || retRaw.rfind("return", 0) == 0) continue;
            const std::string fnName = (*it)[2].str();
            const std::string paramsStr = trimStr((*it)[3].str());
            const std::string retMapped = mapCOrZigType(retRaw, true);
            out << "@abi(\"C\") extern function " << fnName << "(";
            if (!paramsStr.empty() && paramsStr != "void") {
                std::stringstream ps(paramsStr);
                std::string item;
                bool first = true;
                int idx = 0;
                while (std::getline(ps, item, ',')) {
                    item = trimStr(item);
                    if (item.empty() || item == "...") continue;
                    // Split last identifier if present after type or '*'
                    std::string ptype = item;
                    std::string pname = "arg" + std::to_string(idx);
                    auto lastSpace = item.find_last_of(" \t*");
                    if (lastSpace != std::string::npos && lastSpace + 1 < item.size()) {
                        std::string tail = trimStr(item.substr(lastSpace + 1));
                        if (!tail.empty() && (std::isalpha(static_cast<unsigned char>(tail[0])) || tail[0] == '_') &&
                            tail != "int" && tail != "char" && tail != "long" && tail != "short" && tail != "void" &&
                            tail != "float" && tail != "double" && tail != "size_t" && tail != "bool" &&
                            tail.find("_t") == std::string::npos) {
                            pname = tail;
                            ptype = trimStr(item.substr(0, lastSpace + 1));
                        }
                    }
                    if (!first) out << ", ";
                    out << pname << ": " << mapCOrZigType(ptype, false);
                    first = false;
                    ++idx;
                }
            }
            out << ")";
            if (!retMapped.empty()) out << ": " << retMapped;
            out << "\n";
            ++count;
        }
    }

    if (!outPath.empty()) {
        std::ofstream fout(outPath, std::ios::binary | std::ios::trunc);
        if (!fout) {
            std::cerr << "NQR-K5131: cannot write bindgen output: " << outPath << "\n";
            return 1;
        }
        fout << out.str();
        std::cout << "generated " << count << " @abi(\"C\") bindings -> " << outPath << "\n";
    } else {
        std::cout << out.str();
    }
    return 0;
}

void collectManifestNative(const std::filesystem::path& sourcePath,
                           std::vector<std::string>& extraCInputs,
                           std::vector<std::string>& extraLinkLibs,
                           std::vector<std::string>& extraLinkDirs,
                           std::vector<std::string>& extraIncludeDirs) {
    std::filesystem::path manifestPath;
    {
        auto parent = std::filesystem::absolute(sourcePath).parent_path();
        while (!parent.empty()) {
            if (std::filesystem::exists(parent / "project.nqon")) {
                manifestPath = parent / "project.nqon";
                break;
            }
            if (parent == parent.parent_path()) break;
            parent = parent.parent_path();
        }
    }
    if (manifestPath.empty() && std::filesystem::exists("project.nqon")) manifestPath = "project.nqon";
    if (manifestPath.empty()) return;
    Diagnostics d;
    auto manifest = PackageManager{}.loadManifest(manifestPath, d);
    if (!manifest) return;
    const auto baseDir = std::filesystem::absolute(manifestPath).parent_path();
    for (const auto& src : manifest->native.sources) {
        std::filesystem::path p(src);
        extraCInputs.push_back((p.is_relative() ? (baseDir / p) : p).string());
    }
    for (const auto& inc : manifest->native.include) {
        std::filesystem::path p(inc);
        extraIncludeDirs.push_back("-I" + (p.is_relative() ? (baseDir / p) : p).string());
    }
    for (const auto& ldir : manifest->native.libDirs) {
        std::filesystem::path p(ldir);
        extraLinkDirs.push_back("-L" + (p.is_relative() ? (baseDir / p) : p).string());
    }
    for (const auto& lib : manifest->native.libs) {
        if (lib.rfind("-l", 0) == 0) extraLinkLibs.push_back(lib);
        else extraLinkLibs.push_back("-l" + lib);
    }
}

std::filesystem::path defaultProjectManifest() {
    if (std::filesystem::exists("project.nqon")) return "project.nqon";
    return "project.noqeri";
}

std::optional<SourceSelection> selectSource(int argc, char** argv, Diagnostics& d) {
    if (argc >= 3 && argv[2][0] != '-') {
        const std::filesystem::path source = argv[2];
        if (source.extension() != ".noqeri") {
            d.error("NQR-C0003", {}, "Noqeri source files must use the .noqeri extension: " + source.string(),
                    "rename the source file to .noqeri; portable compiled modules use .nqri");
            return std::nullopt;
        }
        return SourceSelection{source, source.stem().string(), NOQERI_DEFAULT_TARGET};
    }
    const auto manifestPath = defaultProjectManifest();
    auto manifest = PackageManager{}.loadManifest(manifestPath, d);
    if (!manifest) return std::nullopt;
    const std::filesystem::path manifestEntry = manifest->entry;
    if (manifestEntry.extension() != ".noqeri") {
        d.error("NQR-P3014", {}, "project entry must use the .noqeri extension: " + manifestEntry.string(),
                "update project.nqon so entry points at a .noqeri source file");
        return std::nullopt;
    }
    return SourceSelection{manifestEntry, manifest->name, manifest->target};
}

bool isIgnoredDirectory(const std::filesystem::path& path) {
    const auto name = path.filename().string();
    return name == ".git" || name == ".github" || name == ".vs" || name == "build" ||
           name.rfind("build", 0) == 0 ||
           name == "out" || name == "dist" || name == "node_modules" || name == ".cache";
}

bool isOrdinaryNoqeriSource(const std::filesystem::path& path) {
    // Shader-only vector/texture programs belong to the GPU target; testing
    // them with the native CPU frontend produces false negatives.
    if(path.parent_path().filename()=="shaders" &&
       path.parent_path().parent_path().filename()=="examples")return false;
    if(path.parent_path().filename()=="selfhost" &&
       path.parent_path().parent_path().filename()=="Compiler")return false;
    const auto file = path.filename().string();
    if (path.extension() != ".noqeri") return false;
    if (file == "project.noqeri") return false;
    // Stashes manifests use the .noqeri suffix for historical compatibility,
    // but contain TOML rather than Noqeri source. They are validated by the
    // package/manifest commands, not by the language source sweep.
    if (file == "package.noqeri") return false;
    if (file == "fuzz.noqeri") return false;
    if (path.parent_path().filename() == "Database" &&
        file.rfind("noesql_", 0) == 0 && file != "noesql_ast.noqeri") return false;
    if (path.parent_path().filename() == "web" && file == "ui.noqeri") return false;
    for (const auto& part : path) {
        const auto s = part.string();
        if (s.rfind("native_web", 0) == 0 || s == "web_realtime" || s == "web_view") return false;
    }
    if ((path.parent_path().filename() == "tests" || path.parent_path().filename() == "web_smoke") &&
        (file.find("invalid") != std::string::npos ||
         file.find("bad") != std::string::npos ||
         file.rfind("noesql_", 0) == 0 ||
         file == "beginner_growable_fixed_array.noqeri")) return false;
    return true;
}

std::string relativeText(const std::filesystem::path& root, const std::filesystem::path& path) {
    std::error_code ec;
    auto rel = std::filesystem::relative(path, root, ec);
    return ec ? path.string() : rel.string();
}

struct StressStats {
    int passed = 0;
    int failed = 0;
};

bool checkFileForStress(const std::filesystem::path& root, const std::filesystem::path& path, bool verbose) {
    CompileOptions options;
    auto result = compileFile(path, options);
    if (result.diagnostics.hasErrors()) {
        std::cout << "fail check " << relativeText(root, path) << "\n";
        result.diagnostics.print(path.string());
        return false;
    }
    if (verbose) std::cout << "ok   check " << relativeText(root, path) << "\n";
    return true;
}

bool runProgramForStress(const std::filesystem::path& root, const std::filesystem::path& path) {
    CompileOptions options;
    auto result = compileFile(path, options);
    if (result.diagnostics.hasErrors()) {
        std::cout << "fail run-check " << relativeText(root, path) << "\n";
        result.diagnostics.print(path.string());
        return false;
    }
    const int code = Interpreter{}.run(result.nir);
    if (code != 0) {
        std::cout << "fail run " << relativeText(root, path) << " exit=" << code << "\n";
        return false;
    }
    std::cout << "ok   run " << relativeText(root, path) << "\n";
    return true;
}

bool runNoqeriDbStress(const std::filesystem::path& root) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = root / ".noqeri-stress-tmp" / ("noqeri-stress-" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    const auto script = dir / "stress.nqd";
    const auto database = dir / "stress.nqdb";
    {
        std::ofstream out(script, std::ios::trunc);
        out << "table users { id: int key, name: text required, active: bool required }\n"
            << "delete users where active = true\n"
            << "insert users { id: 1, name: \"Ada\", active: true }\n"
            << "insert users { id: 2, name: \"Linus\", active: true }\n"
            << "update users set { name: \"Ada Lovelace\" } where id = 1\n"
            << "select users where active = true\n";
    }
    Diagnostics d;
    std::ostringstream output;
    const bool ok = NoqeriDatabase{}.execute(script, database, output, d);
    if (!ok) {
        std::cout << "fail db fresh temp database\n";
        d.print(script.string());
    } else if (output.str().find("Ada Lovelace") == std::string::npos || output.str().find("Linus") == std::string::npos) {
        std::cout << "fail db output missing expected rows\n" << output.str();
    } else {
        std::cout << "ok   db fresh temp database\n";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        return true;
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return false;
}

bool runParserFuzz(const std::filesystem::path& root, int cases) {
    const std::string chars = "(){}[]<>+-*/=abcdefghijklmnopqrstuvwxyz0123456789";
    std::uint64_t rng_state = 0x4E514552ULL ^ 0x9e3779b97f4a7c15ULL;
    auto next_idx = [&]() -> std::size_t {
        rng_state += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = rng_state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return static_cast<std::size_t>((z ^ (z >> 31)) >> 32) % chars.size();
    };
    const auto dir = root / ".noqeri-stress-tmp" / "noqeri-stress-fuzz";
    std::filesystem::create_directories(dir);
    bool ok = true;
    for (int i = 0; i < cases; ++i) {
        std::string text;
        text.reserve(500);
        for (int j = 0; j < 500; ++j) text.push_back(chars[next_idx()]);
        const auto file = dir / ("fuzz-" + std::to_string(i) + ".noqeri");
        { std::ofstream out(file, std::ios::trunc); out << text << "\n"; }
        try {
            CompileOptions options;
            (void)compileFile(file, options);
        } catch (const std::exception& e) {
            std::cout << "fail fuzz case " << i << ": " << e.what() << "\n";
            ok = false;
            break;
        }
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    if (ok) std::cout << "ok   parser fuzz cases=" << cases << "\n";
    return ok;
}

int runStress(int argc, char** argv) {
    std::filesystem::path root = ".";
    bool full = false;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--full") full = true;
        else if (!arg.empty() && arg[0] != '-') root = arg;
    }
    root = std::filesystem::absolute(root);
    const auto started = std::chrono::steady_clock::now();
    StressStats stats;
    auto step = [&](const std::string& name, const auto& fn) {
        const auto before = std::chrono::steady_clock::now();
        bool ok = false;
        try { ok = fn(); }
        catch (const std::exception& e) { std::cout << "fail " << name << ": " << e.what() << "\n"; }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - before).count();
        if (ok) { ++stats.passed; std::cout << "pass " << name << " (" << elapsed << " ms)\n"; }
        else { ++stats.failed; std::cout << "FAIL " << name << " (" << elapsed << " ms)\n"; }
    };

    std::cout << "noqeri stress\nroot=" << root << "\nmode=" << (full ? "full" : "quick") << "\n";

    step("doctor", [&] { return runProductionDoctor(root.string()) == 0; });
    step("audit", [&] { return runSecurityAudit(root.string()) == 0; });
    step("test-directory", [&] { return TestRunner{}.runDirectory((root / "tests").string()) == 0; });
    step("noqeridb-temp", [&] { return runNoqeriDbStress(root); });

    step("source-sweep", [&] {
        int checked = 0;
        for (std::filesystem::recursive_directory_iterator it(root), end; it != end; ++it) {
            const auto& entry = *it;
            if (entry.is_directory() && isIgnoredDirectory(entry.path())) { it.disable_recursion_pending(); continue; }
            if (!entry.is_regular_file() || !isOrdinaryNoqeriSource(entry.path())) continue;
            if (!checkFileForStress(root, entry.path(), false)) return false;
            ++checked;
        }
        std::cout << "ok   checked ordinary .noqeri source files=" << checked << "\n";
        return checked > 0;
    });

    const std::vector<std::filesystem::path> smokePrograms = {
        root / "examples" / "hello.noqeri",
        root / "examples" / "ecosystem_smoke.noqeri",
        root / "Programs" / "selftest.noqeri",
        root / "tests" / "noqeri_library_suite.noqeri",
        root / "tests" / "short_circuit.noqeri"
    };
    step("runtime-smoke", [&] {
        for (const auto& file : smokePrograms) if (!runProgramForStress(root, file)) return false;
        return true;
    });

    step("repeat-check", [&] {
        const int count = full ? 1000 : 100;
        const auto file = root / "examples" / "hello.noqeri";
        for (int i = 0; i < count; ++i) if (!checkFileForStress(root, file, false)) return false;
        std::cout << "ok   repeated hello checks=" << count << "\n";
        return true;
    });

    step("parser-fuzz", [&] { return runParserFuzz(root, full ? 1000 : 100); });

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    std::cout << "\nNoqeri stress summary\n"
              << "passed=" << stats.passed << "\n"
              << "failed=" << stats.failed << "\n"
              << "time-ms=" << elapsed << "\n";
    if (stats.failed == 0) {
        std::cout << "result=ok\n";
        return 0;
    }
    std::cout << "result=failed\n";
    return 1;
}
// Allow a relocated SDK archive and a system-installed SDK to find their
// own Noqeri stdlib without requiring users to set NOQERI_STDLIB_ROOT.
// Explicit user configuration always wins.
void configureInstalledStdlib(const char* invokedAs) {
    const char* explicitRoot = std::getenv("NOQERI_STDLIB_ROOT");
    if (explicitRoot && *explicitRoot) return;

    std::vector<std::filesystem::path> roots;
    if (const char* sdk = std::getenv("NOQERI_SDK_ROOT"); sdk && *sdk)
        roots.emplace_back(std::filesystem::path(sdk) / "share/noqeri/Lib");
    std::filesystem::path executable(invokedAs);
#if defined(__linux__)
    std::error_code ec;
    auto actual = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) executable = actual;
#endif
    if (!executable.has_parent_path()) {
        const char* searchPath = std::getenv("PATH");
        if (searchPath && *searchPath) {
            std::stringstream paths(searchPath);
            std::string directory;
#if defined(_WIN32)
            constexpr char separator = ';';
            const auto executableName = executable.extension() == ".exe"
                ? executable : std::filesystem::path(executable.string() + ".exe");
#else
            constexpr char separator = ':';
            const auto executableName = executable;
#endif
            while (std::getline(paths, directory, separator)) {
                const auto candidate = std::filesystem::path(directory) / executableName;
                if (std::filesystem::is_regular_file(candidate)) {
                    executable = candidate;
                    break;
                }
            }
        }
    }
    const auto exeDir = std::filesystem::absolute(executable).parent_path();
    roots.emplace_back(exeDir / "../share/noqeri/Lib");
    roots.emplace_back(exeDir / "../Lib");
#if !defined(_WIN32)
    roots.emplace_back("/usr/local/share/noqeri/Lib");
    roots.emplace_back("/usr/share/noqeri/Lib");
#endif
    for (const auto& root : roots) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(root / "std/string.noqeri", ec)) continue;
        const std::string path = std::filesystem::weakly_canonical(root, ec).string();
        if (ec || path.empty()) continue;
#if defined(_WIN32)
        (void)_putenv_s("NOQERI_STDLIB_ROOT", path.c_str());
#else
        (void)::setenv("NOQERI_STDLIB_ROOT", path.c_str(), 0);
#endif
        return;
    }
}

}

int main(int argc, char** argv) {
    configureInstalledStdlib(argv[0]);
    if (argc < 2) { usage(); return 0; }
    const std::string cmd = argv[1];
    const bool cloudBuild = cmd == "build" && std::any_of(argv + 2, argv + argc,
        [](const char* arg) { return std::string(arg) == "--remote"; });
    const bool jsonCheck = cmd == "check" && std::any_of(argv + 2, argv + argc,
        [](const char* arg) {
            const std::string flag(arg);
            return flag == "--json" || flag == "--diagnostics=json" || flag == "--format=json";
        });
    const bool nqonCheck = cmd == "check" && std::any_of(argv + 2, argv + argc,
        [](const char* arg) {
            const std::string flag(arg);
            return flag == "--format=nqon";
        });
    if (cmd == "explain") {
        if (argc < 3) { std::cerr << "usage: noqeri explain <CODE> [--format=json|nqon]\n"; return 1; }
        std::string code = argv[2];
        std::string fmt = "text";
        for (int i = 3; i < argc; ++i) {
            std::string flag(argv[i]);
            if (flag == "--json" || flag == "--format=json") fmt = "json";
            else if (flag == "--format=nqon") fmt = "nqon";
            else if (flag == "--format" && i + 1 < argc) fmt = argv[++i];
        }
        code = normalizeDiagnosticCode(std::move(code));
        const DiagnosticCatalogEntry* found = findDiagnosticCatalogEntry(code);
        std::string title = std::string(found ? found->title : kDiagnosticFallbackTitle);
        std::string cause = std::string(found ? found->message : kDiagnosticFallbackMessage);
        std::string repair = std::string(found ? found->help : kDiagnosticFallbackHelp);
        if (fmt == "json") {
            std::cout << "{\"schema_version\":1,\"code\":\"" << code << "\",\"title\":\"" << title
                      << "\",\"cause\":\"" << cause << "\",\"repair\":\"" << repair << "\"}\n";
        } else if (fmt == "nqon") {
            std::cout << "schema_version = 1\ncode = \"" << code << "\"\ntitle = " << title
                      << "\ncause = \"" << cause << "\"\nrepair = \"" << repair << "\"\n";
        } else {
            std::cout << code << " (" << title << ")\n  cause:  " << cause << "\n  repair: " << repair << "\n";
        }
        return 0;
    }
    // Validate check options instead of silently ignoring typos or mistaking
    // flags before the source filename for a project-manifest request.
    if (cmd == "check") {
        int sourceIndex = -1;
        for (int i = 2; i < argc; ++i) {
            const std::string flag(argv[i]);
            if (flag == "--json" || flag == "--diagnostics=json" || flag == "--format=json" || flag == "--format=nqon" ||
                flag == "--unsafe" || flag == "--safe" || flag == "--dev" || flag == "--session" || flag == "--watch" || flag == "--time-passes" || flag == "--no-parallel" ||
                flag.rfind("--jobs=", 0) == 0 || parseOptimization(flag)) continue;
            if ((flag == "-j" || flag == "--jobs") && i + 1 < argc) { ++i; continue; }
            if (flag.rfind("-j", 0) == 0 && flag.size() > 2 && std::isdigit(static_cast<unsigned char>(flag[2]))) continue;
            const bool isSource = !flag.empty() && flag[0] != '-';
            if (isSource && sourceIndex == -1) { sourceIndex = i; continue; }
            Diagnostics diagnostics;
            diagnostics.error("NQR-C0004", {},
                isSource ? "check accepts only one source file" :
                           "unknown check option: " + flag,
                "Use noqeri check app.noqeri [--dev] [--session|--watch] [--json|--format=json|nqon] [-O0|-O1|-O2|-O3|-Os|-Oz] [--time-passes] [--no-parallel] [-j N].");
            if (jsonCheck) {
                std::cout << "{\"schema\":1,\"ok\":false,\"diagnostics\":"
                          << diagnostics.toJson() << "}\n";
            } else if (nqonCheck) {
                std::cout << "schema = 1\nok = false\nerror_count = 1\n";
            } else diagnostics.print("");
            return 2;
        }
        if (sourceIndex > 2) std::swap(argv[2], argv[sourceIndex]);
    }
    const bool nqsvCheck = cmd=="nqsv-check" || (cmd=="check" && argc>=3 && std::filesystem::path(argv[2]).extension()==".nqsv");
    if(nqsvCheck || cmd=="nqsv-convert") {
        const bool converting=cmd=="nqsv-convert";
        if((converting && argc!=6) || (!converting && argc<3) || (cmd=="nqsv-check" && argc!=3)) {
            std::cerr<<"usage: noqeri nqsv-check FILE | noqeri nqsv-convert FROM TO INPUT OUTPUT\n"; return 2;
        }
        const char* root=std::getenv("NOQERI_STDLIB_ROOT");
        const auto module=(root && *root ? std::filesystem::path(root) : std::filesystem::path("Lib")) / "std/nqsv/native_file.noqeri";
        if(!std::filesystem::is_regular_file(module)) { std::cerr<<"NQR-NQSV: native library missing\n"; return 1; }
        auto compiled=compileFile(module);
        if(compiled.diagnostics.hasErrors()) { compiled.diagnostics.print(module.string()); return 1; }
        std::vector<NirValue> args;
        if(converting) {
            const auto sep=[](const std::string& format)->std::int64_t {
                if(format=="nqsv")return 32; if(format=="csv")return 44; if(format=="tsv")return 9; return 0;
            };
            auto from=sep(argv[2]),to=sep(argv[3]);
            if(!from||!to) { std::cerr<<"NQR-NQSV: unsupported format\n"; return 2; }
            if(std::filesystem::path(argv[4])==std::filesystem::path(argv[5])) { std::cerr<<"NQR-NQSV: use distinct output path\n"; return 2; }
            args={std::string(argv[4]),std::string(argv[5]),from,to};
        } else args={std::string(argv[2])};
        const int status=Interpreter{}.runNamedInt(compiled.nir,converting?"nqsv_convert_path":"nqsv_validate_path",args);
        if(jsonCheck) std::cout<<"{\"schema\":1,\"ok\":"<<(status==0?"true":"false")<<",\"diagnostics\":[]}\n";
        else if(status==0) std::cout<<"NQSV "<<(converting?"conversion":"validation")<<" succeeded\n";
        return status;
    }
    if (cmd == "--version" || cmd == "version") {
        std::cout << "noqeri " << NOQERI_COMPILER_VERSION << "\nlanguage=" << NOQERI_LANGUAGE_VERSION
                  << "\nedition=" << NOQERI_EDITION << "\nabi=" << NOQERI_ABI_VERSION
                  << "\ndefault-target=" << NOQERI_DEFAULT_TARGET << "\npackage-format=" << NOQERI_PACKAGE_FORMAT
                  << "\nregistry-protocol=" << NOQERI_REGISTRY_PROTOCOL << "\n";
        return 0;
    }
    // Unified user-facing CLI dispatches the framework subcommands to the
    // native web tool while preserving `web <source.noqeri>` browser NIR
    // output. Never use a shell to build or invoke the executable.
    if (cmd == "web" && argc >= 3) {
        const std::string operation=argv[2];
        if(operation=="compile"||operation=="build"||operation=="build-app"||operation=="build-client"||
           operation=="frontend"||operation=="app"||operation=="backend"||operation=="serve"||
           operation=="serve-app"||operation=="run"||operation=="drivers") {
#if !defined(_WIN32)
            const char* configured=std::getenv("NOQERI_WEB_BIN");
            std::filesystem::path sibling=std::filesystem::absolute(argv[0]).parent_path()/"noqeri-web";
            const std::string executable=configured&&*configured?
                std::string(configured):(std::filesystem::exists(sibling)?sibling.string():std::string("noqeri-web"));
            std::vector<char*> forwarded;
            forwarded.push_back(const_cast<char*>(executable.c_str()));
            for(int i=2;i<argc;++i)forwarded.push_back(argv[i]);
            forwarded.push_back(nullptr);
            ::execvp(executable.c_str(),forwarded.data());
            std::cerr<<"NQR-W7101: native web tool not executable; set NOQERI_WEB_BIN or install noqeri-web\n";
            return 1;
#else
            std::cerr<<"NQR-W7102: native full-stack web mode currently requires POSIX host\n";
            return 2;
#endif
        }
    }
    // Keep AI as an optional native runner: no Python, Node, remote API or
    // ambient shell command needed. Argument forwarding does not invoke a shell.
    if (cmd == "ai") {
#if defined(_WIN32)
        // The MSVC spawn argument encoder does not preserve every control
        // character across its command-line serialization. Fail closed,
        // rather than silently changing an AI prompt or filesystem path.
        for (int i=2; i<argc; ++i) {
            for (const unsigned char* p =
                     reinterpret_cast<const unsigned char*>(argv[i]); *p; ++p) {
                if (*p < 32 || *p == 127) {
                    std::cerr<<"NQR-AI1002: Windows AI CLI arguments may not "
                                "contain control characters; use native APIs "
                                "for multi-line prompts\n";
                    return 2;
                }
            }
        }
#endif
        const char* configured=std::getenv("NOQERI_AI_BIN");
        std::filesystem::path sibling=std::filesystem::absolute(argv[0]).parent_path()
                                       / "noqeri-ai";
#if defined(_WIN32)
        sibling += ".exe";
#endif
        const std::string executable=configured&&*configured?
            std::string(configured):
            (std::filesystem::exists(sibling)?sibling.string():std::string("noqeri-ai"));
        std::vector<char*> forwarded{const_cast<char*>(executable.c_str())};
        for (int i=2;i<argc;++i)forwarded.push_back(argv[i]);
        forwarded.push_back(nullptr);
#if defined(_WIN32)
        const intptr_t rc=_spawnvp(_P_WAIT,executable.c_str(),forwarded.data());
        if(rc>=0){
            if(rc>std::numeric_limits<int>::max())return 1;
            return static_cast<int>(rc);
        }
#else
        ::execvp(executable.c_str(),forwarded.data());
#endif
        std::cerr<<"NQR-AI1000: native AI runner unavailable; install noqeri-ai or set NOQERI_AI_BIN\n";
        return 1;
    }
    // Dispatch package commands to the SDK's native registry executable.
    // The executable uses Noqeri's native bootstrap transport; no Node/JS.
    if (cmd == "pkg" || cmd == "stash" || cmd == "stashes" || cmd == "pack" || cmd == "publish" || cmd == "add" || cmd == "install" || cmd == "vendor") {
        std::filesystem::path packageTool;
        if (const char* explicitTool = std::getenv("NOQERI_PACKAGE_CLI"); explicitTool && *explicitTool)
            packageTool = explicitTool;
        std::filesystem::path executable = argv[0];
#if defined(__linux__)
        std::error_code exeError;
        auto actual = std::filesystem::read_symlink("/proc/self/exe", exeError);
        if (!exeError) executable = actual;
#endif
        if (!executable.has_parent_path()) {
            if (const char* paths = std::getenv("PATH"); paths && *paths) {
                std::stringstream search(paths);
                std::string directory;
#if defined(_WIN32)
                constexpr char separator = ';';
                const std::string exeName = executable.extension() == ".exe" ? executable.string() : executable.string() + ".exe";
#else
                constexpr char separator = ':';
                const std::string exeName = executable.string();
#endif
                while (std::getline(search, directory, separator)) {
                    if (std::filesystem::is_regular_file(std::filesystem::path(directory) / exeName)) {
                        executable = std::filesystem::path(directory) / exeName;
                        break;
                    }
                }
            }
        }
#if defined(_WIN32)
        constexpr const char* cliName = "cli.exe";
        constexpr const char* packageName = "noqeri-pkg.exe";
#else
        constexpr const char* cliName = "cli";
        constexpr const char* packageName = "noqeri-pkg";
#endif
        if (packageTool.empty()) {
            std::vector<std::filesystem::path> candidates{
                std::filesystem::absolute(executable).parent_path() / cliName,
                std::filesystem::absolute(executable).parent_path() / packageName
            };
            if (const char* sdk = std::getenv("NOQERI_SDK_ROOT"); sdk && *sdk) {
                candidates.emplace_back(std::filesystem::path(sdk) / "bin" / cliName);
                candidates.emplace_back(std::filesystem::path(sdk) / "bin" / packageName);
            }
            for (const auto& candidate : candidates) {
                if (std::filesystem::is_regular_file(candidate)) { packageTool = candidate; break; }
            }
        }
        if (packageTool.empty() || !std::filesystem::is_regular_file(packageTool)) {
            std::cerr << "NQR-PKG7001: native Stashes CLI executable missing: reinstall Noqeri SDK\n";
            return 2;
        }
        const std::string program = packageTool.string();
        const std::string operation = (cmd == "pkg" || cmd == "stash" || cmd == "stashes") ? "" : cmd;
        std::vector<char*> forwarded{const_cast<char*>(program.c_str())};
        if (cmd != "pkg") forwarded.push_back(const_cast<char*>(operation.c_str()));
        for (int i = 2; i < argc; ++i) forwarded.push_back(argv[i]);
        forwarded.push_back(nullptr);
#if defined(_WIN32)
        const intptr_t code = _spawnv(_P_WAIT, program.c_str(), forwarded.data());
        if (code != -1) return static_cast<int>(code);
#else
        ::execv(program.c_str(), forwarded.data());
#endif
        std::cerr << "NQR-PKG7002: could not execute native package manager: " << program << "\n";
        return 2;
    }
    if (cmd == "stress" || cmd == "--stress") return runStress(argc, argv);
    if (cmd == "bindgen") return runBindgen(argc, argv);
    if (cmd == "waslor") {
        std::string sub = argc >= 3 ? argv[2] : "status";
        std::string targetPath = ".";
        std::string serverUrl = (std::getenv("WASLOR_URL") && *std::getenv("WASLOR_URL"))
            ? std::getenv("WASLOR_URL") : "https://waslor.noethric.xyz";
        std::string token = (std::getenv("WASLOR_TOKEN") && *std::getenv("WASLOR_TOKEN"))
            ? std::getenv("WASLOR_TOKEN") : "";
        for (int i = 3; i < argc; ++i) {
            std::string a = argv[i];
            if (a.rfind("--url=", 0) == 0) serverUrl = a.substr(6);
            else if (a == "--url" && i + 1 < argc) serverUrl = argv[++i];
            else if (a.rfind("--token=", 0) == 0) token = a.substr(8);
            else if (a == "--token" && i + 1 < argc) token = argv[++i];
            else if (!a.empty() && a[0] != '-') targetPath = a;
        }
        const char* homeEnv = std::getenv("HOME");
        const char* stateEnv = std::getenv("NOQERI_STATE_DIR");
        const std::filesystem::path stateDir = (stateEnv && *stateEnv) ? std::filesystem::path(stateEnv)
            : (std::filesystem::path(homeEnv && *homeEnv ? homeEnv : "/tmp") / ".noqeri");
        std::filesystem::create_directories(stateDir);
        const auto authPath = stateDir / "credentials.nqon";
        if (token.empty() && std::filesystem::is_regular_file(authPath)) {
            std::ifstream in(authPath);
            std::string line;
            while (std::getline(in, line)) {
                if (line.rfind("waslor_token=", 0) == 0) { token = line.substr(13); break; }
                if (line.rfind("token=", 0) == 0 && token.empty()) token = line.substr(6);
            }
        }
        if (sub == "build") {
            if (token.empty()) {
                std::cerr << "NQR-WASLOR401: missing Waslor authentication token. Run `noqeri mcp --login` or set WASLOR_TOKEN.\n";
                return 1;
            }
            const std::string manifest = std::filesystem::is_regular_file(std::filesystem::path(targetPath) / "project.nqon")
                ? (std::filesystem::path(targetPath) / "project.nqon").string()
                : (std::filesystem::is_regular_file(std::filesystem::path(targetPath) / "gantry.nqon")
                    ? (std::filesystem::path(targetPath) / "gantry.nqon").string() : targetPath);
            const std::string cmdLine = "curl -sS -f -X POST -H 'Authorization: Bearer " + token +
                "' -H 'Content-Type: application/json' -d '{\"manifest\":\"" + manifest +
                "\",\"version\":\"0.1.6\"}' '" + serverUrl + "/api/v1/builds'";
            Diagnostics d;
            const auto res = ProcessRunner{}.run("sh", {"-c", cmdLine}, d);
            if (res.exitCode != 0) {
                std::cerr << "NQR-WASLOR502: cloud build request failed against " << serverUrl << "\n";
                return 1;
            }
            return 0;
        }
        std::cout << "waslor: server=" << serverUrl << " authenticated=" << (token.empty() ? "no" : "yes") << "\n";
        return 0;
    }
    if (cmd == "run" && argc >= 3 && std::string(argv[2]) == "prowl") {
        std::string serverUrl = (std::getenv("PROWL_URL") && *std::getenv("PROWL_URL"))
            ? std::getenv("PROWL_URL") : "https://noemcp-tunnel.onrender.com";
        std::string portOpt = "8765";
        for (int i = 3; i < argc; ++i) {
            std::string a = argv[i];
            if (a.rfind("--url=", 0) == 0) serverUrl = a.substr(6);
            else if (a == "--url" && i + 1 < argc) serverUrl = argv[++i];
            else if (a.rfind("--port=", 0) == 0) portOpt = a.substr(7);
            else if (a == "--port" && i + 1 < argc) portOpt = argv[++i];
        }
        const std::string cmdLine = "curl -sS -f -X POST -H 'Content-Type: application/json' -d '{\"port\":" +
            portOpt + ",\"provider\":\"noqeri\"}' '" + serverUrl + "/api/tunnels'";
        Diagnostics d;
        const auto res = ProcessRunner{}.run("sh", {"-c", cmdLine}, d);
        if (res.exitCode != 0) {
            std::cerr << "NQR-PROWL502: failed to trigger Prowl endpoint at " << serverUrl << "\n";
            return 1;
        }
        return 0;
    }
    if (cmd == "mcp") {
        std::string sub = argc >= 3 ? argv[2] : "status";
        if (sub.rfind("--provider", 0) == 0 || sub.rfind("--domain", 0) == 0) sub = "live";
        if (sub == "preview" || sub == "--preview") sub = "live";
        if (sub == "--build" || sub == "build") sub = "live";
        const char* homeEnv = std::getenv("HOME");
        const char* stateEnv = std::getenv("NOQERI_STATE_DIR");
        const std::filesystem::path stateDir = (stateEnv && *stateEnv) ? std::filesystem::path(stateEnv)
            : (std::filesystem::path(homeEnv && *homeEnv ? homeEnv : "/tmp") / ".noqeri");
        std::filesystem::create_directories(stateDir);
        const auto authPath = stateDir / "credentials.nqon";
        const auto statePath = stateDir / "mcp_state.nqon";
        const auto readKv = [](const std::filesystem::path& p, const std::string& k) -> std::string {
            std::ifstream in(p);
            std::string line;
            while (std::getline(in, line)) {
                if (line.rfind(k + "=", 0) == 0) return line.substr(k.size() + 1);
            }
            return "";
        };
        const auto extractJson = [](const std::string& json, const std::string& key) -> std::string {
            std::regex re("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
            std::smatch m;
            return std::regex_search(json, m, re) ? m[1].str() : "";
        };
        const char* walsorEnv = std::getenv("WALSOR_URL");
        const char* prowlEnv = std::getenv("PROWL_URL");
        const char* noemcpEnv = std::getenv("NOEMCP_URL");
        std::string serverUrl = (walsorEnv && *walsorEnv) ? walsorEnv
            : ((prowlEnv && *prowlEnv) ? prowlEnv
            : ((noemcpEnv && *noemcpEnv) ? noemcpEnv : "https://mcp.noqeri.noethric.xyz"));
        std::string domainOpt, providerOpt = "noqeri", userOpt = (std::getenv("USER") && *std::getenv("USER")) ? std::getenv("USER") : "noqeri-dev";
        std::string portOpt = "8765";
        bool insecureTls = false, serveLoop = false;
        int maxPolls = 0;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a.rfind("--url=", 0) == 0) serverUrl = a.substr(6);
            else if (a == "--url" && i + 1 < argc) serverUrl = argv[++i];
            else if (a.rfind("--domain=", 0) == 0) domainOpt = a.substr(9);
            else if (a == "--domain" && i + 1 < argc) domainOpt = argv[++i];
            else if (a.rfind("--provider=", 0) == 0) providerOpt = a.substr(11);
            else if (a == "--provider" && i + 1 < argc) providerOpt = argv[++i];
            else if (a.rfind("--user=", 0) == 0) userOpt = a.substr(7);
            else if (a == "--user" && i + 1 < argc) userOpt = argv[++i];
            else if (a.rfind("--port=", 0) == 0) portOpt = a.substr(7);
            else if (a == "--port" && i + 1 < argc) portOpt = argv[++i];
            else if (a == "--device") {
                // Kept as a compatibility flag. Browser/device authentication is
                // selected by the hosted login endpoint, not by the local CLI.
            }
            else if (a == "--insecure" || a == "-k") insecureTls = true;
            else if (a == "--serve" || a == "--foreground") serveLoop = true;
            else if (a.rfind("--max-polls=", 0) == 0) maxPolls = std::max(0, std::atoi(a.substr(12).c_str()));
        }
        if ((argc >= 5) && (argv[2] == std::string("preview") || argv[2] == std::string("--preview")) && std::string(argv[3]) == "domain") {
            domainOpt = argv[4];
            providerOpt = "noqeri";
        }
        if ((argc >= 6) && (argv[2] == std::string("--build") || argv[2] == std::string("build")) && std::string(argv[3]) == "release" && std::string(argv[4]) == "domain") {
            domainOpt = argv[5];
            providerOpt = "custom";
        }
        while (!serverUrl.empty() && serverUrl.back() == '/') serverUrl.pop_back();
        const auto curlArgs = [&](std::vector<std::string> base) {
            if (insecureTls) base.insert(base.begin(), "-k");
            return base;
        };

        if (sub == "--login" || sub == "login") {
            Diagnostics d;
            std::random_device random;
            const char* alphabet = "0123456789abcdef";
            std::string verifier(64, '0');
            for (char& c : verifier) c = alphabet[random() & 15u];
            const std::string challenge = sha256Hex(verifier);
            const std::string initOut = (stateDir / "auth_init.json").string();
            const auto initialized = ProcessRunner{}.run("curl", curlArgs({"-sS", "-f", "-X", "POST", "-H", "Content-Type: application/json", "-d", "{\"challenge\":\"" + challenge + "\"}", "-o", initOut, serverUrl + "/api/v1/auth/init"}), d);
            std::ifstream initFile(initOut); std::ostringstream initBody; initBody << initFile.rdbuf();
            std::error_code ec; std::filesystem::remove(initOut, ec);
            if (!initialized.launched || initialized.exitCode != 0) {
                std::cerr << "NQR-MCP8006: could not start hosted sign-in with NoeMCP\n";
                return 1;
            }
            const std::string sessionId = extractJson(initBody.str(), "session_id");
            const std::string loginUrl = extractJson(initBody.str(), "login_url");
            if (sessionId.empty() || loginUrl.empty()) {
                std::cerr << "NQR-MCP8007: invalid hosted sign-in response\n";
                return 1;
            }
            std::cout << "Open this URL to sign in:\n" << loginUrl << "\n" << std::flush;
#if defined(_WIN32)
            (void)ProcessRunner{}.run("cmd", {"/c", "start", "", loginUrl}, d);
#elif defined(__APPLE__)
            (void)ProcessRunner{}.run("open", {loginUrl}, d);
#else
            (void)ProcessRunner{}.run("xdg-open", {loginUrl}, d);
#endif
            const std::string pollOut = (stateDir / "auth_poll.json").string();
            for (int attempt = 0; attempt < 150; ++attempt) {
                const auto polled = ProcessRunner{}.run("curl", curlArgs({"-sS", "-f", "-X", "POST", "-H", "Content-Type: application/json", "-d", "{\"session_id\":\"" + sessionId + "\",\"verifier\":\"" + verifier + "\"}", "-o", pollOut, serverUrl + "/api/v1/auth/poll"}), d);
                std::ifstream pollFile(pollOut); std::ostringstream pollBody; pollBody << pollFile.rdbuf();
                std::filesystem::remove(pollOut, ec);
                if (!polled.launched || polled.exitCode != 0) {
                    std::cerr << "NQR-MCP8008: hosted sign-in polling failed\n";
                    return 1;
                }
                const std::string response = pollBody.str();
                const std::string status = extractJson(response, "status");
                if (status == "complete") {
                    const std::string tok = extractJson(response, "token");
                    const std::string email = extractJson(response, "email");
                    const std::string plan = extractJson(response, "plan");
                    if (tok.empty()) {
                        std::cerr << "NQR-MCP8009: hosted sign-in returned no credential\n";
                        return 1;
                    }
                    std::ofstream out(authPath, std::ios::trunc);
                    out << "url=" << serverUrl << "\ntoken=" << tok << "\nemail=" << email << "\nplan=" << plan << "\n";
                    std::cout << "Logged in as " << email << " (" << plan << " plan)\n";
                    return 0;
                }
                if (status != "pending") {
                    std::cerr << "NQR-MCP8010: hosted sign-in ended unexpectedly\n";
                    return 1;
                }
                std::this_thread::sleep_for(std::chrono::seconds(2));
            }
            std::cerr << "NQR-MCP8011: hosted sign-in timed out after 5 minutes\n";
            return 1;
        }
        if (sub == "start") {
            // Local MCP is a real stdio transport; do not advertise an HTTP listener
            // that has not been started.
#if defined(_WIN32)
            const char* mcpName = "noqeri-mcp.exe";
            constexpr char separator = ';';
#else
            const char* mcpName = "noqeri-mcp";
            constexpr char separator = ':';
#endif
            std::filesystem::path executable(argv[0]);
#if defined(__linux__)
            std::error_code exeError;
            auto actual = std::filesystem::read_symlink("/proc/self/exe", exeError);
            if (!exeError) executable = actual;
#endif
            std::vector<std::filesystem::path> candidates{
                std::filesystem::absolute(executable).parent_path() / mcpName
            };
            if (const char* sdk = std::getenv("NOQERI_SDK_ROOT"); sdk && *sdk)
                candidates.emplace_back(std::filesystem::path(sdk) / "bin" / mcpName);
            if (const char* paths = std::getenv("PATH"); paths && *paths) {
                std::stringstream search(paths);
                std::string directory;
                while (std::getline(search, directory, separator))
                    candidates.emplace_back(std::filesystem::path(directory) / mcpName);
            }
            for (const auto& candidate : candidates) {
                if (!std::filesystem::is_regular_file(candidate)) continue;
                const std::string program = std::filesystem::absolute(candidate).string();
                char* forwarded[] = {const_cast<char*>(program.c_str()), nullptr};
#if defined(_WIN32)
                const intptr_t code = _spawnv(_P_WAIT, program.c_str(), forwarded);
                if (code != -1) return static_cast<int>(code);
#else
                ::execv(program.c_str(), forwarded);
#endif
                break;
            }
            std::cerr << "NQR-MCP8012: native MCP executable missing or not executable; reinstall SDK\n";
            return 1;
        }
        if (sub == "live") {
            std::string savedTok = readKv(authPath, "token");
            const std::string savedUrl = readKv(authPath, "url");
            if (!savedUrl.empty() && serverUrl == "https://mcp.noqeri.noethric.xyz") serverUrl = savedUrl;
            if (savedTok.empty()) {
                std::cerr << "NQR-MCP8001: authentication required; run `noqeri mcp --login` first\n";
                return 1;
            }
            // Rotate the saved credential before creating a tunnel. This keeps the
            // local SDK session alive across normal use without asking the user to
            // repeat browser sign-in every time the CLI is launched.
            {
                const std::string refreshOut = (stateDir / "auth_refresh.json").string();
                Diagnostics refreshDiagnostics;
                const auto refreshed = ProcessRunner{}.run("curl", curlArgs({"-sS", "-f", "-X", "POST", "-H", "Authorization: Bearer " + savedTok, "-o", refreshOut, serverUrl + "/api/v1/auth/refresh"}), refreshDiagnostics);
                std::ifstream refreshFile(refreshOut); std::ostringstream refreshBody; refreshBody << refreshFile.rdbuf();
                std::error_code refreshEc; std::filesystem::remove(refreshOut, refreshEc);
                if (refreshed.launched && refreshed.exitCode == 0) {
                    const std::string rotated = extractJson(refreshBody.str(), "token");
                    if (!rotated.empty()) {
                        savedTok = rotated;
                        const std::string savedEmail = readKv(authPath, "email");
                        const std::string savedPlan = readKv(authPath, "plan");
                        std::ofstream credentials(authPath, std::ios::trunc);
                        credentials << "url=" << serverUrl << "\ntoken=" << savedTok
                                    << "\nemail=" << savedEmail << "\nplan=" << savedPlan << "\n";
                    }
                } else {
                    std::cerr << "NQR-MCP8002: saved session expired; run `noqeri mcp --login` again\n";
                    return 1;
                }
            }
            const std::string payload = domainOpt.empty()
                ? ("{\"provider\":\"" + providerOpt + "\"}")
                : ("{\"provider\":\"custom\",\"domain\":\"" + domainOpt + "\"}");
            const std::string tmpOut = (stateDir / "tunnel_resp.json").string();
            Diagnostics d;
            const auto res = ProcessRunner{}.run("curl", curlArgs({"-sS", "-f", "-X", "POST",
                "-H", "Authorization: Bearer " + savedTok,
                "-H", "Content-Type: application/json",
                "-d", payload, "-o", tmpOut, serverUrl + "/api/v1/tunnels"}), d);
            std::ifstream in(tmpOut);
            std::ostringstream ss; ss << in.rdbuf();
            std::error_code ec; std::filesystem::remove(tmpOut, ec);
            if (!res.launched || res.exitCode != 0) {
                std::cerr << "NQR-MCP8004: failed to create NoeMCP tunnel at " << serverUrl << "\n";
                return 1;
            }
            const std::string resp = ss.str();
            const std::string tokenId = extractJson(resp, "token_id");
            const std::string endpoint = extractJson(resp, "endpoint_url");
            const std::string expiresAt = extractJson(resp, "expires_at");
            std::ofstream out(statePath, std::ios::trunc);
            out << "mode=live\nserver=" << serverUrl << "\ntoken_id=" << tokenId << "\nendpoint=" << endpoint << "\nexpires_at=" << expiresAt << "\n";
            std::cout << "mode=live\ntoken_id=" << tokenId << "\nendpoint=" << endpoint
                      << "\nbearer_auth=required\nttl_seconds=7200\nrate_limit_rpm=60\nmax_concurrent=4\nidle_timeout_seconds=600\nmax_request_bytes=262144\n"
                      << std::flush;
            if (serveLoop) {
                const std::string pollOut = (stateDir / "poll_resp.json").string();
                const std::string replyOut = (stateDir / "reply_resp.json").string();
                int polls = 0;
                int reconnectBackoffMs = 250;
                while (maxPolls == 0 || polls < maxPolls) {
                    ++polls;
                    const auto pres = ProcessRunner{}.run("curl", curlArgs({"-sS", "-H", "Authorization: Bearer " + savedTok, "-o", pollOut, serverUrl + "/api/v1/tunnels/" + tokenId + "/poll"}), d);
                    std::ifstream pin(pollOut);
                    std::ostringstream pss; pss << pin.rdbuf();
                    std::filesystem::remove(pollOut, ec);
                    const std::string pbody = pss.str();
                    if (!pres.launched || pres.exitCode != 0) {
                        // Retry the same endpoint after transient network failures. The
                        // server remains the source of truth for TTL and expiry.
                        std::this_thread::sleep_for(std::chrono::milliseconds(reconnectBackoffMs));
                        reconnectBackoffMs = std::min(reconnectBackoffMs * 2, 5000);
                        continue;
                    }
                    reconnectBackoffMs = 250;
                    if (pres.launched && pres.exitCode == 0 && pbody.find("\"has_request\":true") != std::string::npos) {
                        const std::string reqId = extractJson(pbody, "request_id");
                        const std::string method = extractJson(pbody, "method");
                        const std::string toolName = extractJson(pbody, "name");
                        std::string rpcId = "1";
                        {
                            std::regex idRe("\"id\"\\s*:\\s*([0-9]+|\"[^\"]*\")");
                            std::smatch m;
                            if (std::regex_search(pbody, m, idRe)) rpcId = m[1].str();
                        }
                        std::string resultJson = "{\"ok\":true,\"sdk\":\"noqeri-1.0\"}";
                        if (method == "tools/call" && toolName == "noqeri_version") {
                            resultJson = "{\"content\":[{\"type\":\"text\",\"text\":\"noqeri 1.0.0 (NoeMCP SDK)\"}]}";
                        } else if (method == "ping") {
                            resultJson = "{}";
                        }
                        const std::string repPayload = "{\"request_id\":\"" + reqId + "\",\"payload\":{\"jsonrpc\":\"2.0\",\"id\":" + rpcId + ",\"result\":" + resultJson + "}}";
                        (void)ProcessRunner{}.run("curl", curlArgs({"-sS", "-X", "POST", "-H", "Authorization: Bearer " + savedTok, "-H", "Content-Type: application/json", "-d", repPayload, "-o", replyOut, serverUrl + "/api/v1/tunnels/" + tokenId + "/reply"}), d);
                        std::filesystem::remove(replyOut, ec);
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
                }
            }
            return 0;
        }
        if (sub == "status") {
            if (!std::filesystem::exists(statePath)) { std::cout << "state=stopped\n"; return 0; }
            std::cout << "state=active\n";
            std::ifstream in(statePath);
            std::cout << in.rdbuf();
            return 0;
        }
        if (sub == "kill") {
            const std::string tokenId = readKv(statePath, "token_id");
            const std::string srv = readKv(statePath, "server");
            const std::string tok = readKv(authPath, "token");
            if (!tokenId.empty() && !srv.empty() && !tok.empty()) {
                Diagnostics d;
                (void)ProcessRunner{}.run("curl", {"-sS", "-X", "DELETE", "-H", "Authorization: Bearer " + tok, srv + "/api/v1/tunnels/" + tokenId}, d);
            }
            std::error_code ec; std::filesystem::remove(statePath, ec);
            std::cout << "state=killed\n";
            return 0;
        }
        std::cerr << "usage: noqeri mcp [start|live|--login|status|kill]\n";
        return 2;
    }
    if (cmd == "gantry" || cloudBuild) {
        std::string sub = cloudBuild ? "build" : (argc >= 3 ? argv[2] : "status");
        if (cloudBuild) {
            for (int i = 2; i < argc; ++i) {
                const std::string arg = argv[i];
                if (arg == "--remote") continue;
                if (arg == "check" || arg == "build" || arg == "build-exe" || arg == "test") sub = arg;
                else if (arg == "--status") sub = "status";
                break;
            }
        }
        if (cloudBuild && std::any_of(argv + 2, argv + argc,
            [](const char* arg) { return std::string(arg) == "--login"; })) sub = "login";
        const char* homeEnv = std::getenv("HOME");
        const char* stateEnv = std::getenv("NOQERI_STATE_DIR");
        const std::filesystem::path stateDir = (stateEnv && *stateEnv) ? std::filesystem::path(stateEnv)
            : (std::filesystem::path(homeEnv && *homeEnv ? homeEnv : "/tmp") / ".noqeri");
        std::filesystem::create_directories(stateDir);
        const auto authPath = stateDir / "gantry_auth.nqon";
        const auto readKv = [](const std::filesystem::path& p, const std::string& k) -> std::string {
            std::ifstream in(p);
            std::string line;
            while (std::getline(in, line)) {
                if (line.rfind(k + "=", 0) == 0) return line.substr(k.size() + 1);
            }
            return "";
        };
        const auto extractJson = [](const std::string& json, const std::string& key) -> std::string {
            std::regex re("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
            std::smatch m;
            return std::regex_search(json, m, re) ? m[1].str() : "";
        };
        const char* cloudEnv = std::getenv("NOQERI_CLOUD_URL");
        const char* gantryEnv = std::getenv("GANTRY_URL");
        std::string gantryUrl = (cloudEnv && *cloudEnv)
            ? std::string(cloudEnv)
            : ((gantryEnv && *gantryEnv) ? std::string(gantryEnv) : "https://build.noqeri.noethric.xyz");
        std::string userOpt = (std::getenv("USER") && *std::getenv("USER")) ? std::getenv("USER") : "noqeri-dev";
        std::string domainOpt, fileArg;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a.rfind("--url=", 0) == 0) gantryUrl = a.substr(6);
            else if (a == "--url" && i + 1 < argc) gantryUrl = argv[++i];
            else if (a.rfind("--domain=", 0) == 0) domainOpt = a.substr(9);
            else if (a == "--domain" && i + 1 < argc) domainOpt = argv[++i];
            else if (a.rfind("--user=", 0) == 0) userOpt = a.substr(7);
            else if (a == "--user" && i + 1 < argc) userOpt = argv[++i];
            else if (i >= 2 && !a.empty() && a[0] != '-' && fileArg.empty() &&
                     !(cloudBuild && (a == "check" || a == "build" || a == "build-exe" || a == "test")) &&
                     !(!cloudBuild && i == 2)) fileArg = a;
        }
        while (!gantryUrl.empty() && gantryUrl.back() == '/') gantryUrl.pop_back();
        if (sub == "--login" || sub == "login") {
            const std::string tmpOut = (stateDir / "gantry_login.json").string();
            Diagnostics d;
            const auto res = ProcessRunner{}.run("curl", {"-sS", "-f", "-X", "POST", "-H", "Content-Type: application/json",
                "-d", "{\"username\":\"" + userOpt + "\"}", "-o", tmpOut, gantryUrl + "/api/v1/auth/login"}, d);
            std::ifstream in(tmpOut); std::ostringstream ss; ss << in.rdbuf();
            std::error_code ec; std::filesystem::remove(tmpOut, ec);
            if (!res.launched || res.exitCode != 0) { std::cerr << "NQR-G9001: Build login failed\n"; return 1; }
            const std::string tok = extractJson(ss.str(), "token");
            if (tok.empty()) { std::cerr << "NQR-G9002: invalid Build login response\n"; return 1; }
            std::ofstream out(authPath, std::ios::trunc);
            out << "url=" << gantryUrl << "\ntoken=" << tok << "\nuser=" << userOpt << "\n";
            std::cout << "authenticated Build (" << gantryUrl << ") as " << userOpt << "\n";
            return 0;
        }
        if (sub == "status") {
            const std::string savedUrl = readKv(authPath, "url");
            if (!savedUrl.empty()) gantryUrl = savedUrl;
            const std::string tok = readKv(authPath, "token");
            std::cout << "url=" << gantryUrl << "\nauthenticated=" << (tok.empty() ? "false" : "true") << "\n";
            return 0;
        }
        if (sub == "check" || sub == "build" || sub == "build-exe" || sub == "test") {
            const std::string tok = readKv(authPath, "token");
            const std::string savedUrl = readKv(authPath, "url");
            if (!savedUrl.empty() && gantryUrl == "https://build.noqeri.noethric.xyz") gantryUrl = savedUrl;
            if (tok.empty()) { std::cerr << "NQR-G9003: run `noqeri build --remote --login` first (or `noqeri gantry --login`)\n"; return 1; }
            if (fileArg.empty()) fileArg = "src/main.noqeri";
            std::ifstream fin(fileArg, std::ios::binary);
            if (!fin) { std::cerr << "NQR-G9004: cannot open source: " << fileArg << "\n"; return 1; }
            std::ostringstream src; src << fin.rdbuf();
            std::string esc;
            for (char c : src.str()) {
                if (c == '"') esc += "\\\"";
                else if (c == '\\') esc += "\\\\";
                else if (c == '\n') esc += "\\n";
                else if (c == '\r') {}
                else esc += c;
            }
            const std::string payload = "{\"operation\":\"" + sub + "\",\"source\":\"" + esc + "\",\"domain\":\"" + domainOpt + "\"}";
            const std::string tmpOut = (stateDir / "gantry_compile.json").string();
            Diagnostics d;
            const auto res = ProcessRunner{}.run("curl", {"-sS", "-f", "-X", "POST",
                "-H", "Authorization: Bearer " + tok, "-H", "Content-Type: application/json",
                "-d", payload, "-o", tmpOut, gantryUrl + "/api/v1/compile"}, d);
            std::ifstream in(tmpOut); std::ostringstream ss; ss << in.rdbuf();
            std::error_code ec; std::filesystem::remove(tmpOut, ec);
            if (!res.launched || res.exitCode != 0) { std::cerr << "NQR-G9005: Build cloud compilation failed\n"; return 1; }
            const std::string resp = ss.str();
            std::cout << "job_id=" << extractJson(resp, "id")
                      << "\nstate=" << extractJson(resp, "state")
                      << "\npreview_domain=" << extractJson(resp, "preview_domain")
                      << "\nendpoint_url=" << extractJson(resp, "endpoint_url")
                      << "\nartifact_sha256=" << extractJson(resp, "artifact_sha256") << "\n";
            return extractJson(resp, "state") == "succeeded" ? 0 : 1;
        }
        std::cerr << "usage: noqeri build --remote [check|build|build-exe|test] <file.noqeri>\n       noqeri gantry ... (compatibility alias)\n";
        return 2;
    }
    if (cmd == "targets") {
        for (const auto& target : TargetRegistry::supported()) {
            auto info = TargetRegistry::resolve(target);
            std::cout << target << " pointer=" << (info.pointerWidth * 8) << " stack-align=" << info.stackAlignment
                      << (info.triple.isFreestanding() ? " freestanding" : " hosted-adapter") << "\n";
        }
        return 0;
    }
    if (cmd == "toolchain") {
        std::cout << "etch=compile-time monomorphization\n"
                  << "isa=generic,sse4.2,avx2,avx512,neon-host;cuda=nvcc-if-installed\n"
                  << "leash=non-lexical-borrow-alias,nir-stack-provenance,deterministic-scope-cleanup\n"
                  << "syntax=implicit-shared-array-borrows,last-use-expiration,explicit-borrow-disambiguators\n"
                  << "aliasing=conservative-slice-loans,last-use-tracking,branch-loop-joins,mutation-conflict-checks\n"
                  << "races=structural-send-sync-eligibility,closure-capture-escape-guard,unsafe-raw-thread-boundary\n"
                  << "ir=checked-pre-llvm-evaluator,checked-only-allocation-ledger,llvm-leash-alias-scopes\n"
                  << "backend=unified-llvm-aot,thinlto,per-isa-etch-specialization,zero-borrow-runtime-state\n"
                  << "linker=loom-static-by-default,gc-sections,dead-symbol-stripping\n";
        return 0;
    }
    if (cmd == "lsp") return LanguageServer{}.run();
    if (cmd == "stage2-status") {
        std::cout << "stage2=ready\nselfhost= Compiler/selfhost/main.noqeri\nseed=Compiler/selfhost/trusted-stage1.nqri\n";
        return 0;
    }
    if (cmd == "selftest" || cmd == "--selftest") {
        std::filesystem::path selftestPath = argc >= 3 ? std::filesystem::path(argv[2]) : std::filesystem::path("Programs/selftest.noqeri");
        auto compilation = compileFile(selftestPath, CompileOptions{});
        if (compilation.diagnostics.hasErrors()) {
            compilation.diagnostics.print(selftestPath.string());
            return 1;
        }
        return Interpreter{}.run(compilation.nir);
    }
    if (cmd == "doctor" || cmd == "release-check") return runProductionDoctor(argc >= 3 ? argv[2] : ".");
    if (cmd == "audit") return runSecurityAudit(argc >= 3 ? argv[2] : ".");
    if (cmd == "sql" || cmd == "noesql") {
        if(argc<3) {std::cerr<<"NoeSQL subcommand required (check, run, query, exec, etc.)\n";return 2;}
        const char* binary=std::getenv("NOESQL_BIN");
        if(!binary||!*binary) {std::cerr<<"NoeSQL native executable required: set NOESQL_BIN to the binary from EMN90909/NoeSQL\n";return 2;}
#if !defined(_WIN32)
        std::vector<char*> forwarded;
        forwarded.push_back(const_cast<char*>(binary));
        for(int i=2;i<argc;++i)forwarded.push_back(argv[i]);
        forwarded.push_back(nullptr);
        ::execvp(binary,forwarded.data());
        std::cerr<<"Failed to launch NoeSQL native executable\n";
        return 1;
#else
        std::cerr<<"NoeSQL CLI delegation currently requires a POSIX host\n";
        return 2;
#endif
    }
    if (cmd == "db") {
        if (argc < 3) { std::cerr << "NQR-D8041: db requires a .nqd script\n"; return 1; }
        Diagnostics d;
        std::filesystem::path overridePath = argc >= 4 ? std::filesystem::path(argv[3]) : std::filesystem::path{};
        if (!NoqeriDatabase{}.execute(argv[2], overridePath, std::cout, d)) { d.print(argv[2]); return 1; }
        return 0;
    }
    try {
        if (cmd == "assemble") {
            if (argc < 4) { usage(); return 1; }
            const auto target = TargetTriple::parse(argc >= 5 ? argv[4] : NOQERI_DEFAULT_TARGET);
            Diagnostics d;
            if (!AssemblerDriver{}.assemble(argv[2], argv[3], target, d)) { d.print(argv[2]); return 1; }
            std::cout << "assembled target object: " << argv[3] << " target=" << target.str() << "\n";
            return 0;
        }
        if (cmd == "link") {
            if (argc < 4) { usage(); return 1; }
            std::vector<std::filesystem::path> objects;
            bool staticLink=false;
            for (int i = 3; i < argc; ++i) {
                if (std::string(argv[i]) == "--static") staticLink=true;
                else objects.emplace_back(argv[i]);
            }
            if (objects.empty()) { std::cerr << "NQR-L5301: link requires at least one object file\n"; return 2; }
            Diagnostics d;
            const bool linked=staticLink ? LoomLinker{}.link(objects, argv[2], true, d) :
                LinkerDriver{}.linkObjects(objects, argv[2], TargetTriple::parse(NOQERI_DEFAULT_TARGET), d);
            if (!linked) { d.print(argv[2]); return 1; }
            std::cout << (staticLink ? "Loom linked standalone artifact: " : "linked artifact: ") << argv[2] << "\n";
            return 0;
        }
        if (cmd == "new") {
            if (argc < 3) { std::cerr << "NQR-C0002: new requires a project name\n"; return 1; }
            std::string name;
            std::filesystem::path dir;
            bool isWeb = false;
            for (int i = 2; i < argc; ++i) {
                std::string a(argv[i]);
                if (a == "--web") isWeb = true;
                else if (name.empty()) name = a;
                else if (dir.empty()) dir = a;
            }
            if (name.empty()) { std::cerr << "NQR-C0002: new requires a project name\n"; return 1; }
            if (dir.empty()) dir = name;
            Diagnostics d;
            const bool ok = isWeb ? PackageManager{}.createWebProject(dir, name, d) : PackageManager{}.createProject(dir, name, d);
            if (!ok) { d.print(dir.string()); return 1; }
            std::cout << (isWeb ? "created Noqeri web project " : "created Noqeri project ") << dir << "\n";
            return 0;
        }
        if (cmd == "gen" || cmd == "generate") {
            if (argc < 4) {
                std::cerr << "usage: noqeri gen <resource|model|route|migration> <Name> [field:type ...] [--dir=<path>]\n";
                return 2;
            }
            const std::string kind = argv[2];
            const std::string name = argv[3];
            std::filesystem::path dir = std::filesystem::current_path();
            std::vector<SchemaField> fields;
            for (int i = 4; i < argc; ++i) {
                std::string arg(argv[i]);
                if (arg.rfind("--dir=", 0) == 0) {
                    dir = arg.substr(6);
                    continue;
                }
                const auto colon = arg.find(':');
                if (colon == std::string::npos || colon == 0 || colon + 1 >= arg.size()) {
                    std::cerr << "NQR-PKG6008: expected field:type argument, got '" << arg << "'\n";
                    return 2;
                }
                fields.push_back({arg.substr(0, colon), arg.substr(colon + 1)});
            }
            Diagnostics d;
            if (!PackageManager{}.generateWebArtifact(dir, kind, name, fields, d)) {
                d.print(dir.string());
                return 1;
            }
            std::cout << "generated Noqeri " << kind << " '" << name << "' in " << dir << "\n";
            return 0;
        }
        if (cmd == "test") {
            std::filesystem::path directory="tests";
            bool checked=false, haveDirectory=false;
            for (int i=2;i<argc;++i) {
                if (std::string(argv[i])=="--checked") checked=true;
                else if (!haveDirectory && argv[i][0]!='-') { directory=argv[i]; haveDirectory=true; }
                else { std::cerr<<"usage: noqeri test [directory] [--checked]\n"; return 2; }
            }
            return TestRunner{}.runDirectory(directory,checked);
        }
        if (cmd == "rev") {
            if (argc < 3) {
                std::cerr << "usage: noqeri rev <record|replay|inspect|verify|diff|fork|effect-schema|gantry-run> [options]\n";
                return 2;
            }
            const std::string sub = argv[2];
            auto runProgramWithSession = [&](const std::filesystem::path& progPath, RevSession& session, std::string& err) -> int {
                auto compilation = compileFile(progPath);
                if (compilation.diagnostics.hasErrors()) {
                    compilation.diagnostics.print(progPath.string());
                    err = "compilation failed";
                    return 1;
                }
                RevScopedSession scope(&session);
                return Interpreter(defaultHostApi(), false).run(compilation.nir);
            };
            if (sub == "record") {
                if (argc < 4) { std::cerr << "usage: noqeri rev record <file.noqeri> [--out run.nqrev] [--json run.nqrev.json] [--lock run.nqrev.lock]\n"; return 2; }
                std::filesystem::path progPath = argv[3];
                std::filesystem::path outPath = "run.nqrev";
                std::filesystem::path jsonPath;
                std::filesystem::path lockPath;
                for (int i = 4; i < argc; ++i) {
                    std::string a = argv[i];
                    if (a == "--out" && i + 1 < argc) outPath = argv[++i];
                    else if (a == "--json" && i + 1 < argc) jsonPath = argv[++i];
                    else if (a == "--lock" && i + 1 < argc) lockPath = argv[++i];
                }
                RevSession session(RevMode::Record);
                std::string err;
                int rc = runProgramWithSession(progPath, session, err);
                if (rc != 0) {
                    std::cerr << "rev record failed (exit=" << rc << "): " << err << "\n";
                    return rc;
                }
                if (!session.journal().writeBinary(outPath, err)) {
                    std::cerr << err << "\n";
                    return 1;
                }
                if (!jsonPath.empty() && !session.journal().writeJson(jsonPath, err)) {
                    std::cerr << err << "\n";
                    return 1;
                }
                if (!lockPath.empty()) {
                    RevLock lk;
                    lk.compilerHash = session.journal().compilerHash;
                    lk.runtimeHash = session.journal().runtimeHash;
                    lk.packageHash = session.journal().packageHash;
                    lk.effectSchemaHash = revSha256Hex("std-effects-v1");
                    lk.rootTraceHash = session.journal().rootHash;
                    if (!writeRevLockFile(lockPath, lk, err)) { std::cerr << err << "\n"; return 1; }
                }
                std::cout << "REV recorded " << session.journal().events.size() << " events -> " << outPath
                          << " (root=" << session.journal().rootHash.substr(0, 16) << ")\n";
                return 0;
            }
            if (sub == "replay" || sub == "verify") {
                if (argc < 4) { std::cerr << "usage: noqeri rev " << sub << " <run.nqrev> [--program file.noqeri] [--proof out.nqproof] [--lock run.nqrev.lock]\n"; return 2; }
                std::filesystem::path tracePath = argv[3];
                std::filesystem::path progPath;
                std::filesystem::path proofPath;
                std::filesystem::path lockPath;
                for (int i = 4; i < argc; ++i) {
                    std::string a = argv[i];
                    if (a == "--program" && i + 1 < argc) progPath = argv[++i];
                    else if (a == "--proof" && i + 1 < argc) proofPath = argv[++i];
                    else if (a == "--lock" && i + 1 < argc) lockPath = argv[++i];
                }
                RevSession session(sub == "verify" ? RevMode::Verify : RevMode::Replay);
                std::string err;
                if (!session.journal().readBinary(tracePath, err)) {
                    std::cerr << err << "\n";
                    return 1;
                }
                if (!lockPath.empty()) {
                    RevLock lk;
                    if (!readRevLockFile(lockPath, lk, err)) { std::cerr << err << "\n"; return 1; }
                    if (!lk.rootTraceHash.empty() && lk.rootTraceHash != session.journal().rootHash) {
                        std::cerr << "REV lock mismatch: expected root " << lk.rootTraceHash
                                  << ", trace has " << session.journal().rootHash << "\n";
                        return 1;
                    }
                }
                if (!progPath.empty()) {
                    int rc = runProgramWithSession(progPath, session, err);
                    if (rc != 0 || session.lastDivergence().diverged) {
                        if (!proofPath.empty()) {
                            session.writeProof(proofPath, false, session.lastDivergence().reason, err);
                        }
                        std::cerr << "REV " << sub << " divergence: " << (session.lastDivergence().diverged ? session.lastDivergence().reason : err) << "\n";
                        return 1;
                    }
                    if (!session.replayExhausted()) {
                        std::string msg = "replay did not consume all recorded events (" +
                            std::to_string(session.replayCursor()) + "/" +
                            std::to_string(session.journal().events.size()) + ")";
                        if (!proofPath.empty()) session.writeProof(proofPath, false, msg, err);
                        std::cerr << "REV " << sub << " divergence: " << msg << "\n";
                        return 1;
                    }
                }
                if (!proofPath.empty()) {
                    if (!session.writeProof(proofPath, true, "verified", err)) { std::cerr << err << "\n"; return 1; }
                }
                std::cout << "REV " << sub << " OK: trace=" << session.journal().traceId
                          << " events=" << session.journal().events.size()
                          << " root=" << session.journal().rootHash.substr(0, 16) << "\n";
                return 0;
            }
            if (sub == "inspect") {
                if (argc < 4) { std::cerr << "usage: noqeri rev inspect <run.nqrev> [--json]\n"; return 2; }
                std::filesystem::path tracePath = argv[3];
                bool asJson = (argc >= 5 && std::string(argv[4]) == "--json");
                RevJournal j;
                std::string err;
                if (!j.readBinary(tracePath, err)) { std::cerr << err << "\n"; return 1; }
                if (asJson) {
                    std::cout << j.toJson();
                } else {
                    std::cout << "trace_id=" << j.traceId << "\nexecution_id=" << j.executionId
                              << "\nparent_trace_id=" << (j.parentTraceId.empty() ? "none" : j.parentTraceId)
                              << "\nforked_at=" << j.forkedAtSequence
                              << "\ncompiler_hash=" << j.compilerHash << "\nruntime_hash=" << j.runtimeHash
                              << "\nroot_hash=" << j.rootHash << "\nevents=" << j.events.size() << "\n";
                    for (const auto& ev : j.events) {
                        std::cout << "  #" << ev.sequence << " parent=" << ev.parentEventId
                                  << " effect=" << ev.effectId << " input_hash=" << ev.inputHash.substr(0, 12)
                                  << " result=" << ev.resultPayload << " hash=" << ev.eventHash.substr(0, 12) << "\n";
                    }
                }
                return 0;
            }
            if (sub == "diff") {
                if (argc < 5) { std::cerr << "usage: noqeri rev diff <a.nqrev> <b.nqrev>\n"; return 2; }
                RevJournal a, b;
                std::string err;
                if (!a.readBinary(argv[3], err) || !b.readBinary(argv[4], err)) { std::cerr << err << "\n"; return 1; }
                auto d = RevJournal::diff(a, b);
                if (!d.diverged) {
                    std::cout << "REV diff: identical (" << a.events.size() << " events)\n";
                    return 0;
                }
                std::cout << "REV diff: DIVERGED at sequence " << d.sequence << " (parent=" << d.parentEventId
                          << "): " << d.reason << "\n";
                return 1;
            }
            if (sub == "fork") {
                if (argc < 4) { std::cerr << "usage: noqeri rev fork <run.nqrev> --event <seq> --out <forked.nqrev>\n"; return 2; }
                std::filesystem::path inPath = argv[3];
                std::uint64_t seq = 0;
                std::filesystem::path outPath = "forked.nqrev";
                for (int i = 4; i < argc; ++i) {
                    std::string a = argv[i];
                    if (a == "--event" && i + 1 < argc) seq = static_cast<std::uint64_t>(std::stoull(argv[++i]));
                    else if (a == "--out" && i + 1 < argc) outPath = argv[++i];
                }
                RevJournal j;
                std::string err;
                if (!j.readBinary(inPath, err)) { std::cerr << err << "\n"; return 1; }
                auto forked = j.forkAt(seq);
                if (!forked.writeBinary(outPath, err)) { std::cerr << err << "\n"; return 1; }
                std::cout << "REV forked " << inPath << " at event #" << seq << " -> " << outPath
                          << " (events=" << forked.events.size() << ", trace=" << forked.traceId << ")\n";
                return 0;
            }
            if (sub == "effect-schema") {
                if (argc < 4) { std::cerr << "usage: noqeri rev effect-schema <file.noqeri> [--out out.nqeffect]\n"; return 2; }
                std::filesystem::path srcPath = argv[3];
                std::filesystem::path outPath = "effects.nqeffect";
                for (int i = 4; i < argc; ++i) {
                    if (std::string(argv[i]) == "--out" && i + 1 < argc) outPath = argv[++i];
                }
                Diagnostics d;
                std::string source = readTextFile(srcPath);
                Lexer lexer(source, d);
                Parser parser(lexer.lex(), d);
                Program prog = parser.parse();
                if (d.hasErrors()) { d.print(srcPath.string()); return 1; }
                std::vector<RevEffectSchema> schemas;
                for (const auto& st : prog.statements) {
                    if (auto eff = std::dynamic_pointer_cast<EffectStmt>(st)) {
                        RevEffectSchema s;
                        s.name = eff->name;
                        std::string sigAcc = eff->name;
                        for (const auto& op : eff->operations) {
                            RevEffectOperation rop;
                            rop.name = op.name;
                            rop.returnType = op.returnType.value_or("void");
                            sigAcc += "|" + op.name + ":" + rop.returnType;
                            for (const auto& p : op.params) {
                                rop.paramTypes.push_back(p.annotation.value_or("unknown"));
                                sigAcc += "," + rop.paramTypes.back();
                            }
                            s.operations.push_back(std::move(rop));
                        }
                        s.schemaHash = revSha256Hex(sigAcc);
                        schemas.push_back(std::move(s));
                    }
                }
                std::string err;
                if (!writeRevEffectFile(outPath, schemas, err)) { std::cerr << err << "\n"; return 1; }
                std::cout << "REV wrote " << schemas.size() << " effect schemas -> " << outPath << "\n";
                return 0;
            }
            if (sub == "gantry-run") {
                if (argc < 4) { std::cerr << "usage: noqeri rev gantry-run <job.nqreplay>\n"; return 2; }
                RevReplaySpec spec;
                std::string err;
                if (!readRevReplayFile(argv[3], spec, err)) { std::cerr << err << "\n"; return 1; }
                RevSession session(spec.mode == "replay" ? RevMode::Replay : RevMode::Verify);
                if (!session.journal().readBinary(spec.tracePath, err)) { std::cerr << err << "\n"; return 1; }
                if (!spec.lockPath.empty() && spec.strictLock) {
                    RevLock lk;
                    if (!readRevLockFile(spec.lockPath, lk, err)) { std::cerr << err << "\n"; return 1; }
                    if (!lk.rootTraceHash.empty() && lk.rootTraceHash != session.journal().rootHash) {
                        std::cerr << "REV gantry-run lock mismatch\n";
                        return 1;
                    }
                }
                if (!spec.programPath.empty()) {
                    int rc = runProgramWithSession(spec.programPath, session, err);
                    if (rc != 0 || session.lastDivergence().diverged) {
                        if (!spec.proofOutPath.empty()) session.writeProof(spec.proofOutPath, false, session.lastDivergence().reason, err);
                        std::cerr << "REV gantry-run DIVERGED: " << session.lastDivergence().reason << "\n";
                        return 1;
                    }
                }
                if (!spec.proofOutPath.empty()) session.writeProof(spec.proofOutPath, true, "gantry-verified", err);
                std::cout << "REV gantry-run PASS: job=" << spec.jobName << " root=" << session.journal().rootHash.substr(0, 16) << "\n";
                return 0;
            }
            std::cerr << "unknown rev subcommand: " << sub << "\n";
            return 2;
        }
        if (cmd == "manifest" || cmd == "lock") {
            std::filesystem::path path = argc >= 3 ? argv[2] : defaultProjectManifest();
            Diagnostics d;
            auto p = PackageManager{}.loadManifest(path, d);
            if (!p) { d.print(path.string()); return 1; }
            if (cmd == "manifest") {
                std::cout << "name=" << p->name << "\nversion=" << p->version << "\nedition=" << p->edition
                          << "\nentry=" << p->entry << "\nprofile=" << p->profile << "\ntarget=" << p->target
                          << "\nregistry=" << p->registry << "\ndependencies=" << p->dependencySpecs.size() << "\n";
                return 0;
            }
            auto lock = path.parent_path() / "noqeri.lock";
            if (!PackageManager{}.writeLock(*p, lock, d)) { d.print(path.string()); return 1; }
            std::cout << "wrote " << lock << "\n";
            return 0;
        }
        if (cmd == "format") {
            if (argc < 3) { usage(); return 1; }
            std::filesystem::path path;
            FormatStyle style = FormatStyle::Preserve;
            bool checkOnly = false;
            for (int i = 2; i < argc; ++i) {
                std::string arg(argv[i]);
                if (arg == "--check") checkOnly = true;
                else if (arg == "--preserve-spelling" || arg == "--style=preserve") style = FormatStyle::Preserve;
                else if (arg == "--style=compact") style = FormatStyle::Compact;
                else if (arg == "--style=readable") style = FormatStyle::Readable;
                else if (arg == "--style" && i + 1 < argc) {
                    std::string s = argv[++i];
                    if (s == "compact") style = FormatStyle::Compact;
                    else if (s == "readable") style = FormatStyle::Readable;
                    else style = FormatStyle::Preserve;
                } else if (path.empty()) path = arg;
            }
            if (path.empty()) { usage(); return 1; }
            auto source = readTextFile(path);
            Diagnostics d;
            auto text = Formatter{}.format(source, d, style);
            if (d.hasErrors()) { d.print(path.string()); return 1; }
            if (checkOnly) {
                if (text == source) return 0;
                std::cerr << "format check failed: " << path << " needs formatting\n";
                return 1;
            }
            std::filesystem::path tmpPath = path;
            tmpPath += ".tmp";
            {
                std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
                if (!out) {
                    std::cerr << "NQR-F0001: failed to open temporary format file: " << tmpPath << "\n";
                    return 1;
                }
                out.write(text.data(), static_cast<std::streamsize>(text.size()));
                out.flush();
                if (!out.good()) {
                    out.close();
                    std::error_code ec;
                    std::filesystem::remove(tmpPath, ec);
                    std::cerr << "NQR-F0002: failed to write formatted output to: " << tmpPath << "\n";
                    return 1;
                }
            }
            std::error_code renameErr;
            std::filesystem::rename(tmpPath, path, renameErr);
            if (renameErr) {
                std::error_code removeErr;
                std::filesystem::remove(path, removeErr);
                renameErr.clear();
                std::filesystem::rename(tmpPath, path, renameErr);
                if (renameErr) {
                    std::filesystem::remove(tmpPath, removeErr);
                    std::cerr << "NQR-F0003: failed to replace formatted file: " << path << "\n";
                    return 1;
                }
            }
            std::cout << "formatted " << path << "\n";
            return 0;
        }
        Diagnostics selectionDiagnostics;
        auto selected = selectSource(argc, argv, selectionDiagnostics);
        if (!selected) {
            if(jsonCheck) std::cout << "{\"schema\":1,\"ok\":false,\"diagnostics\":"
                                   << selectionDiagnostics.toJson("project.nqon") << "}\n";
            else if(nqonCheck) std::cout << "schema = 1\nok = false\nerror_count = "
                                         << selectionDiagnostics.items().size() << "\n";
            else selectionDiagnostics.print("project.nqon");
            return 1;
        }
        auto path = selected->source;
        if (cmd == "lex") {
            auto source = readTextFile(path);
            Diagnostics d;
            Lexer lexer(source, d);
            auto tokens = lexer.lex();
            if (d.hasErrors()) { d.print(path.string()); return 1; }
            for (const auto& t : tokens) std::cout << t.span.line << ':' << t.span.column << "  " << tokenKindName(t.kind) << "  " << t.lexeme << "\n";
            return 0;
        }
        if (cmd == "shader") {
            std::string stage;
            std::uint32_t workgroup = 64;
            bool hasWorkgroupOption = false;
            std::optional<std::filesystem::path> positionalOutput;
            for(int i=3;i<argc;++i) {
                const std::string option(argv[i]);
                if(option.rfind("--stage=",0)==0) {
                    if(!stage.empty()) {
                        std::cerr<<"NQR-GPU101: stage cannot be specified twice\n";
                        return 1;
                    }
                    stage=option.substr(std::string("--stage=").size());
                } else if(option.rfind("--workgroup-size=",0)==0) {
                    if(hasWorkgroupOption) {
                        std::cerr<<"NQR-GPU104: workgroup size specified twice\n";
                        return 1;
                    }
                    hasWorkgroupOption=true;
                    const auto value=option.substr(std::string("--workgroup-size=").size());
                    if(value!="32"&&value!="64"&&value!="128"&&value!="256") {
                        std::cerr<<"NQR-GPU105: workgroup size must be 32, 64, 128 or 256\n";
                        return 1;
                    }
                    workgroup=static_cast<std::uint32_t>(std::stoul(value));
                } else if(option.size()>0 && option[0]=='-') {
                    std::cerr<<"NQR-GPU106: unknown shader option: "<<option<<"\n";
                    return 1;
                } else if(positionalOutput) {
                    std::cerr<<"NQR-GPU107: shader command accepts one output filename\n";
                    return 1;
                } else {
                    positionalOutput=std::filesystem::path(option);
                }
            }
            if(stage!="compute"&&stage!="fragment"&&stage!="vertex") {
                std::cerr<<"NQR-GPU102: choose --stage=compute, --stage=fragment or --stage=vertex\n";
                return 1;
            }
            if(stage!="compute"&&hasWorkgroupOption) {
                std::cerr<<"NQR-GPU108: workgroup size applies only to compute shaders\n";
                return 1;
            }
            const auto output=positionalOutput.value_or(
                std::filesystem::path("build")/(selected->projectName+".wgsl"));
            if(output.extension()!=".wgsl") {
                std::cerr<<"NQR-GPU103: shader output requires the .wgsl extension\n";
                return 1;
            }
            std::filesystem::create_directories(output.parent_path().empty() ?
                std::filesystem::path(".") : output.parent_path());
            Diagnostics d;
            // Shader-specific typing accepts GPU vectors and builtins that
            // are intentionally unavailable in the CPU/native language ABI.
            // Parsing is shared; the shader emitter enforces the full GPU type policy.
            const std::string source=readTextFile(path);
            Lexer lexer(source,d);
            auto tokens=lexer.lex();
            if(d.hasErrors()){d.print(path.string());return 1;}
            Parser parser(std::move(tokens),d);
            auto shaderProgram=parser.parse();
            if(d.hasErrors()){d.print(path.string());return 1;}
            if(!ShaderBackend{}.emitWgsl(shaderProgram,output,stage,d,workgroup)) {
                d.print(path.string());
                return 1;
            }
            std::cout<<"emitted Noqeri WebGPU "<<stage<<" shader: "<<output<<"\n";
            return 0;
        }
        auto options = optionsFromArgs(argc, argv, selected->target);
        const bool profileBuild=options.timePasses||(std::getenv("NOQERI_TIME_PASSES")&&std::string(std::getenv("NOQERI_TIME_PASSES"))=="1");
        const auto reportBuild=[&](const char* stage,std::chrono::steady_clock::time_point start){if(profileBuild)std::cerr<<"[noqeri-time] "<<stage<<"="<<std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count()/1000.0<<"ms\n";};
        if (cmd == "bootstrap-seed") options.allowUnsafe = true;
        const auto hasFlag=[&](const char* flag){return std::any_of(argv+2,argv+argc,[&](const char* arg){return std::string(arg)==flag;});};
        if(cmd=="check"&&(hasFlag("--session")||hasFlag("--watch"))){
            const bool watch=hasFlag("--watch");
            if((watch&&hasFlag("--session"))||nqonCheck||argc<3||std::filesystem::path(argv[2]).extension()!=".noqeri"){
                std::cerr<<"check --session/--watch requires one explicit .noqeri file and text or JSON diagnostics\n";return 2;
            }
            // Successful whole-program check reuse is in-memory only. Re-resolve
            // imports on every request; exact source bytes and archive digests
            // must match. No persistent success marker can bypass safety checks.
            std::vector<SourceFile> previous;
            std::vector<std::vector<ModuleId>> previousEdges;
            std::unordered_map<std::string,std::string> previousDigests;
            bool previousValid=false;std::string lastOutput;
            do {
                Diagnostics d;auto graph=std::make_shared<ModuleGraph>();graph->setParseJobs(options.parallel?options.jobs:1);
                const auto start=std::chrono::steady_clock::now();
                const bool loaded=graph->load(path,d);
                const auto& files=graph->sources();
                bool hit=loaded&&previousValid&&previous.size()==files.size()&&previousDigests==graph->loadedStashDigests();
                if(hit&&previousEdges.size()!=graph->modules().size())hit=false;
                if(hit)for(std::size_t i=0;i<previousEdges.size();++i)if(previousEdges[i]!=graph->modules()[i].imports){hit=false;break;}
                if(hit)for(std::size_t i=0;i<files.size();++i){
                    if(previous[i].path!=files[i].path||previous[i].text!=files[i].text){hit=false;break;}
                }
                if(options.timePasses)std::cerr<<"[noqeri-time] modules_parse_resolve="<<
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count()/1000.0
                    <<"ms cache_hits="<<graph->parseCacheHits()<<" cache_misses="<<graph->parseCacheMisses()<<" parallel_parsed="<<graph->parallelParsed()<<"\n";
                if(loaded&&!hit){
                    auto result=compileProgram(graph->mergedProgram(),std::move(d),options,graph);
                    d=std::move(result.diagnostics);
                    previousValid=!d.hasErrors();
                    if(previousValid){previous=files;previousDigests=graph->loadedStashDigests();previousEdges.clear();for(const auto& mod:graph->modules())previousEdges.push_back(mod.imports);}
                }else if(!loaded){previousValid=false;}
                const bool ok=loaded&&!d.hasErrors();
                if(!ok){previous.clear();previousDigests.clear();previousEdges.clear();}
                std::ostringstream out;
                if(jsonCheck||!watch){
                    out<<"{\"schema\":1,\"ok\":"<<(ok?"true":"false")<<",\"diagnostics\":"<<d.toJson(path.string())
                       <<",\"modules\":"<<graph->modules().size()<<",\"reused\":"<<(hit?"true":"false")
                       <<",\"parse_hits\":"<<graph->parseCacheHits()<<",\"parse_misses\":"<<graph->parseCacheMisses()<<",\"parallel_parsed\":"<<graph->parallelParsed()<<"}";
                }else{
                    out<<(ok?"check succeeded: ":"check failed: ")<<path<<" modules="<<graph->modules().size();
                    if(!ok)out<<" "<<d.toJson(path.string());
                }
                if(!watch||(!hit&&(ok||out.str()!=lastOutput))){std::cout<<out.str()<<std::endl;lastOutput=out.str();}
                if(watch){std::this_thread::sleep_for(std::chrono::milliseconds(500));}
                else{std::string request;if(!std::getline(std::cin,request))break;if(request=="quit")break;}
            }while(true);
            return 0;
        }
        auto compilation = compileFile(path, options);
        if (compilation.diagnostics.hasErrors()) {
            if(jsonCheck) std::cout << "{\"schema\":1,\"ok\":false,\"diagnostics\":"
                                   << compilation.diagnostics.toJson(path.string()) << "}\n";
            else if(nqonCheck) std::cout << "schema = 1\nok = false\nerror_count = "
                                         << compilation.diagnostics.items().size() << "\n";
            else compilation.diagnostics.print(path.string());
            return 1;
        }
        if (cmd == "check") {
            if(jsonCheck) {
                std::cout << "{\"schema\":1,\"ok\":true,\"diagnostics\":[],\"modules\":"
                          << (compilation.modules ? compilation.modules->modules().size() : 1)
                          << "}\n";
                return 0;
            }
            if(nqonCheck) {
                std::cout << "schema = 1\nok = true\nerror_count = 0\nmodules = "
                          << (compilation.modules ? compilation.modules->modules().size() : 1)
                          << "\ntarget = \"" << options.target << "\"\n";
                return 0;
            }
            std::cout << "check succeeded: " << path << " modules=" << (compilation.modules ? compilation.modules->modules().size() : 1) << " target=" << options.target << "\n";
            return 0;
        }
        if(cmd=="compute-wgsl"||cmd=="compute-run"){
            if(argc<5){std::cerr<<"compute requires source, function and positive element count\n";return 2;}
            const std::string requested(argv[3]),countText(argv[4]);
            if(countText.empty()||countText.find_first_not_of("0123456789")!=std::string::npos){std::cerr<<"invalid compute element count\n";return 2;}
            const auto count64=std::stoull(countText);
            if(!count64||count64>std::numeric_limits<std::size_t>::max()){std::cerr<<"compute element count out of range\n";return 2;}
            const auto count=static_cast<std::size_t>(count64);
            const auto fn=std::find_if(compilation.nir.functions.begin(),compilation.nir.functions.end(),[&](const NirFunction& f){return f.name==requested;});
            if(fn==compilation.nir.functions.end()){std::cerr<<"compute function not found: "<<requested<<"\n";return 2;}
            compute::ComputeKernel kernel;std::string error;
            if(!compute::lowerElementwise(*fn,{count},cmd=="compute-wgsl"?compute::Precision::F32:compute::Precision::F64,kernel,error)){
                std::cerr<<"compute lowering failed: "<<error<<"\n";return 1;
            }
            if(cmd=="compute-wgsl"){
                if(argc!=6||std::filesystem::path(argv[5]).extension()!=".wgsl"){std::cerr<<"compute-wgsl requires exactly one .wgsl output\n";return 2;}
                kernel.device=compute::Device::WebGPU;
                std::string shader;
                if(!spark::Backend{}.emit(kernel,spark::Target::WGSL,shader,error)){std::cerr<<error<<"\n";return 1;}
                std::ofstream out(argv[5],std::ios::binary);
                out<<shader;out.close();
                if(!out){std::cerr<<"cannot write Compute WGSL output\n";return 1;}
                std::cout<<"entry=nq_kernel_"<<kernel.name<<" elements="<<count<<" workgroup="<<kernel.workgroupSize<<" inputs="<<kernel.values.size()<<"\n";
                return 0;
            }
            if(static_cast<std::size_t>(argc-5)!=kernel.values.size()){std::cerr<<"compute-run requires one CSV tensor per float parameter\n";return 2;}
            compute::HostInputs inputs;
            for(std::size_t p=0;p<kernel.values.size();++p){
                std::istringstream csv(argv[5+p]);std::string token;
                compute::HostTensor data;
                while(std::getline(csv,token,',')){
                    std::size_t consumed=0;const double v=std::stod(token,&consumed);
                    if(consumed!=token.size()||data.size()==count){std::cerr<<"invalid compute input tensor\n";return 2;}
                    data.push_back(v);
                }
                if(data.size()!=count||std::string(argv[5+p]).back()==','){std::cerr<<"compute input length mismatch\n";return 2;}
                inputs.emplace(kernel.values[p].id,std::move(data));
            }
            compute::HostTensor result;
            if(!compute::CpuExecutor{}.execute(kernel,inputs,result,error)){std::cerr<<error<<"\n";return 1;}
            std::cout.imbue(std::locale::classic());
            std::cout<<std::setprecision(std::numeric_limits<double>::max_digits10);
            for(std::size_t i=0;i<result.size();++i)std::cout<<(i?",":"")<<result[i];
            std::cout<<"\n";return 0;
        }
        if (cmd == "nir") { std::cout << printNir(compilation.nir); return 0; }
        if (cmd == "run") {
            std::vector<std::string> runCInputs, runLinkLibs, runLinkDirs, runIncludeDirs;
            bool forceC = false;
            collectManifestNative(path, runCInputs, runLinkLibs, runLinkDirs, runIncludeDirs);
            for (int i = 2; i < argc; ++i) {
                const std::string arg = argv[i];
                if (arg == "--backend=c") forceC = true;
                else if (arg.rfind("--link=", 0) == 0) runCInputs.push_back(arg.substr(7));
                else if (arg == "--link" && i + 1 < argc) runCInputs.push_back(argv[++i]);
                else if (arg.rfind("-l", 0) == 0 && arg.size() > 2) runLinkLibs.push_back(arg);
                else if (arg.rfind("-L", 0) == 0 && arg.size() > 2) runLinkDirs.push_back(arg);
                else if (arg.rfind("-I", 0) == 0 && arg.size() > 2) runIncludeDirs.push_back(arg);
            }
            if (!forceC && runCInputs.empty() && runLinkLibs.empty() && runLinkDirs.empty()) {
                return Interpreter{}.run(compilation.nir);
            }
            const auto tmpDir = std::filesystem::temp_directory_path();
            const auto uid = std::to_string(static_cast<unsigned long long>(std::chrono::steady_clock::now().time_since_epoch().count()));
            const auto tempExe = tmpDir / ("noqeri_run_" + uid);
            const auto tempC = tmpDir / ("noqeri_run_" + uid + ".c");
            Diagnostics d;
            std::filesystem::path selfhostBin;
            for (const char* cand : {"build-selfhost-native/noqeri-stage4-native", "build-selfhost-native/noqeri", "build-selfhost-native/noqeri-stage4-native.exe", "build-selfhost-native/noqeri.exe"}) {
                if (std::filesystem::is_regular_file(cand)) { selfhostBin = cand; break; }
            }
            if (selfhostBin.empty()) {
                d.error("NQR-C8201", {}, "selfhost compiler not found for `emit-c` (run scripts/bootstrap-native.sh)");
                d.print(path.string()); return 1;
            }
            const auto emitProc = ProcessRunner{}.run(selfhostBin, {"emit-c", path.string(), tempC.string()}, d);
            if (!emitProc.launched || emitProc.exitCode != 0) { d.print(path.string()); return 1; }
            std::vector<std::string> compileArgs{"-O2", "-fno-strict-aliasing", "-fwrapv", "-fno-math-errno"};
            const auto exeDir = std::filesystem::absolute(argv[0]).parent_path();
            if (std::filesystem::is_regular_file(exeDir / "../Include/noqeri/version.hpp")) {
                compileArgs.emplace_back("-I"); compileArgs.push_back((exeDir / "../Include").string());
            } else if (std::filesystem::is_regular_file("Include/noqeri/version.hpp")) {
                compileArgs.emplace_back("-I"); compileArgs.push_back(std::filesystem::absolute("Include").string());
            }
            compileArgs.push_back(tempC.string());
            for (const auto& inc : runIncludeDirs) compileArgs.push_back(inc);
            std::vector<std::filesystem::path> tempObjects;
            const auto requiredLibs = PortableCBackend::requiredLibraries(compilation.nir);
            bool needsStdCpp = !requiredLibs.empty();
            for (const auto& inp : runCInputs) {
                const std::filesystem::path inpPath(inp);
                const auto ext = inpPath.extension().string();
                if (ext == ".zig") {
                    const char* zigEnv = std::getenv("NOQERI_ZIG");
                    std::string zigTool = (zigEnv && *zigEnv) ? zigEnv : "zig";
                    if (ProcessRunner{}.run("sh", {"-c", "command -v " + zigTool + " >/dev/null 2>&1"}, d).exitCode != 0 &&
                        std::filesystem::exists("/tmp/toolchains/zig-linux-x86_64-0.13.0/zig")) {
                        zigTool = "/tmp/toolchains/zig-linux-x86_64-0.13.0/zig";
                    }
                    const auto zigObj = tmpDir / ("noqeri_run_" + uid + "_" + inpPath.stem().string() + ".zig.o");
                    if (ProcessRunner{}.run(zigTool, {"build-obj", std::filesystem::absolute(inpPath).string(), "-OReleaseFast", "-femit-bin=" + zigObj.string()}, d).exitCode != 0) {
                        std::error_code ec; std::filesystem::remove(tempC, ec);
                        std::cerr << "NQR-K5126: Zig library compilation failed for " << inp << "\n";
                        return 1;
                    }
                    tempObjects.push_back(zigObj);
                    compileArgs.push_back(zigObj.string());
                } else if (ext == ".rs") {
                    const char* rustcEnv = std::getenv("NOQERI_RUSTC");
                    const std::string rustcTool = (rustcEnv && *rustcEnv) ? rustcEnv : "rustc";
                    const auto rsLib = tmpDir / ("noqeri_run_" + uid + "_lib" + inpPath.stem().string() + ".a");
                    if (ProcessRunner{}.run(rustcTool, {"--crate-type", "staticlib", "--edition", "2021", "-C", "opt-level=3", "-C", "panic=abort", "-C", "force-unwind-tables=no", std::filesystem::absolute(inpPath).string(), "-o", rsLib.string()}, d).exitCode != 0) {
                        std::error_code ec; std::filesystem::remove(tempC, ec);
                        std::cerr << "NQR-K5128: Rust library compilation failed for " << inp << "\n";
                        return 1;
                    }
                    tempObjects.push_back(rsLib);
                    compileArgs.push_back(rsLib.string());
                } else if (ext == ".cpp" || ext == ".cc" || ext == ".cxx") {
                    const auto cppObj = tmpDir / ("noqeri_run_" + uid + "_" + inpPath.stem().string() + ".cpp.o");
                    std::vector<std::string> cppArgs{"-std=c++17", "-O2", "-c"};
                    for (const auto& inc : runIncludeDirs) cppArgs.push_back(inc);
                    cppArgs.push_back(std::filesystem::absolute(inpPath).string());
                    cppArgs.emplace_back("-o"); cppArgs.push_back(cppObj.string());
                    if (ProcessRunner{}.run("g++", cppArgs, d).exitCode != 0) {
                        std::error_code ec; std::filesystem::remove(tempC, ec);
                        std::cerr << "NQR-K5127: C++ library compilation failed for " << inp << "\n";
                        return 1;
                    }
                    tempObjects.push_back(cppObj);
                    compileArgs.push_back(cppObj.string());
                    needsStdCpp = true;
                } else {
                    compileArgs.push_back(inp);
                }
            }
            for (const auto& ldir : runLinkDirs) compileArgs.push_back(ldir);
            for (const auto& lib : requiredLibs) {
                const auto local = exeDir / ("lib" + lib + ".a");
                const auto sdk = exeDir / "../lib" / ("lib" + lib + ".a");
                if (std::filesystem::is_regular_file(local)) compileArgs.push_back(local.string());
                else if (std::filesystem::is_regular_file(sdk)) compileArgs.push_back(sdk.string());
                else compileArgs.push_back("-l" + lib);
            }
            if (needsStdCpp) compileArgs.emplace_back("-lstdc++");
#if !defined(_WIN32)
            if (std::find(requiredLibs.begin(), requiredLibs.end(), "noqeri_compute_runtime") != requiredLibs.end()) {
                compileArgs.emplace_back("-lm");
                compileArgs.emplace_back("-pthread");
            }
#endif
            for (const auto& llib : runLinkLibs) compileArgs.push_back(llib);
            compileArgs.emplace_back("-o"); compileArgs.push_back(tempExe.string());
            const auto ccProc = ProcessRunner{}.run("gcc", compileArgs, d);
            std::error_code ec;
            std::filesystem::remove(tempC, ec);
            for (const auto& obj : tempObjects) std::filesystem::remove(obj, ec);
            if (!ccProc.launched || ccProc.exitCode != 0) {
                std::cerr << "NQR-K5121: native run link failed\n";
                return 1;
            }
            const auto runProc = ProcessRunner{}.run(tempExe.string(), {}, d);
            std::filesystem::remove(tempExe, ec);
            return runProc.launched ? runProc.exitCode : 1;
        }
        if (cmd == "bootstrap-seed") {
            if (argc < 3) { std::cerr << "NQR-B9035: bootstrap-seed requires Compiler/selfhost/main.noqeri or another compiler entry source\n"; return 1; }
            const auto seedAbi = std::find_if(compilation.nir.functions.begin(), compilation.nir.functions.end(), [](const NirFunction& fn) {
                return fn.name == "stage2CompileToNqri" && fn.isExport;
            });
            if (seedAbi == compilation.nir.functions.end()) {
                std::cerr << "NQR-B9037: bootstrap compiler must export stage2CompileToNqri; refusing to emit an unusable Stage-1 seed\n";
                return 1;
            }
            std::filesystem::path output = argc >= 4 && argv[3][0] != '-' ? std::filesystem::path(argv[3]) : std::filesystem::path("build") / "noqeri-stage1.nqri";
            if (output.extension().empty()) output += ".nqri";
            if (output.extension() != ".nqri") {
                std::cerr << "NQR-B9036: bootstrap seed output must use the .nqri extension\n";
                return 1;
            }
            std::filesystem::create_directories(output.parent_path().empty() ? std::filesystem::path(".") : output.parent_path());
            Diagnostics d;
            if (!NqriBackend{}.emitModule(compilation.nir, compilation.modules.get(), output, d)) { d.print(path.string()); return 1; }
            std::cout << "emitted Stage-1 NQRI seed candidate (provenance not yet verified): " << output << "\n";
            return 0;
        }
        if (cmd == "nqri") {
            std::filesystem::path output = argc >= 4 && argv[3][0] != '-' ? std::filesystem::path(argv[3]) : std::filesystem::path("build") / (selected->projectName + ".nqri");
            if (output.extension().empty()) output += ".nqri";
            if (output.extension() != ".nqri") {
                std::cerr << "NQR-B9028: nqri output must use the .nqri extension\n";
                return 1;
            }
            std::filesystem::create_directories(output.parent_path().empty() ? std::filesystem::path(".") : output.parent_path());
            Diagnostics d;
            if (!NqriBackend{}.emitModule(compilation.nir, compilation.modules.get(), output, d)) { d.print(path.string()); return 1; }
            std::cout << "emitted portable NQRI module: " << output << "\n";
            return 0;
        }
        if (cmd == "wasm") {
            std::filesystem::path output = argc >= 4 && argv[3][0] != '-' ? std::filesystem::path(argv[3]) : std::filesystem::path("build") / (selected->projectName + ".wasm");
            if (output.extension().empty()) output += ".wasm";
            if (output.extension() != ".wasm") {
                std::cerr << "NQR-WASM1030: WASM output must use the .wasm extension\n";
                return 1;
            }
            Diagnostics d;
            if (!WasmBackend{}.emitModule(compilation.nir, output, d)) { d.print(path.string()); return 1; }
            std::cout << "emitted WebAssembly from Noqeri NIR: " << output
                      << "\nsource->nir->wasm=direct\n";
            return 0;
        }
        if (cmd == "web") {
            std::filesystem::path output = argc >= 4 && argv[3][0] != '-' ? std::filesystem::path(argv[3]) : std::filesystem::path("build") / (selected->projectName + ".mjs");
            if (output.extension().empty()) output += ".mjs";
            if (output.extension() != ".mjs") {
                std::cerr << "NQR-W7005: web output must use the .mjs extension\n";
                return 1;
            }
            std::filesystem::create_directories(output.parent_path().empty() ? std::filesystem::path(".") : output.parent_path());
            Diagnostics d;
            if (!WebBackend{}.emitModule(compilation.ast, output, d)) { d.print(path.string()); return 1; }
            std::cout << "emitted Noqeri browser ES module: " << output << "\n";
            return 0;
        }
        if (cmd == "emit-c") {
            std::filesystem::path output = argc >= 4 && argv[3][0] != '-' ?
                std::filesystem::path(argv[3]) :
                std::filesystem::path("build") / (selected->projectName + ".c");
            if (output.extension().empty()) output += ".c";
            if (output.extension() != ".c") {
                std::cerr << "NQR-C8200: emit-c output must use the .c extension\n";
                return 1;
            }
            Diagnostics d;
            std::filesystem::path selfhostBin;
            for (const char* cand : {"build-selfhost-native/noqeri-stage4-native", "build-selfhost-native/noqeri"}) {
                if (std::filesystem::is_regular_file(cand)) { selfhostBin = cand; break; }
            }
            if (selfhostBin.empty()) {
                d.error("NQR-C8201", {}, "selfhost compiler not found for `emit-c` (run scripts/bootstrap-native.sh)");
                d.print(path.string()); return 1;
            }
            const auto proc = ProcessRunner{}.run(selfhostBin, {"emit-c", path.string(), output.string()}, d);
            if (!proc.launched || proc.exitCode != 0) {
                d.print(path.string()); return 1;
            }
            std::cout << "emitted portable C11 from typed Noqeri NIR: " << output
                      << "\nexecution=native-via-C11-toolchain"
                      << "\ncoverage=scalar-functions-arithmetic-branches-casts-print\n";
            return 0;
        }
        if (cmd == "build" || cmd == "build-exe" || cmd == "build-lib") {
            std::string backendMode = cmd == "build-lib" ? "c" : "llvm";
            bool explicitBackend = cmd == "build-lib";
            std::vector<std::string> extraCInputs;
            std::vector<std::string> extraLinkLibs;
            std::vector<std::string> extraLinkDirs;
            std::vector<std::string> extraIncludeDirs;
            collectManifestNative(path, extraCInputs, extraLinkLibs, extraLinkDirs, extraIncludeDirs);
            for (int i = 2; i < argc; ++i) {
                const std::string arg = argv[i];
                if (arg == "--backend=llvm") { backendMode = "llvm"; explicitBackend = true; }
                else if (arg == "--backend=llvm-direct") { backendMode = "llvm-direct"; explicitBackend = true; }
                else if (arg == "--backend=c") { backendMode = "c"; explicitBackend = true; }
                else if (arg == "--backend=native") { backendMode = "native"; explicitBackend = true; }
                else if (arg.rfind("--link=", 0) == 0) extraCInputs.push_back(arg.substr(7));
                else if (arg == "--link" && i + 1 < argc) extraCInputs.push_back(argv[++i]);
                else if (arg.rfind("-l", 0) == 0 && arg.size() > 2) extraLinkLibs.push_back(arg);
                else if (arg.rfind("-L", 0) == 0 && arg.size() > 2) extraLinkDirs.push_back(arg);
                else if (arg.rfind("-I", 0) == 0 && arg.size() > 2) extraIncludeDirs.push_back(arg);
            }
            if (cmd == "build-lib") options.staticLink = false;
            if (!explicitBackend && (!extraCInputs.empty() || !extraLinkLibs.empty() || !extraLinkDirs.empty())) {
                backendMode = "llvm";
            }
            std::filesystem::path output = argc >= 4 && argv[3][0] != '-' ? std::filesystem::path(argv[3]) :
                std::filesystem::path("build") / (selected->projectName +
#if defined(_WIN32)
                    (cmd == "build-exe" ? ".exe" : cmd == "build-lib" ? ".dll" : ".s")
#elif defined(__APPLE__)
                    (cmd == "build-exe" ? "" : cmd == "build-lib" ? ".dylib" : ".s")
#else
                    (cmd == "build-exe" ? "" : cmd == "build-lib" ? ".so" : ".s")
#endif
                );
            if (backendMode == "native") {
                std::cerr << "NQR-K5122: the Direct Native backend was retired; use --backend=llvm or --backend=c compatibility mode\n";
                return 2;
            }
            if (cmd == "build-exe" && (output.extension() == ".s" || output.extension() == ".o")) {
                std::cerr << "NQR-K5123: build-exe output must name an executable, not assembly or object code\n";
                return 2;
            }
            if (cmd == "build-lib" && output.extension() != ".so" && output.extension() != ".dylib" && output.extension() != ".dll" && output.extension() != ".a") {
                output += ".so";
            }
            if (backendMode == "llvm" || backendMode == "llvm-direct") {
                if (output.extension().empty() && cmd != "build-exe") output += ".s";
                if (!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path());
                Diagnostics d;
                auto isa=parseIsa(options.isa);
                if (!isa) { std::cerr << "NQR-K5124: unknown ISA profile: " << options.isa << "\n"; return 2; }
                ToolchainOptions toolchain;
                toolchain.isa=*isa; toolchain.optimization=options.optimization;
                toolchain.directLlvm=backendMode=="llvm-direct";
                toolchain.sourcePath=path;
                toolchain.thinLto=options.thinLto; toolchain.staticLink=options.staticLink;
                toolchain.release=options.release; toolchain.freestanding=options.freestanding;
                toolchain.visibilityHidden=options.visibilityHidden;
                toolchain.linkerScript=options.linkerScript;
                toolchain.mapFile=options.mapFile;
                toolchain.embeddedAssets=options.embeddedAssets;
                toolchain.skipValidation=true;
                toolchain.timePasses=profileBuild;
                const auto isSharedOut = output.extension() == ".so" || output.extension() == ".dylib" || output.extension() == ".dll";
                const auto isStaticOut = output.extension() == ".a";
                const std::string optFlagStr = options.optimization == OptimizationLevel::O0 ? "-O0" :
                    options.optimization == OptimizationLevel::O2 ? "-O2" : options.optimization == OptimizationLevel::O3 ? "-O3" :
                    options.optimization == OptimizationLevel::Os ? "-Os" : options.optimization == OptimizationLevel::Oz ? "-Oz" : "-O1";
                std::vector<std::filesystem::path> llvmTempObjects;
                auto cleanupTempObjs = [&]() {
                    std::error_code ec;
                    for (const auto& obj : llvmTempObjects) std::filesystem::remove(obj, ec);
                };
                const char* llvmEnv = std::getenv("NOQERI_LLVM");
                const std::string ccTool = (llvmEnv && *llvmEnv) ? llvmEnv : "clang";
                const auto ffiStart=std::chrono::steady_clock::now();
                size_t rustCrateCount = 0;
                for (const auto& inp : extraCInputs) {
                    const std::filesystem::path inpPath(inp);
                    const auto ext = inpPath.extension().string();
                    if (ext == ".zig") {
                        const char* zigEnv = std::getenv("NOQERI_ZIG");
                        std::string zigTool = (zigEnv && *zigEnv) ? zigEnv : "zig";
                        if (ProcessRunner{}.run("sh", {"-c", "command -v " + zigTool + " >/dev/null 2>&1"}, d).exitCode != 0) {
                            if (std::filesystem::exists("/tmp/toolchains/zig-linux-x86_64-0.13.0/zig"))
                                zigTool = "/tmp/toolchains/zig-linux-x86_64-0.13.0/zig";
                        }
                        const auto zigObj = output.parent_path() / ("." + output.stem().string() + "." + inpPath.stem().string() + ".zig.o");
                        const auto zproc = ProcessRunner{}.run(zigTool, {"build-obj", std::filesystem::absolute(inpPath).string(), "-OReleaseFast", "-femit-bin=" + std::filesystem::absolute(zigObj).string()}, d);
                        if (!zproc.launched || zproc.exitCode != 0) {
                            cleanupTempObjs();
                            std::cerr << "NQR-K5126: Zig library compilation failed for " << inp << "\n";
                            return 1;
                        }
                        llvmTempObjects.push_back(zigObj);
                        toolchain.extraLinkInputs.push_back(zigObj);
                    } else if (ext == ".rs") {
                        const char* rustcEnv = std::getenv("NOQERI_RUSTC");
                        const std::string rustcTool = (rustcEnv && *rustcEnv) ? rustcEnv : "rustc";
                        const auto rsLib = output.parent_path() / ("." + output.stem().string() + ".rs" + std::to_string(rustCrateCount++) + ".lib" + inpPath.stem().string() + ".a");
                        const auto rproc = ProcessRunner{}.run(rustcTool, {"--crate-type", "staticlib", "--edition", "2021", "-C", "opt-level=3", "-C", "panic=abort", "-C", "force-unwind-tables=no", std::filesystem::absolute(inpPath).string(), "-o", std::filesystem::absolute(rsLib).string()}, d);
                        if (!rproc.launched || rproc.exitCode != 0) {
                            cleanupTempObjs();
                            std::cerr << "NQR-K5128: Rust library compilation failed for " << inp << "\n";
                            return 1;
                        }
                        llvmTempObjects.push_back(rsLib);
                        toolchain.extraLinkInputs.push_back(rsLib);
                        if (rustCrateCount == 2) {
                            toolchain.extraLinkFlags.emplace_back("-Wl,--allow-multiple-definition");
                        }
                    } else if (ext == ".c") {
                        const auto cObj = output.parent_path() / ("." + output.stem().string() + "." + inpPath.stem().string() + ".c.o");
                        std::vector<std::string> cArgs{optFlagStr, "-ffunction-sections", "-fdata-sections", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-c"};
                        if (isSharedOut || isStaticOut) cArgs.emplace_back("-fPIC");
                        for (const auto& inc : extraIncludeDirs) cArgs.push_back(inc);
                        cArgs.push_back(std::filesystem::absolute(inpPath).string());
                        cArgs.emplace_back("-o");
                        cArgs.push_back(std::filesystem::absolute(cObj).string());
                        const auto cproc = ProcessRunner{}.run(ccTool, cArgs, d);
                        if (!cproc.launched || cproc.exitCode != 0) {
                            cleanupTempObjs();
                            std::cerr << "NQR-K5127: C library compilation failed for " << inp << "\n";
                            return 1;
                        }
                        llvmTempObjects.push_back(cObj);
                        toolchain.extraLinkInputs.push_back(cObj);
                    } else if (ext == ".cpp" || ext == ".cc" || ext == ".cxx") {
                        const auto cppObj = output.parent_path() / ("." + output.stem().string() + "." + inpPath.stem().string() + ".cpp.o");
                        std::vector<std::string> cppArgs{"-std=c++17", optFlagStr, "-ffunction-sections", "-fdata-sections", "-c"};
                        if (isSharedOut || isStaticOut) cppArgs.emplace_back("-fPIC");
                        for (const auto& inc : extraIncludeDirs) cppArgs.push_back(inc);
                        cppArgs.push_back(std::filesystem::absolute(inpPath).string());
                        cppArgs.emplace_back("-o");
                        cppArgs.push_back(std::filesystem::absolute(cppObj).string());
                        const auto cproc = ProcessRunner{}.run("clang++", cppArgs, d);
                        if (!cproc.launched || cproc.exitCode != 0) {
                            cleanupTempObjs();
                            std::cerr << "NQR-K5127: C++ library compilation failed for " << inp << "\n";
                            return 1;
                        }
                        llvmTempObjects.push_back(cppObj);
                        toolchain.extraLinkInputs.push_back(cppObj);
                        toolchain.extraLinkFlags.emplace_back("-lstdc++");
                    } else {
                        toolchain.extraLinkInputs.push_back(inpPath);
                    }
                }
                for (const auto& ldir : extraLinkDirs) toolchain.extraLinkFlags.push_back(ldir);
                for (const auto& llib : extraLinkLibs) toolchain.extraLinkFlags.push_back(llib);
                reportBuild("llvm_ffi_build",ffiStart);
                const auto etchStart=std::chrono::steady_clock::now();
                std::vector<EtchInstance> etch;
                if (!EtchSpecializer{}.specialize(compilation.nir,*isa,&etch,d)) {
                    cleanupTempObjs();
                    d.print(path.string()); return 1;
                }
                reportBuild("etch_specialization",etchStart);
                const bool emitted = UnifiedAotBackend{}.emit(compilation.nir, output, toolchain, d);
                cleanupTempObjs();
                if (!emitted) {
                    d.print(path.string()); return 1;
                }
                std::cout << (cmd == "build-exe" ? "built LLVM AOT executable: " : "emitted LLVM AOT artifact: ")
                          << output << "\nbackend=" << backendMode << "\nisa=" << options.isa
                          << "\nthinlto=" << (options.thinLto ? "on" : "off")
                          << "\nstatic=" << (options.staticLink ? "on" : "off") << "\nentry=noqeri_entry(noqeri_abi*)\n";
                return 0;
            }
            if (backendMode != "c") {
                std::cerr << "NQR-K5125: unsupported backend: " << backendMode << "\n";
                return 2;
            }
            if (output.extension().empty() && cmd != "build-exe") output += ".s";
            if (!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path());
            const auto tempC = output.parent_path() / ("." + output.stem().string() + ".c-compat-tmp.c");
            Diagnostics d;
            const auto lowerStart=std::chrono::steady_clock::now();
            std::filesystem::path selfhostBin;
            for (const char* cand : {"build-selfhost-native/noqeri-stage4-native", "build-selfhost-native/noqeri", "build-selfhost-native/noqeri-stage4-native.exe", "build-selfhost-native/noqeri.exe"}) {
                if (std::filesystem::is_regular_file(cand)) { selfhostBin = cand; break; }
            }
            if (selfhostBin.empty()) {
                d.error("NQR-C8201", {}, "selfhost compiler not found for `emit-c` (run scripts/bootstrap-native.sh)");
                d.print(path.string()); return 1;
            }
            const auto emitProc = ProcessRunner{}.run(selfhostBin, {"emit-c", path.string(), tempC.string()}, d);
            if (!emitProc.launched || emitProc.exitCode != 0) { d.print(path.string()); return 1; }
            if(!appendEmbeddedAssets(tempC,options.embeddedAssets,d)){std::error_code ec;std::filesystem::remove(tempC,ec);d.print(path.string());return 1;}
            reportBuild("c_lowering",lowerStart);
            const auto ffiStart=std::chrono::steady_clock::now();
            const std::string optLevel = options.optimization == OptimizationLevel::O0 ? "-O0" :
                options.optimization == OptimizationLevel::O2 ? "-O2" : options.optimization == OptimizationLevel::O3 ? "-O3" :
                options.optimization == OptimizationLevel::Os ? "-Os" : options.optimization == OptimizationLevel::Oz ? "-Oz" : "-O1";
            const char* configuredCompiler=std::getenv("NOQERI_C_COMPILER");
            const char* libcEnv=std::getenv("NOQERI_LIBC");
            const bool isSharedLib = output.extension() == ".so" || output.extension() == ".dylib" || output.extension() == ".dll";
            const bool isStaticLib = output.extension() == ".a";
            const bool isExe = !isSharedLib && !isStaticLib && output.extension()!=".s" && output.extension()!=".o";
            const auto requiredLibs = (isExe || isSharedLib) ? PortableCBackend::requiredLibraries(compilation.nir) : std::vector<std::string>{};
            const bool useMusl = isExe && options.staticLink && requiredLibs.empty() && !options.freestanding && !(configuredCompiler&&*configuredCompiler) &&
                (!libcEnv||std::string(libcEnv)!="glibc") &&
                ProcessRunner{}.run("sh",{"-c","command -v musl-gcc >/dev/null 2>&1"},d).exitCode==0;
            const std::string compilerTool=(configuredCompiler&&*configuredCompiler)?configuredCompiler:(useMusl?"musl-gcc":"gcc");
            std::vector<std::string> compileArgs{optLevel,"-fno-strict-aliasing","-fwrapv","-fno-math-errno",
                "-ffunction-sections","-fdata-sections","-g0","-fno-unwind-tables","-fno-asynchronous-unwind-tables"};
            const auto exeDir = std::filesystem::absolute(argv[0]).parent_path();
            if (std::filesystem::is_regular_file(exeDir / "../Include/noqeri/version.hpp")) {
                compileArgs.emplace_back("-I"); compileArgs.push_back((exeDir / "../Include").string());
            } else if (std::filesystem::is_regular_file("Include/noqeri/version.hpp")) {
                compileArgs.emplace_back("-I"); compileArgs.push_back(std::filesystem::absolute("Include").string());
            }
            if (options.freestanding) {
                compileArgs.emplace_back("-ffreestanding");
                compileArgs.emplace_back("-fno-stack-protector");
#if defined(__x86_64__) || defined(_M_X64)
                compileArgs.emplace_back("-mno-red-zone");
#endif
            }
            if (options.optimization==OptimizationLevel::O2||options.optimization==OptimizationLevel::O3||
                options.optimization==OptimizationLevel::Os||options.optimization==OptimizationLevel::Oz)
                compileArgs.emplace_back("-fomit-frame-pointer");
            if (options.optimization==OptimizationLevel::O3) {
                compileArgs.emplace_back("-ftree-vectorize");
                compileArgs.emplace_back("-ffp-contract=fast");
            }
            if (options.visibilityHidden) compileArgs.emplace_back("-fvisibility=hidden");
            if (output.extension()==".s") { compileArgs.emplace_back("-DNOQERI_NO_MAIN"); compileArgs.emplace_back("-S"); }
            else if (output.extension()==".o") { compileArgs.emplace_back("-DNOQERI_NO_MAIN"); compileArgs.emplace_back("-c"); }
            else if (isSharedLib) {
                compileArgs.emplace_back("-DNOQERI_NO_MAIN");
#if !defined(_WIN32)
                compileArgs.emplace_back("-fPIC");
#endif
                compileArgs.emplace_back("-shared");
            } else if (isStaticLib) {
                compileArgs.emplace_back("-DNOQERI_NO_MAIN");
#if !defined(_WIN32)
                compileArgs.emplace_back("-fPIC");
#endif
                compileArgs.emplace_back("-c");
            }
            bool hasSharedRuntime = false;
            for (const auto& lib : requiredLibs) {
                const auto candidateA = exeDir / ("lib" + lib + ".a");
                const auto candidateLib = exeDir / "../lib" / ("lib" + lib + ".a");
                if (!std::filesystem::is_regular_file(candidateA) && !std::filesystem::is_regular_file(candidateLib)) {
                    std::string dashLib = lib;
                    std::replace(dashLib.begin(), dashLib.end(), '_', '-');
                    if (std::filesystem::is_regular_file(exeDir / ("lib" + dashLib + ".so")) ||
                        std::filesystem::is_regular_file(exeDir / "../lib" / ("lib" + dashLib + ".so"))) {
                        hasSharedRuntime = true;
                        break;
                    }
                }
            }
            if (isExe) {
                if (options.freestanding) {
                    compileArgs.emplace_back("-nostdlib");
                    compileArgs.emplace_back("-static");
#if !defined(__APPLE__) && !defined(_WIN32)
#if defined(__linux__) && (defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || (defined(__riscv) && __riscv_xlen == 64))
                    compileArgs.emplace_back("-Wl,-e,_start");
#else
                    compileArgs.emplace_back("-Wl,-e,noqeri_entry");
#endif
                    if (!options.linkerScript.empty()) compileArgs.emplace_back("-Wl,-T," + options.linkerScript.string());
#endif
                } else if (options.staticLink && !hasSharedRuntime) compileArgs.emplace_back("-static");
#if defined(__APPLE__)
                compileArgs.emplace_back("-Wl,-dead_strip");
#elif !defined(_WIN32)
                compileArgs.emplace_back("-Wl,--gc-sections");
                compileArgs.emplace_back("-Wl,--as-needed");
                compileArgs.emplace_back("-Wl,--strip-debug");
                if (!options.mapFile.empty()) compileArgs.emplace_back("-Wl,-Map=" + options.mapFile.string());
#endif
            }
            if(!options.embeddedAssets.empty()&&output.extension()!=".s"&&output.extension()!=".o"){
#if defined(__APPLE__)
                compileArgs.emplace_back("-Wl,-u,_nq_embedded_asset_lookup");
#elif !defined(_WIN32)
                compileArgs.emplace_back("-Wl,--undefined=nq_embedded_asset_lookup");
#endif
            }
            compileArgs.push_back(std::filesystem::absolute(tempC).string());
            for (const auto& inc : extraIncludeDirs) compileArgs.push_back(inc);
            std::vector<std::filesystem::path> tempObjects;
            bool needsStdCpp = !requiredLibs.empty();
            size_t cRustCount = 0;
            for (const auto& inp : extraCInputs) {
                const std::filesystem::path inpPath(inp);
                const auto ext = inpPath.extension().string();
                if (ext == ".zig") {
                    const char* zigEnv = std::getenv("NOQERI_ZIG");
                    std::string zigTool = (zigEnv && *zigEnv) ? zigEnv : "zig";
                    if (ProcessRunner{}.run("sh", {"-c", "command -v " + zigTool + " >/dev/null 2>&1"}, d).exitCode != 0) {
                        if (std::filesystem::exists("/tmp/toolchains/zig-linux-x86_64-0.13.0/zig"))
                            zigTool = "/tmp/toolchains/zig-linux-x86_64-0.13.0/zig";
                    }
                    const auto zigObj = output.parent_path() / ("." + output.stem().string() + "." + inpPath.stem().string() + ".zig.o");
                    std::vector<std::string> zigArgs{"build-obj", std::filesystem::absolute(inpPath).string(), "-OReleaseFast", "-femit-bin=" + std::filesystem::absolute(zigObj).string()};
                    const auto zproc = ProcessRunner{}.run(zigTool, zigArgs, d);
                    if (!zproc.launched || zproc.exitCode != 0) {
                        std::error_code ec; std::filesystem::remove(tempC, ec);
                        std::cerr << "NQR-K5126: Zig library compilation failed for " << inp << "\n";
                        return 1;
                    }
                    tempObjects.push_back(zigObj);
                    compileArgs.push_back(std::filesystem::absolute(zigObj).string());
                } else if (ext == ".rs") {
                    const char* rustcEnv = std::getenv("NOQERI_RUSTC");
                    const std::string rustcTool = (rustcEnv && *rustcEnv) ? rustcEnv : "rustc";
                    const auto rsLib = output.parent_path() / ("." + output.stem().string() + ".rs" + std::to_string(cRustCount++) + ".lib" + inpPath.stem().string() + ".a");
                    const auto rproc = ProcessRunner{}.run(rustcTool, {"--crate-type", "staticlib", "--edition", "2021", "-C", "opt-level=3", "-C", "panic=abort", "-C", "force-unwind-tables=no", std::filesystem::absolute(inpPath).string(), "-o", std::filesystem::absolute(rsLib).string()}, d);
                    if (!rproc.launched || rproc.exitCode != 0) {
                        std::error_code ec; std::filesystem::remove(tempC, ec);
                        std::cerr << "NQR-K5128: Rust library compilation failed for " << inp << "\n";
                        return 1;
                    }
                    tempObjects.push_back(rsLib);
                    compileArgs.push_back(std::filesystem::absolute(rsLib).string());
                    if (cRustCount == 2 && (isExe || isSharedLib)) {
                        compileArgs.push_back("-Wl,--allow-multiple-definition");
                    }
                } else if (ext == ".cpp" || ext == ".cc" || ext == ".cxx") {
                    const auto cppObj = output.parent_path() / ("." + output.stem().string() + "." + inpPath.stem().string() + ".cpp.o");
                    std::vector<std::string> cppArgs{"-std=c++17", optLevel, "-c"};
                    if (isSharedLib || isStaticLib) cppArgs.emplace_back("-fPIC");
                    for (const auto& inc : extraIncludeDirs) cppArgs.push_back(inc);
                    cppArgs.push_back(std::filesystem::absolute(inpPath).string());
                    cppArgs.emplace_back("-o");
                    cppArgs.push_back(std::filesystem::absolute(cppObj).string());
                    const auto cproc = ProcessRunner{}.run("g++", cppArgs, d);
                    if (!cproc.launched || cproc.exitCode != 0) {
                        std::error_code ec; std::filesystem::remove(tempC, ec);
                        std::cerr << "NQR-K5127: C++ library compilation failed for " << inp << "\n";
                        return 1;
                    }
                    tempObjects.push_back(cppObj);
                    compileArgs.push_back(std::filesystem::absolute(cppObj).string());
                    needsStdCpp = true;
                } else {
                    compileArgs.push_back(inp);
                }
            }
            if (!isStaticLib) {
                for (const auto& ldir : extraLinkDirs) compileArgs.push_back(ldir);
                for (const auto& lib : requiredLibs) {
                    const auto candidateA = exeDir / ("lib" + lib + ".a");
                    const auto candidateLib = exeDir / "../lib" / ("lib" + lib + ".a");
                    std::string dashLib = lib;
                    std::replace(dashLib.begin(), dashLib.end(), '_', '-');
                    const auto candidateSo = exeDir / ("lib" + dashLib + ".so");
                    const auto candidateLibSo = exeDir / "../lib" / ("lib" + dashLib + ".so");
                    if (std::filesystem::is_regular_file(candidateA)) compileArgs.push_back(candidateA.string());
                    else if (std::filesystem::is_regular_file(candidateLib)) compileArgs.push_back(candidateLib.string());
                    else if (std::filesystem::is_regular_file(candidateSo)) {
                        compileArgs.push_back(candidateSo.string());
                        compileArgs.push_back("-Wl,-rpath," + exeDir.string());
                    } else if (std::filesystem::is_regular_file(candidateLibSo)) {
                        compileArgs.push_back(candidateLibSo.string());
                        compileArgs.push_back("-Wl,-rpath," + (exeDir / "../lib").string());
                    } else compileArgs.push_back("-l" + lib);
                }
                if (needsStdCpp) compileArgs.emplace_back("-lstdc++");
#if !defined(_WIN32)
                // The compute archive includes math kernels and the Swarm worker pool.
                // Put its system dependencies after the archive for --as-needed linkers.
                if (std::find(requiredLibs.begin(), requiredLibs.end(), "noqeri_compute_runtime") != requiredLibs.end()) {
                    compileArgs.emplace_back("-lm");
                    compileArgs.emplace_back("-pthread");
                }
#endif
                for (const auto& llib : extraLinkLibs) compileArgs.push_back(llib);
            }
            const std::filesystem::path staticObjPath = output.parent_path() / ("." + output.stem().string() + ".static.o");
            compileArgs.emplace_back("-o");
            compileArgs.push_back(std::filesystem::absolute(isStaticLib ? staticObjPath : output).string());
            reportBuild("c_ffi_and_setup",ffiStart);
            const auto ccStart=std::chrono::steady_clock::now();
            const auto process=ProcessRunner{}.run(compilerTool,compileArgs,d);
            reportBuild("c_external_compile_link",ccStart);
            int ret=process.launched?process.exitCode:-1;
            if (ret == 0 && isStaticLib) {
                std::error_code ec; std::filesystem::remove(output, ec);
                std::vector<std::string> arArgs{"rcs", std::filesystem::absolute(output).string(), std::filesystem::absolute(staticObjPath).string()};
                for (const auto& obj : tempObjects) arArgs.push_back(std::filesystem::absolute(obj).string());
                const auto arProc = ProcessRunner{}.run("ar", arArgs, d);
                ret = arProc.launched ? arProc.exitCode : -1;
                std::filesystem::remove(staticObjPath, ec);
            }
            std::error_code ec; std::filesystem::remove(tempC,ec);
            for (const auto& obj : tempObjects) std::filesystem::remove(obj, ec);
            if (ret != 0) { d.print(path.string()); std::cerr << "NQR-K5121: portable C compatibility backend failed with exit code " << ret << "\n"; return 1; }
            std::cout << (cmd == "build-lib" ? "built portable C native library: " : "emitted portable C compatibility artifact: ") << output << "\nbackend=c\nopt=" << optLevel << "\n";
            return 0;
        }
        usage();
        return 1;
    } catch (const std::exception& e) {
        if(jsonCheck) {
            Diagnostics d;
            d.error("NQR-C0001",{},e.what(),"Verify the source path and compiler arguments.");
            std::cout << "{\"schema\":1,\"ok\":false,\"diagnostics\":"
                      << d.toJson() << "}\n";
        } else std::cerr << "NQR-C0001: " << e.what() << "\n";
        return 1;
    }
}
