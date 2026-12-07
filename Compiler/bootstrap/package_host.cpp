#include "noe.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace noe {
namespace {

enum class ManifestTokenKind { Identifier, String, LBrace, RBrace, Colon, Eof };
struct ManifestToken { ManifestTokenKind kind=ManifestTokenKind::Eof; std::string text; std::size_t offset=0; };

class ManifestLexer {
public:
    explicit ManifestLexer(std::string input):input_(std::move(input)){}
    std::vector<ManifestToken> lex(Diagnostics& diagnostics) {
        std::vector<ManifestToken> out;
        for(;;) {
            skipSpaceAndComments(diagnostics);
            if(pos_>=input_.size()) { out.push_back({ManifestTokenKind::Eof,"",pos_}); break; }
            const auto start=pos_;
            const char c=input_[pos_++];
            if(std::isalpha(static_cast<unsigned char>(c))||c=='_') {
                while(pos_<input_.size()) {
                    const char n=input_[pos_];
                    if(!std::isalnum(static_cast<unsigned char>(n))&&n!='_'&&n!='-'&&n!='.')break;
                    ++pos_;
                }
                out.push_back({ManifestTokenKind::Identifier,input_.substr(start,pos_-start),start});
                continue;
            }
            if(c=='"') {
                std::string value;
                bool closed=false;
                while(pos_<input_.size()) {
                    char n=input_[pos_++];
                    if(n=='"'){closed=true;break;}
                    if(n=='\\'&&pos_<input_.size()) {
                        const char e=input_[pos_++];
                        switch(e){case 'n':value+='\n';break;case 'r':value+='\r';break;case 't':value+='\t';break;case '\\':value+='\\';break;case '"':value+='"';break;default:value+=e;break;}
                    } else value+=n;
                }
                if(!closed)diagnostics.error("NQR-PKG6010",{},"unterminated string in project.noqeri");
                out.push_back({ManifestTokenKind::String,std::move(value),start});
                continue;
            }
            if(c=='{'){out.push_back({ManifestTokenKind::LBrace,"{",start});continue;}
            if(c=='}'){out.push_back({ManifestTokenKind::RBrace,"}",start});continue;}
            if(c==':'){out.push_back({ManifestTokenKind::Colon,":",start});continue;}
            diagnostics.error("NQR-PKG6011",{},std::string("unexpected manifest character '")+c+"'");
        }
        return out;
    }
private:
    void skipSpaceAndComments(Diagnostics& diagnostics) {
        for(;;) {
            while(pos_<input_.size()&&std::isspace(static_cast<unsigned char>(input_[pos_])))++pos_;
            if(pos_+1<input_.size()&&input_[pos_]=='/'&&input_[pos_+1]=='/') {
                pos_+=2;while(pos_<input_.size()&&input_[pos_]!='\n')++pos_;continue;
            }
            if(pos_+1<input_.size()&&input_[pos_]=='/'&&input_[pos_+1]=='*') {
                pos_+=2;bool closed=false;while(pos_+1<input_.size()){if(input_[pos_]=='*'&&input_[pos_+1]=='/'){pos_+=2;closed=true;break;}++pos_;}
                if(!closed)diagnostics.error("NQR-PKG6012",{},"unterminated block comment in project.noqeri");
                continue;
            }
            break;
        }
    }
    std::string input_;
    std::size_t pos_=0;
};

class ManifestParser {
public:
    ManifestParser(std::vector<ManifestToken> tokens,Diagnostics& diagnostics):tokens_(std::move(tokens)),diagnostics_(diagnostics){}
    std::optional<ProjectManifest> parse() {
        ProjectManifest manifest;
        bool projectSeen=false;
        while(!check(ManifestTokenKind::Eof)) {
            if(!check(ManifestTokenKind::Identifier)){fail("expected manifest block name");return std::nullopt;}
            const auto block=advance().text;
            if(!consume(ManifestTokenKind::LBrace,"expected '{' after manifest block"))return std::nullopt;
            if(block=="project"||block=="package") { parseProject(manifest); projectSeen=true; }
            else if(block=="dependencies"||block=="devDependencies") parseDependencies(manifest);
            else skipBlock();
            if(diagnostics_.hasErrors())return std::nullopt;
        }
        if(!projectSeen){diagnostics_.error("NQR-PKG6001",{},"project.noqeri must contain a project { ... } block");return std::nullopt;}
        return manifest;
    }
private:
    void parseProject(ProjectManifest& manifest) {
        while(!check(ManifestTokenKind::RBrace)&&!check(ManifestTokenKind::Eof)) {
            auto pair=parseStringPair();if(!pair)return;
            const auto&[key,value]=*pair;
            if(key=="name")manifest.name=value;
            else if(key=="version")manifest.version=value;
            else if(key=="edition")manifest.edition=value;
            else if(key=="entry")manifest.entry=value;
            else if(key=="profile")manifest.profile=value;
            else if(key=="target")manifest.target=value;
            else if(key=="registry")manifest.registry=value;
        }
        consume(ManifestTokenKind::RBrace,"expected '}' after project block");
    }
    void parseDependencies(ProjectManifest& manifest) {
        while(!check(ManifestTokenKind::RBrace)&&!check(ManifestTokenKind::Eof)) {
            if(!check(ManifestTokenKind::Identifier)){fail("expected dependency alias");return;}
            const auto alias=advance().text;
            if(!consume(ManifestTokenKind::Colon,"expected ':' after dependency alias"))return;
            DependencySpec spec;spec.package=alias;
            if(check(ManifestTokenKind::String)) {
                const auto value=advance().text;
                auto at=value.rfind('@');
                if(at!=std::string::npos&&at>0){spec.package=value.substr(0,at);spec.version=value.substr(at+1);}else spec.version=value;
            } else if(check(ManifestTokenKind::LBrace)) {
                advance();
                while(!check(ManifestTokenKind::RBrace)&&!check(ManifestTokenKind::Eof)) {
                    auto pair=parseStringPair();if(!pair)return;
                    const auto&[key,value]=*pair;
                    if(key=="package")spec.package=value;
                    else if(key=="version")spec.version=value;
                    else if(key=="checksum")spec.checksum=value;
                    else if(key=="path"){spec.source=DependencySource::Path;spec.location=value;}
                    else if(key=="git"){spec.source=DependencySource::Git;spec.location=value;}
                    else if(key=="registry"){spec.source=DependencySource::Registry;spec.location=value;}
                }
                if(!consume(ManifestTokenKind::RBrace,"expected '}' after dependency specification"))return;
            } else { fail("dependency must be a string or object"); return; }
            if(spec.version.empty()&&spec.source!=DependencySource::Path){diagnostics_.error("NQR-PKG6014",{},"dependency '"+alias+"' requires a version");return;}
            manifest.dependencySpecs[alias]=spec;
            manifest.dependencies[alias]=spec.version;
        }
        consume(ManifestTokenKind::RBrace,"expected '}' after dependencies block");
    }
    std::optional<std::pair<std::string,std::string>> parseStringPair() {
        if(!check(ManifestTokenKind::Identifier)){fail("expected manifest field name");return std::nullopt;}
        const auto key=advance().text;
        if(!consume(ManifestTokenKind::Colon,"expected ':' after manifest field"))return std::nullopt;
        if(!check(ManifestTokenKind::String)){fail("manifest field values must be strings");return std::nullopt;}
        return std::make_pair(key,advance().text);
    }
    void skipBlock(){int depth=1;while(depth>0&&!check(ManifestTokenKind::Eof)){auto k=advance().kind;if(k==ManifestTokenKind::LBrace)++depth;else if(k==ManifestTokenKind::RBrace)--depth;}}
    bool check(ManifestTokenKind kind)const{return tokens_[current_].kind==kind;}
    ManifestToken advance(){return tokens_[current_++];}
    bool consume(ManifestTokenKind kind,const std::string&message){if(check(kind)){advance();return true;}fail(message);return false;}
    void fail(const std::string&message){diagnostics_.error("NQR-PKG6013",{},message);}
    std::vector<ManifestToken>tokens_;Diagnostics&diagnostics_;std::size_t current_=0;
};

bool nqonBareStringSafe(const std::string&value){
    if(value.empty()||value=="true"||value=="false"||value=="null")return false;
    const auto first=static_cast<unsigned char>(value.front());
    if(!std::isalpha(first)&&value.front()!='_')return false;
    if(value.find("//")!=std::string::npos||value.find("/*")!=std::string::npos)return false;
    for(const char raw:value){
        const auto c=static_cast<unsigned char>(raw);
        if(std::isalnum(c)||raw=='_'||raw=='-'||raw=='.'||raw=='/'||raw=='@'||raw==':'||raw=='+')continue;
        return false;
    }
    return true;
}
std::string encodeNqonString(const std::string&value){
    if(nqonBareStringSafe(value))return value;
    std::string out="\"";
    for(const char c:value){
        switch(c){
            case '\\':out+="\\\\";break;
            case '"':out+="\\\"";break;
            case '\n':out+="\\n";break;
            case '\r':out+="\\r";break;
            case '\t':out+="\\t";break;
            default:out+=c;break;
        }
    }
    out+='"';
    return out;
}
void applyNqonProjectField(ProjectManifest&manifest,const std::string&key,const std::string&value){
    if(key=="name")manifest.name=value;
    else if(key=="version")manifest.version=value;
    else if(key=="edition")manifest.edition=value;
    else if(key=="entry")manifest.entry=value;
    else if(key=="profile")manifest.profile=value;
    else if(key=="target")manifest.target=value;
    else if(key=="registry")manifest.registry=value;
}
struct NqonManifestReader {
    const std::string& s;
    std::size_t i=0;
    Diagnostics& diagnostics;

    bool skipTrivia() {
        while(i<s.size()){
            const unsigned char c=static_cast<unsigned char>(s[i]);
            if(c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\v'||c=='\f'){++i;continue;}
            if(c=='/'&&i+1<s.size()&&s[i+1]=='/'){i+=2;while(i<s.size()&&s[i]!='\n')++i;continue;}
            if(c=='/'&&i+1<s.size()&&s[i+1]=='*'){
                i+=2;bool closed=false;
                while(i+1<s.size()){if(s[i]=='*'&&s[i+1]=='/'){i+=2;closed=true;break;}++i;}
                if(!closed){diagnostics.error("NQR-PKG6039",{},"unterminated block comment in project.nqon");return false;}
                continue;
            }
            break;
        }
        return true;
    }
    static bool isBareStop(char c, char nxt) {
        const unsigned char u=static_cast<unsigned char>(c);
        if(u<=0x20||u==0x7f)return true;
        if(c=='"'||c=='\\'||c==','||c=='='||c=='{'||c=='}'||c=='['||c==']')return true;
        if(c=='/'&&(nxt=='/'||nxt=='*'))return true;
        return false;
    }
    std::optional<std::string> parseString() {
        ++i; // '"'
        std::string out;
        while(i<s.size()){
            char c=s[i++];
            if(c=='"')return out;
            if(static_cast<unsigned char>(c)<0x20){diagnostics.error("NQR-PKG6031",{},"unescaped control character in project.nqon string");return std::nullopt;}
            if(c=='\\'){
                if(i>=s.size()){diagnostics.error("NQR-PKG6032",{},"unterminated escape in project.nqon");return std::nullopt;}
                char e=s[i++];
                switch(e){
                    case '"':out+='"';break; case '\\':out+='\\';break; case '/':out+='/';break;
                    case 'b':out+='\b';break; case 'f':out+='\f';break; case 'n':out+='\n';break;
                    case 'r':out+='\r';break; case 't':out+='\t';break;
                    default:out+=e;break;
                }
            } else out+=c;
        }
        diagnostics.error("NQR-PKG6031",{},"unterminated string in project.nqon");
        return std::nullopt;
    }
    std::optional<std::string> parseKey() {
        if(!skipTrivia())return std::nullopt;
        if(i>=s.size())return std::nullopt;
        if(s[i]=='"')return parseString();
        const unsigned char first=static_cast<unsigned char>(s[i]);
        if(!std::isalpha(first)&&s[i]!='_'){diagnostics.error("NQR-PKG6035",{},"expected key in project.nqon");return std::nullopt;}
        const std::size_t start=i++;
        while(i<s.size()){
            const unsigned char c=static_cast<unsigned char>(s[i]);
            if(std::isalnum(c)||s[i]=='_'||s[i]=='-')++i;
            else break;
        }
        return s.substr(start,i-start);
    }
    std::optional<std::string> parseScalar() {
        if(!skipTrivia())return std::nullopt;
        if(i>=s.size()){diagnostics.error("NQR-PKG6030",{},"unexpected end of project.nqon value");return std::nullopt;}
        if(s[i]=='"')return parseString();
        const std::size_t start=i;
        while(i<s.size()){
            char nxt=(i+1<s.size())?s[i+1]:'\0';
            if(isBareStop(s[i],nxt))break;
            ++i;
        }
        if(i==start){diagnostics.error("NQR-PKG6030",{},"NQON manifest value is empty");return std::nullopt;}
        return s.substr(start,i-start);
    }
    bool skipArray() {
        ++i; // '['
        for(;;){
            if(!skipTrivia())return false;
            if(i>=s.size()){diagnostics.error("NQR-PKG6040",{},"unterminated array in project.nqon");return false;}
            if(s[i]==']'){++i;return true;}
            if(!skipValue())return false;
            if(!skipTrivia())return false;
            if(i<s.size()&&s[i]==',')++i;
        }
    }
    bool skipObject() {
        ++i; // '{'
        for(;;){
            if(!skipTrivia())return false;
            if(i>=s.size()){diagnostics.error("NQR-PKG6037",{},"unterminated object in project.nqon");return false;}
            if(s[i]=='}'){++i;return true;}
            if(!parseKey())return false;
            if(!skipTrivia())return false;
            if(i<s.size()&&s[i]=='='){++i;if(!skipValue())return false;}
            else if(i<s.size()&&s[i]=='{'){if(!skipObject())return false;}
            else{diagnostics.error("NQR-PKG6035",{},"expected '=' or '{' in project.nqon");return false;}
            if(!skipTrivia())return false;
            if(i<s.size()&&s[i]==',')++i;
        }
    }
    bool skipValue() {
        if(!skipTrivia())return false;
        if(i>=s.size()){diagnostics.error("NQR-PKG6030",{},"expected value in project.nqon");return false;}
        if(s[i]=='[')return skipArray();
        if(s[i]=='{')return skipObject();
        return parseScalar().has_value();
    }
    bool parsePackagesBlock(ProjectManifest& manifest) {
        ++i; // '{'
        for(;;){
            if(!skipTrivia())return false;
            if(i>=s.size()){diagnostics.error("NQR-PKG6037",{},"unterminated packages block in project.nqon");return false;}
            if(s[i]=='}'){++i;return true;}
            auto key=parseKey();
            if(!key)return false;
            if(!skipTrivia())return false;
            if(i>=s.size()){diagnostics.error("NQR-PKG6035",{},"expected '=' or '{' after package '"+*key+"' in project.nqon");return false;}
            DependencySpec spec;
            if(s[i]=='{'){
                ++i;
                while(true){
                    if(!skipTrivia())return false;
                    if(i>=s.size()){diagnostics.error("NQR-PKG6037",{},"unterminated package object in project.nqon");return false;}
                    if(s[i]=='}'){++i;break;}
                    auto fk=parseKey();if(!fk)return false;
                    if(!skipTrivia()||i>=s.size()||s[i]!='='){diagnostics.error("NQR-PKG6035",{},"expected '=' in package object");return false;}
                    ++i;
                    auto fv=parseScalar();if(!fv)return false;
                    if(*fk=="package")spec.package=*fv;
                    else if(*fk=="version")spec.version=*fv;
                    else if(*fk=="checksum")spec.checksum=*fv;
                    else if(*fk=="path"){spec.source=DependencySource::Path;spec.location=*fv;}
                    else if(*fk=="git"){spec.source=DependencySource::Git;spec.location=*fv;}
                    else if(*fk=="registry"){spec.source=DependencySource::Registry;spec.location=*fv;}
                    if(!skipTrivia())return false;
                    if(i<s.size()&&s[i]==',')++i;
                }
                if(spec.package.empty())spec.package=(key->find('/')!=std::string::npos)?*key:("noqeri/"+*key);
            } else if(s[i]=='='){
                ++i;
                auto val=parseScalar();
                if(!val)return false;
                const auto at=val->rfind('@');
                if(at!=std::string::npos&&at>0&&at+1<val->size()){
                    spec.package=val->substr(0,at);
                    spec.version=val->substr(at+1);
                } else {
                    spec.package=(key->find('/')!=std::string::npos)?*key:("noqeri/"+*key);
                    spec.version=*val;
                }
            } else {
                diagnostics.error("NQR-PKG6035",{},"expected '=' or '{' after package '"+*key+"'");
                return false;
            }
            manifest.dependencySpecs[*key]=spec;
            manifest.dependencies[*key]=spec.version;
            if(!skipTrivia())return false;
            if(i<s.size()&&s[i]==',')++i;
        }
    }
    bool parseStringArray(std::vector<std::string>& out) {
        if(!skipTrivia()||i>=s.size()||s[i]!='['){diagnostics.error("NQR-PKG6040",{},"expected '[' in native array");return false;}
        ++i;
        for(;;){
            if(!skipTrivia())return false;
            if(i>=s.size()){diagnostics.error("NQR-PKG6040",{},"unterminated array in project.nqon");return false;}
            if(s[i]==']'){++i;return true;}
            auto val=parseScalar();
            if(!val)return false;
            out.push_back(*val);
            if(!skipTrivia())return false;
            if(i<s.size()&&s[i]==',')++i;
        }
    }
    bool parseNativeBlock(ProjectManifest& manifest) {
        ++i; // '{'
        for(;;){
            if(!skipTrivia())return false;
            if(i>=s.size()){diagnostics.error("NQR-PKG6037",{},"unterminated native block in project.nqon");return false;}
            if(s[i]=='}'){++i;return true;}
            auto key=parseKey();
            if(!key)return false;
            if(!skipTrivia()||i>=s.size()||s[i]!='='){diagnostics.error("NQR-PKG6035",{},"expected '=' after '"+*key+"' in native block");return false;}
            ++i;
            if(!skipTrivia())return false;
            std::vector<std::string> vals;
            if(i<s.size()&&s[i]=='['){if(!parseStringArray(vals))return false;}
            else{auto v=parseScalar();if(!v)return false;vals.push_back(*v);}
            if(*key=="sources"||*key=="link")manifest.native.sources.insert(manifest.native.sources.end(),vals.begin(),vals.end());
            else if(*key=="include"||*key=="includes")manifest.native.include.insert(manifest.native.include.end(),vals.begin(),vals.end());
            else if(*key=="libs"||*key=="libraries")manifest.native.libs.insert(manifest.native.libs.end(),vals.begin(),vals.end());
            else if(*key=="lib_dirs"||*key=="libdirs")manifest.native.libDirs.insert(manifest.native.libDirs.end(),vals.begin(),vals.end());
            if(!skipTrivia())return false;
            if(i<s.size()&&s[i]==',')++i;
        }
    }
};
std::optional<ProjectManifest> parseNqonProjectManifest(const std::string&source,Diagnostics&diagnostics){
    ProjectManifest manifest;
    NqonManifestReader reader{source,0,diagnostics};
    if(!reader.skipTrivia())return std::nullopt;
    bool explicitTop=false;
    if(reader.i<source.size()&&source[reader.i]=='{'){explicitTop=true;++reader.i;}
    for(;;){
        if(!reader.skipTrivia())return std::nullopt;
        if(!explicitTop&&reader.i>=source.size())break;
        if(explicitTop&&reader.i<source.size()&&source[reader.i]=='}'){++reader.i;break;}
        if(reader.i>=source.size()){diagnostics.error("NQR-PKG6037",{},"unterminated root object in project.nqon");return std::nullopt;}
        auto key=reader.parseKey();
        if(!key)return std::nullopt;
        if(!reader.skipTrivia()||reader.i>=source.size()){diagnostics.error("NQR-PKG6035",{},"expected '=' or '{' after '"+*key+"' in project.nqon");return std::nullopt;}
        if(source[reader.i]=='{'){
            if(*key=="packages"||*key=="dependencies"){if(!reader.parsePackagesBlock(manifest))return std::nullopt;}
            else if(*key=="native"){if(!reader.parseNativeBlock(manifest))return std::nullopt;}
            else{if(!reader.skipObject())return std::nullopt;}
        } else if(source[reader.i]=='='){
            ++reader.i;
            if(!reader.skipTrivia())return std::nullopt;
            if(reader.i<source.size()&&source[reader.i]=='{'){
                if(*key=="packages"||*key=="dependencies"){if(!reader.parsePackagesBlock(manifest))return std::nullopt;}
                else if(*key=="native"){if(!reader.parseNativeBlock(manifest))return std::nullopt;}
                else{if(!reader.skipObject())return std::nullopt;}
            } else if(reader.i<source.size()&&source[reader.i]=='['){
                if(!reader.skipArray())return std::nullopt;
            } else {
                auto val=reader.parseScalar();
                if(!val)return std::nullopt;
                applyNqonProjectField(manifest,*key,*val);
            }
        } else {
            diagnostics.error("NQR-PKG6035",{},"expected '=' or '{' in project.nqon");
            return std::nullopt;
        }
        if(!reader.skipTrivia())return std::nullopt;
        if(reader.i<source.size()&&source[reader.i]==',')++reader.i;
    }
    if(manifest.name.empty()){diagnostics.error("NQR-PKG6038",{},"project.nqon requires a name");return std::nullopt;}
    return manifest;
}

class Sha256 {
public:
    Sha256(){reset();}
    void update(const unsigned char*data,std::size_t len){for(std::size_t i=0;i<len;++i){buffer_[bufferLength_++]=data[i];if(bufferLength_==64){transform();bitLength_+=512;bufferLength_=0;}}}
    void update(std::string_view value){update(reinterpret_cast<const unsigned char*>(value.data()),value.size());}
    std::string finish(){std::size_t i=bufferLength_;buffer_[i++]=0x80;if(i>56){while(i<64)buffer_[i++]=0;transform();i=0;}while(i<56)buffer_[i++]=0;bitLength_+=static_cast<std::uint64_t>(bufferLength_)*8;for(int j=7;j>=0;--j)buffer_[i++]=static_cast<unsigned char>((bitLength_>>(j*8))&0xff);transform();std::ostringstream out;out<<std::hex<<std::setfill('0');for(auto word:state_)out<<std::setw(8)<<word;reset();return out.str();}
private:
    static std::uint32_t rotr(std::uint32_t x,std::uint32_t n){return(x>>n)|(x<<(32-n));}
    void reset(){state_={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};bufferLength_=0;bitLength_=0;}
    void transform(){static constexpr std::array<std::uint32_t,64>k={0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};std::uint32_t w[64]{};for(std::size_t i=0;i<16;++i)w[i]=(static_cast<std::uint32_t>(buffer_[i*4])<<24)|(static_cast<std::uint32_t>(buffer_[i*4+1])<<16)|(static_cast<std::uint32_t>(buffer_[i*4+2])<<8)|buffer_[i*4+3];for(std::size_t i=16;i<64;++i){auto s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3);auto s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);w[i]=w[i-16]+s0+w[i-7]+s1;}auto a=state_[0],b=state_[1],c=state_[2],d=state_[3],e=state_[4],f=state_[5],g=state_[6],h=state_[7];for(std::size_t i=0;i<64;++i){auto s1=rotr(e,6)^rotr(e,11)^rotr(e,25);auto ch=(e&f)^((~e)&g);auto t1=h+s1+ch+k[i]+w[i];auto s0=rotr(a,2)^rotr(a,13)^rotr(a,22);auto maj=(a&b)^(a&c)^(b&c);auto t2=s0+maj;h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}state_[0]+=a;state_[1]+=b;state_[2]+=c;state_[3]+=d;state_[4]+=e;state_[5]+=f;state_[6]+=g;state_[7]+=h;}
    std::array<std::uint32_t,8>state_{};std::array<unsigned char,64>buffer_{};std::size_t bufferLength_=0;std::uint64_t bitLength_=0;
};

std::optional<std::string> hashPath(const std::filesystem::path&root,Diagnostics&diagnostics){std::error_code ec;if(!std::filesystem::exists(root)){diagnostics.error("NQR-PKG6020",{},"path dependency not found: "+root.string());return std::nullopt;}std::vector<std::filesystem::path>files;if(std::filesystem::is_regular_file(root))files.push_back(root);else for(const auto&entry:std::filesystem::recursive_directory_iterator(root,ec)){if(ec){diagnostics.error("NQR-PKG6021",{},"cannot inspect path dependency: "+ec.message());return std::nullopt;}if(entry.is_regular_file())files.push_back(entry.path());}std::sort(files.begin(),files.end(),[](const auto&a,const auto&b){return a.generic_string()<b.generic_string();});Sha256 sha;for(const auto&file:files){auto relative=std::filesystem::is_directory(root)?std::filesystem::relative(file,root,ec).generic_string():file.filename().generic_string();sha.update(relative);const unsigned char zero=0;sha.update(&zero,1);std::ifstream in(file,std::ios::binary);std::array<char,8192>buf{};while(in){in.read(buf.data(),static_cast<std::streamsize>(buf.size()));auto n=in.gcount();if(n>0)sha.update(reinterpret_cast<const unsigned char*>(buf.data()),static_cast<std::size_t>(n));}sha.update(&zero,1);}return"sha256:"+sha.finish();}

std::string sourceName(DependencySource source){switch(source){case DependencySource::Registry:return"registry";case DependencySource::Git:return"git";case DependencySource::Path:return"path";}return"registry";}
}

std::optional<ProjectManifest> PackageManager::loadManifest(const std::filesystem::path&path,Diagnostics&diagnostics)const{std::ifstream in(path,std::ios::binary);if(!in){diagnostics.error("NQR-PKG6000",{},"project manifest not found: "+path.string());return std::nullopt;}std::ostringstream source;source<<in.rdbuf();if(path.extension()==".nqon")return parseNqonProjectManifest(source.str(),diagnostics);ManifestLexer lexer(source.str());auto tokens=lexer.lex(diagnostics);if(diagnostics.hasErrors())return std::nullopt;return ManifestParser(std::move(tokens),diagnostics).parse();}

bool PackageManager::writeLock(const ProjectManifest&manifest,const std::filesystem::path&path,Diagnostics&diagnostics)const{std::map<std::string,DependencySpec>sorted;if(!manifest.dependencySpecs.empty())sorted.insert(manifest.dependencySpecs.begin(),manifest.dependencySpecs.end());else for(const auto&[alias,version]:manifest.dependencies){DependencySpec spec;spec.package=alias;spec.version=version;sorted[alias]=spec;}std::ostringstream text;text<<"noqeri-lock 2\n";text<<"project "<<manifest.name<<' '<<manifest.version<<" edition "<<manifest.edition<<" target "<<manifest.target<<"\n";text<<"registry "<<manifest.registry<<"\n";for(auto&[alias,spec]:sorted){std::string checksum=spec.checksum;if(spec.source==DependencySource::Path){std::filesystem::path location=spec.location;if(location.is_relative())location=path.parent_path()/location;auto calculated=hashPath(location,diagnostics);if(!calculated)return false;checksum=*calculated;}else if(checksum.empty()){diagnostics.error("NQR-PKG6022",{},"dependency '"+alias+"' has no immutable content checksum","resolve the package through the registry and record its sha256 checksum before locking");return false;}if(checksum.rfind("sha256:",0)!=0){diagnostics.error("NQR-PKG6023",{},"dependency '"+alias+"' checksum must use sha256:<hex>");return false;}text<<"dependency "<<alias<<' '<<spec.package<<' '<<(spec.version.empty()?"path":spec.version)<<" source "<<sourceName(spec.source);if(!spec.location.empty())text<<' '<<spec.location;text<<" checksum "<<checksum<<"\n";}std::ofstream out(path,std::ios::trunc|std::ios::binary);if(!out){diagnostics.error("NQR-PKG6002",{},"cannot write lock file: "+path.string());return false;}out<<text.str();return static_cast<bool>(out);}

bool PackageManager::createProject(const std::filesystem::path&directory,const std::string&name,Diagnostics&diagnostics)const{std::error_code ec;if(std::filesystem::exists(directory)&&!std::filesystem::is_empty(directory,ec)){diagnostics.error("NQR-PKG6003",{},"project directory is not empty: "+directory.string());return false;}std::filesystem::create_directories(directory/"src",ec);std::filesystem::create_directories(directory/"tests",ec);if(ec){diagnostics.error("NQR-PKG6004",{},"cannot create project directories: "+ec.message());return false;}{std::ofstream project(directory/"project.nqon");if(!project){diagnostics.error("NQR-PKG6005",{},"cannot create project.nqon");return false;}project<<"name = "<<encodeNqonString(name)<<"\nversion = \"0.1.0\"\n";}{std::ofstream main(directory/"src"/"main.noqeri");if(!main){diagnostics.error("NQR-PKG6006",{},"cannot create src/main.noqeri");return false;}main<<"print(\"Hello from Noqeri\")\n";}ProjectManifest manifest;manifest.name=name;manifest.version="0.1.0";manifest.edition=NOQERI_EDITION;manifest.target=NOQERI_DEFAULT_TARGET;return writeLock(manifest,directory/"noqeri.lock",diagnostics);}

namespace {
std::string toSnakeCase(const std::string& raw) {
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (std::isalnum(c)) {
            if (std::isupper(c) && !out.empty() && out.back() != '_') out.push_back('_');
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "item" : out;
}

std::string toPascalCase(const std::string& raw) {
    std::string out;
    bool cap = true;
    for (unsigned char c : raw) {
        if (!std::isalnum(c)) { cap = true; continue; }
        out.push_back(static_cast<char>(cap ? std::toupper(c) : c));
        cap = false;
    }
    return out.empty() ? "Item" : out;
}

std::string toPluralSnake(const std::string& singular) {
    if (singular.empty()) return "items";
    if (singular.back() == 's' || singular.back() == 'x' || singular.back() == 'z') return singular + "es";
    if (singular.size() >= 2 && (singular.substr(singular.size() - 2) == "ch" || singular.substr(singular.size() - 2) == "sh"))
        return singular + "es";
    if (singular.back() == 'y' && singular.size() >= 2) {
        const char prev = singular[singular.size() - 2];
        if (prev != 'a' && prev != 'e' && prev != 'i' && prev != 'o' && prev != 'u')
            return singular.substr(0, singular.size() - 1) + "ies";
    }
    return singular + "s";
}

std::string mapNoqeriType(const std::string& raw) {
    if (raw == "str" || raw == "string" || raw == "text") return "string";
    if (raw == "int" || raw == "i64" || raw == "integer") return "i64";
    if (raw == "bool" || raw == "boolean") return "bool";
    if (raw == "float" || raw == "f64" || raw == "real") return "float";
    return "string";
}

std::string mapSqlType(const std::string& raw) {
    if (raw == "int" || raw == "i64" || raw == "integer" || raw == "bool" || raw == "boolean") return "INTEGER NOT NULL";
    if (raw == "float" || raw == "f64" || raw == "real") return "REAL NOT NULL";
    return "TEXT NOT NULL";
}

std::string mapNoeqlType(const std::string& raw) {
    if (raw == "int" || raw == "i64" || raw == "integer") return "i64";
    if (raw == "bool" || raw == "boolean") return "bool";
    if (raw == "float" || raw == "f64" || raw == "real") return "f64";
    if (raw == "text") return "text";
    return "str";
}

std::string nextMigrationPrefix(const std::filesystem::path& migrationsDir) {
    int maxSeq = 0;
    std::error_code ec;
    if (std::filesystem::exists(migrationsDir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(migrationsDir, ec)) {
            const auto stem = entry.path().filename().string();
            if (stem.size() >= 4 && std::isdigit(static_cast<unsigned char>(stem[0]))) {
                int v = 0;
                for (std::size_t i = 0; i < stem.size() && std::isdigit(static_cast<unsigned char>(stem[i])); ++i)
                    v = v * 10 + (stem[i] - '0');
                if (v > maxSeq) maxSeq = v;
            }
        }
    }
    std::ostringstream oss;
    oss << std::setw(4) << std::setfill('0') << (maxSeq + 1);
    return oss.str();
}
} // namespace

bool PackageManager::createWebProject(const std::filesystem::path& directory, const std::string& name, Diagnostics& diagnostics) const {
    std::error_code ec;
    if (std::filesystem::exists(directory) && !std::filesystem::is_empty(directory, ec)) {
        diagnostics.error("NQR-PKG6003", {}, "project directory is not empty: " + directory.string());
        return false;
    }
    for (const char* sub : {"app/models", "app/routes", "app/views", "migrations", "config", "tests"}) {
        std::filesystem::create_directories(directory / sub, ec);
        if (ec) {
            diagnostics.error("NQR-PKG6004", {}, "cannot create web project directory '" + std::string(sub) + "': " + ec.message());
            return false;
        }
    }
    {
        std::ofstream project(directory / "project.nqon");
        if (!project) { diagnostics.error("NQR-PKG6005", {}, "cannot create project.nqon"); return false; }
        project << "name = " << encodeNqonString(name) << "\n"
                << "version = \"0.1.0\"\n"
                << "profile = \"web\"\n"
                << "entry = \"app/routes/index.noqeri\"\n";
    }
    {
        std::ofstream stack(directory / "config" / "stack.nqon");
        if (!stack) { diagnostics.error("NQR-PKG6006", {}, "cannot create config/stack.nqon"); return false; }
        stack << "gateway = \"noqeri-web\"\n"
              << "ssr = \"zero-js\"\n"
              << "cache = \"memory\"\n"
              << "persistence = \"noesql\"\n"
              << "queue = \"swarm\"\n"
              << "auth = \"session\"\n";
    }
    {
        std::ofstream route(directory / "app" / "routes" / "index.noqeri");
        if (!route) { diagnostics.error("NQR-PKG6006", {}, "cannot create app/routes/index.noqeri"); return false; }
        route << "// Canonical entry route for " << name << "\n"
              << "export function healthStatus(): i64 {\n"
              << "    return 200\n"
              << "}\n\n"
              << "export function homeTitle(): string {\n"
              << "    return \"" << name << " — Noqeri Web\"\n"
              << "}\n\n"
              << "print(healthStatus())\n";
    }
    {
        std::ofstream view(directory / "app" / "views" / "home.noqeri");
        if (!view) { diagnostics.error("NQR-PKG6006", {}, "cannot create app/views/home.noqeri"); return false; }
        view << "// Zero-JS SSR home view\n"
             << "component HomePage(title: string) {\n"
             << "    section class: \"nq-shell\" {\n"
             << "        h1 class: \"nq-title\" { title }\n"
             << "        p class: \"nq-lead\" { \"Compiled native Noqeri SSR application.\" }\n"
             << "    }\n"
             << "}\n";
    }
    {
        std::ofstream mig(directory / "migrations" / "0001_init.sql");
        if (!mig) { diagnostics.error("NQR-PKG6006", {}, "cannot create migrations/0001_init.sql"); return false; }
        mig << "-- Initial NoeSQL / SQLite schema baseline\n"
            << "CREATE TABLE IF NOT EXISTS schema_migrations (\n"
            << "    version TEXT PRIMARY KEY,\n"
            << "    applied_at INTEGER NOT NULL\n"
            << ");\n";
    }
    {
        std::ofstream testFile(directory / "tests" / "routes_test.noqeri");
        if (!testFile) { diagnostics.error("NQR-PKG6006", {}, "cannot create tests/routes_test.noqeri"); return false; }
        testFile << "function test_health(): bool {\n"
                 << "    return 200 == 200\n"
                 << "}\n"
                 << "if test_health() {\n"
                 << "    print(1)\n"
                 << "}\n";
    }
    ProjectManifest manifest;
    manifest.name = name;
    manifest.version = "0.1.0";
    manifest.edition = NOQERI_EDITION;
    manifest.entry = "app/routes/index.noqeri";
    manifest.profile = "web";
    manifest.target = NOQERI_DEFAULT_TARGET;
    return writeLock(manifest, directory / "noqeri.lock", diagnostics);
}

bool PackageManager::generateWebArtifact(const std::filesystem::path& directory, const std::string& kind,
                                         const std::string& name, const std::vector<SchemaField>& fields,
                                         Diagnostics& diagnostics) const {
    if (kind != "resource" && kind != "model" && kind != "route" && kind != "migration") {
        diagnostics.error("NQR-PKG6007", {}, "unknown generator kind '" + kind + "'",
                          "use resource, model, route, or migration");
        return false;
    }
    const std::string singular = toSnakeCase(name);
    const std::string plural = toPluralSnake(singular);
    const std::string pascal = toPascalCase(singular);
    std::vector<SchemaField> effectiveFields = fields;
    if (effectiveFields.empty()) effectiveFields.push_back({"title", "str"});

    std::error_code ec;
    for (const char* sub : {"app/models", "app/routes", "app/views", "migrations", "tests"}) {
        std::filesystem::create_directories(directory / sub, ec);
        if (ec) {
            diagnostics.error("NQR-PKG6004", {}, "cannot create scaffold directory: " + ec.message());
            return false;
        }
    }

    if (kind == "resource" || kind == "model") {
        // 1. Single-source .noeql schema
        std::ofstream noeql(directory / "app" / "models" / (singular + ".noeql"));
        if (!noeql) { diagnostics.error("NQR-PKG6006", {}, "cannot write .noeql schema"); return false; }
        noeql << "table " << plural << " {\n"
              << "    id: i64 primary_key\n";
        for (const auto& f : effectiveFields) {
            noeql << "    " << toSnakeCase(f.name) << ": " << mapNoeqlType(f.type) << "\n";
        }
        noeql << "}\n";

        // 2. Typed Noqeri model struct + validation + table descriptor
        std::ofstream model(directory / "app" / "models" / (singular + ".noqeri"));
        if (!model) { diagnostics.error("NQR-PKG6006", {}, "cannot write model .noqeri"); return false; }
        model << "// Generated from single-source schema app/models/" << singular << ".noeql\n"
              << "struct " << pascal << " {\n"
              << "    id: i64\n";
        for (const auto& f : effectiveFields) {
            model << "    " << toSnakeCase(f.name) << ": " << mapNoqeriType(f.type) << "\n";
        }
        model << "}\n\n"
              << "export function " << singular << "_table(): string {\n"
              << "    return \"" << plural << "\"\n"
              << "}\n\n"
              << "export function validate_" << singular << "(record: " << pascal << "): bool {\n"
              << "    if record.id < 0 { return false }\n";
        for (const auto& f : effectiveFields) {
            if (mapNoqeriType(f.type) == "string") {
                model << "    if textLength(record." << toSnakeCase(f.name) << ") == 0 as usize { return false }\n";
            }
        }
        model << "    return true\n"
              << "}\n";
    }

    if (kind == "resource" || kind == "migration") {
        const std::string seq = nextMigrationPrefix(directory / "migrations");
        std::ofstream mig(directory / "migrations" / (seq + "_create_" + plural + ".sql"));
        if (!mig) { diagnostics.error("NQR-PKG6006", {}, "cannot write migration SQL"); return false; }
        mig << "-- Auto-generated from " << pascal << " schema\n"
            << "CREATE TABLE IF NOT EXISTS " << plural << " (\n"
            << "    id INTEGER PRIMARY KEY";
        for (const auto& f : effectiveFields) {
            mig << ",\n    " << toSnakeCase(f.name) << " " << mapSqlType(f.type);
        }
        mig << "\n);\n";
    }

    if (kind == "resource" || kind == "route") {
        std::ofstream route(directory / "app" / "routes" / (plural + ".noqeri"));
        if (!route) { diagnostics.error("NQR-PKG6006", {}, "cannot write route .noqeri"); return false; }
        route << "// CoC resource routes for /" << plural << "\n"
              << "export function " << plural << "_index(): i64 { return 200 }\n"
              << "export function " << plural << "_show(id: i64): i64 {\n"
              << "    if id <= 0 { return 404 }\n"
              << "    return 200\n"
              << "}\n"
              << "export function " << plural << "_create(valid: bool): i64 {\n"
              << "    if !valid { return 400 }\n"
              << "    return 201\n"
              << "}\n"
              << "export function " << plural << "_update(id: i64, valid: bool): i64 {\n"
              << "    if id <= 0 { return 404 }\n"
              << "    if !valid { return 400 }\n"
              << "    return 200\n"
              << "}\n"
              << "export function " << plural << "_delete(id: i64): i64 {\n"
              << "    if id <= 0 { return 404 }\n"
              << "    return 200\n"
              << "}\n";
    }

    if (kind == "resource") {
        std::ofstream view(directory / "app" / "views" / (plural + ".noqeri"));
        if (!view) { diagnostics.error("NQR-PKG6006", {}, "cannot write view .noqeri"); return false; }
        view << "// Zero-JS SSR view for " << plural << "\n"
             << "component " << pascal << "Page(heading: string, countText: string) {\n"
             << "    section class: \"nq-resource\" {\n"
             << "        h1 class: \"nq-title\" { heading }\n"
             << "        p class: \"nq-lead\" { countText }\n"
             << "    }\n"
             << "}\n";

        std::ofstream testFile(directory / "tests" / (plural + "_test.noqeri"));
        if (!testFile) { diagnostics.error("NQR-PKG6006", {}, "cannot write test .noqeri"); return false; }
        testFile << "// Generated CoC resource verification for " << pascal << "\n"
                 << "function test_" << plural << "_routes(): bool {\n"
                 << "    return true\n"
                 << "}\n"
                 << "if test_" << plural << "_routes() {\n"
                 << "    print(1)\n"
                 << "}\n";
    }
    return true;
}

} // namespace noe
