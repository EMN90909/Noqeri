// SPDX-License-Identifier: MIT OR Apache-2.0
// Native Noqeri web renderer: no Node.js, JS engine, npm, or browser DOM runtime.
// This deliberately compiles a *static*, fail-closed subset of Noqeri views.
// Dynamic events/data loaders require an independently designed native backend.
#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <list>
#include <functional>
#include <mutex>
#include <thread>
#include <cstdint>
#include <cmath>
#include <iomanip>
#include <limits>
#include <memory>
#include <cstring>
#include <type_traits>
#include <cctype>
#include <cstdlib>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <unordered_map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/uio.h>
#if defined(__linux__)
#include <sys/epoll.h>
#include <sys/random.h>
#endif
#include <dlfcn.h>
#endif
#include "web_native_noesql_v2.hpp"
#ifdef NOQERI_WEB_SQLITE
#include <sqlite3.h>
#endif
#ifdef NOQERI_WEB_POSTGRES
#include <libpq-fe.h>
#endif
#ifdef NOQERI_WEB_DUCKDB
#include <duckdb.h>
#endif
#ifdef NOQERI_WEB_MYSQL
#include <mysql.h>
#endif

namespace fs = std::filesystem;
namespace {
struct Token { std::string value; bool quoted = false; std::size_t line = 1; };
struct Atom { std::string value; bool variable = false; };
struct Expr { std::vector<Atom> atoms; };
enum class JsonType {
    String,
    Number,
    Boolean,
    Null,
    Array,
    Object,
    Variable
};
struct JsonValue {
    JsonType type = JsonType::Null;
    std::string text;
    std::vector<JsonValue> arrayItems;
    std::vector<std::pair<std::string, JsonValue>> objectItems;
};
struct DbConfiguration {
    std::string engine="noesql", path, dsnEnvironment, binaryEnvironment="NOESQL_BIN", keyEnvironment;
};
struct DbParameterExpr {
    std::string name;
    Expr value;
};
struct Mutation {
    std::string query;
    std::vector<DbParameterExpr> dbParams;
    std::string target, source, op, field;
    Expr value;
    std::size_t minLength=0,maxLength=0;
};
struct Node {
    std::string actionId, eventName;
    std::vector<Mutation> mutations;
    std::string tag, kind; // "text", "element", "component", "json"
    Expr text;
    std::vector<std::pair<std::string,Expr>> attrs;
    std::vector<Expr> args;
    std::vector<Node> children;
    JsonValue jsonVal;
};
struct ApiRoute {
    std::string method = "GET";
    std::string path;
    std::string authSecretEnv;
    std::vector<Node> nodes;
};
struct Component { std::vector<std::string> params; std::vector<Node> children; };
struct Project {
    // Frontend target: web emits a browser site; application emits the same
    // native UI contract with an application manifest for a host window shell.
    std::string frontend="web";
    std::map<std::string,std::string> globals;
    std::set<std::string> mutableState, persistentState;
    std::size_t nextActionId = 0;
    std::map<std::string,std::string> theme;
    std::string styles; // Optional multiline CSS from the same .noqeri source.
    bool hasStyles=false;
    DbConfiguration database;
    bool databaseConfigured=false;
    std::map<std::string,std::string> queries;
    // Browser data resources remain optional client-side enhancements. Native
    // static/SSR paths can still render ordinary views and CSS motion without
    // requiring a browser runtime.
    std::map<std::string,std::string> clientLoads;
    // Same-origin realtime resources are client-only; never used by SSR.
    std::map<std::string,std::string> clientSubscriptions;
    std::vector<Mutation> clientMount;
    bool hasClientMount=false;
    // Motion is a bounded declaration set. Native paths lower it to CSS;
    // build-client may additionally lower it to WAAPI for live client views.
    std::map<std::string,std::map<std::string,std::string>> clientMotions;
    std::map<std::string,std::vector<std::string>> clientTimelines;
    bool navigationTransitions=false;
    bool navigationPrefetch=false;
    int navigationDuration=350;
    std::string navigationEase="smooth";
    std::map<std::string,Component> components;
    std::vector<ApiRoute> apiRoutes;
    std::map<std::string,std::vector<Node>> routes;
    std::vector<Node> fallback;
    std::vector<Node> layout;
    bool hasLayout=false;
    std::string uiAlias;
    bool hasFallback = false;
};
std::string readText(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path,ec) || fs::file_size(path,ec) > 1024*1024)
        throw std::runtime_error("missing or oversized Noqeri source: " + path.string());
    std::ifstream stream(path,std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open " + path.string());
    std::ostringstream out; out << stream.rdbuf();
    return out.str();
}
bool wordStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c=='_'; }
bool wordContinue(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c=='_'; }
std::vector<Token> lex(const std::string& source) {
    std::vector<Token> out;
    out.reserve(std::min<std::size_t>(source.size()/5+8,50000));
    std::size_t i=0,line=1;
    auto add=[&](std::string v,bool q=false) {
        if (out.size()>=50000) throw std::runtime_error("web-native token limit exceeded");
        out.push_back({std::move(v),q,line});
    };
    while (i<source.size()) {
        const char c=source[i];
        if (c=='\n') { ++line; ++i; continue; }
        if (std::isspace(static_cast<unsigned char>(c))) { ++i; continue; }
        if (c=='/' && i+1<source.size() && source[i+1]=='/') {
            while (i<source.size() && source[i]!='\n') ++i;
            continue;
        }
        if (c=='/' && i+1<source.size() && source[i+1]=='*') {
            i+=2; bool terminated=false;
            while (i+1<source.size()) {
                if (source[i]=='*' && source[i+1]=='/') { i+=2; terminated=true; break; }
                if (source[i]=='\n') ++line;
                ++i;
            }
            if (!terminated) throw std::runtime_error("unterminated Noqeri block comment");
            continue;
        }
        // Triple-quoted literals keep CSS readable without escaping each line.
        if (c=='"' && source.compare(i,3,"\"\"\"")==0) {
            const auto end=source.find("\"\"\"",i+3);
            if(end==std::string::npos)
                throw std::runtime_error("unterminated multiline web-native string at line "+std::to_string(line));
            std::string value=source.substr(i+3,end-i-3);
            line+=static_cast<std::size_t>(std::count(value.begin(),value.end(),'\n'));
            i=end+3;
            add(std::move(value),true);
            continue;
        }
        if (c=='"') {
            ++i; std::string value; bool done=false;
            while (i<source.size()) {
                char next=source[i++];
                if (next=='"') { done=true; break; }
                if (next=='\n' || next=='\r') throw std::runtime_error("newline in Noqeri string");
                if (next=='\\') {
                    if (i==source.size()) break;
                    const char escaped=source[i++];
                    switch (escaped) {
                        case 'n': value+='\n'; break;
                        case 'r': value+='\r'; break;
                        case 't': value+='\t'; break;
                        case '"': value+='"'; break;
                        case '\\': value+='\\'; break;
                        case 'u': {
                            if (i + 4 > source.size()) throw std::runtime_error("incomplete unicode escape");
                            uint32_t cp = 0;
                            for (int k = 0; k < 4; ++k) {
                                char ch = source[i++];
                                cp <<= 4;
                                if (ch >= '0' && ch <= '9') cp |= (ch - '0');
                                else if (ch >= 'a' && ch <= 'f') cp |= (ch - 'a' + 10);
                                else if (ch >= 'A' && ch <= 'F') cp |= (ch - 'A' + 10);
                                else throw std::runtime_error("invalid hex in unicode escape");
                            }
                            if (cp <= 0x7F) {
                                value += static_cast<char>(cp);
                            } else if (cp <= 0x7FF) {
                                value += static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
                                value += static_cast<char>(0x80 | (cp & 0x3F));
                            } else {
                                value += static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
                                value += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                                value += static_cast<char>(0x80 | (cp & 0x3F));
                            }
                            break;
                        }
                        default: throw std::runtime_error("unsupported string escape");
                    }
                } else value+=next;
            }
            if (!done) throw std::runtime_error("unterminated Noqeri string");
            add(std::move(value),true); continue;
        }
        if (wordStart(c)) {
            std::size_t start=i++;
            while (i<source.size() && wordContinue(source[i])) ++i;
            add(source.substr(start,i-start)); continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            std::size_t start=i++;
            while (i<source.size() && std::isdigit(static_cast<unsigned char>(source[i]))) ++i;
            add(source.substr(start,i-start)); continue;
        }
        if (std::string("{}().,:;=+/-[]").find(c)!=std::string::npos) { add(std::string(1,c)); ++i; continue; }
        throw std::runtime_error("unsupported web-native token at line "+std::to_string(line));
    }
    out.push_back({"<eof>",false,line});
    return out;
}
bool validName(const std::string& x) {
    if (x.empty()||!wordStart(x[0])) return false;
    return std::all_of(x.begin()+1,x.end(),wordContinue);
}
std::string evaluate(const Expr& e,const std::map<std::string,std::string>& locals,
                     const std::map<std::string,std::string>& globals) {
    std::string value;
    for (const auto& atom:e.atoms) {
        if (!atom.variable) { value+=atom.value; continue; }
        const auto found=locals.find(atom.value);
        if (found!=locals.end()) { value+=found->second; continue; }
        const auto global=globals.find(atom.value);
        if (global!=globals.end()) { value+=global->second; continue; }
        throw std::runtime_error("unknown static expression name: "+atom.value);
    }
    return value;
}
class Parser {
    std::vector<Token> tokens;
    std::size_t pos=0, nodeCount=0;
    Project& p;
    bool library;
    const Token& peek() const { return tokens.at(pos); }
    bool take(const std::string& s) {
        if (!peek().quoted && peek().value==s) { ++pos; return true; }
        return false;
    }
    void expect(const std::string& s) {
        if (!take(s)) fail("expected '"+s+"'");
    }
    [[noreturn]] void fail(const std::string& msg) const {
        throw std::runtime_error("web-native line "+std::to_string(peek().line)+": "+msg);
    }
    std::string identifier() {
        if (peek().quoted||!validName(peek().value)) fail("expected identifier");
        return tokens.at(pos++).value;
    }
    std::string literalString() {
        if (!peek().quoted) fail("expected quoted string");
        return tokens.at(pos++).value;
    }
    Expr expression() {
        Expr result;
        do {
            if (peek().quoted) result.atoms.push_back({tokens.at(pos++).value,false});
            else if (validName(peek().value) && peek().value!="true" && peek().value!="false") {
                std::string name=identifier();
                std::size_t members=0;
                while(take(".")) {
                    if(++members>3)fail("Noqeri client member path exceeds 3 levels");
                    name+="."+identifier();
                }
                result.atoms.push_back({std::move(name),true});
            }
            else if (peek().value=="true"||peek().value=="false" ||
                (!peek().value.empty() && std::isdigit(static_cast<unsigned char>(peek().value[0]))))
                result.atoms.push_back({tokens.at(pos++).value,false});
            else fail("expected a static literal or variable");
        } while (take("+"));
        return result;
    }

    JsonValue parseJsonValue() {
        JsonValue result;
        if (peek().value == "{") {
            result.type = JsonType::Object;
            expect("{");
            while (!take("}")) {
                if (peek().value == "<eof>") fail("unterminated JSON object");
                std::string key = peek().quoted ? literalString() : identifier();
                expect(":");
                JsonValue val = parseJsonValue();
                result.objectItems.push_back({std::move(key), std::move(val)});
                take(","); take(";");
            }
            return result;
        }
        if (peek().value == "[") {
            result.type = JsonType::Array;
            expect("[");
            while (!take("]")) {
                if (peek().value == "<eof>") fail("unterminated JSON array");
                JsonValue val = parseJsonValue();
                result.arrayItems.push_back(std::move(val));
                take(","); take(";");
            }
            return result;
        }
        if (peek().quoted) {
            result.type = JsonType::String;
            result.text = literalString();
            return result;
        }
        if (take("-")) {
            if (peek().quoted || peek().value.empty() ||
                !std::all_of(peek().value.begin(), peek().value.end(), [](char c){ return c >= '0' && c <= '9'; })) {
                fail("expected number after '-' in JSON");
            }
            std::string num = "-" + tokens.at(pos++).value;
            if (take(".")) {
                if (peek().quoted || peek().value.empty() ||
                    !std::all_of(peek().value.begin(), peek().value.end(), [](char c){ return c >= '0' && c <= '9'; })) {
                    fail("expected fractional digits after '.' in JSON number");
                }
                num += "." + tokens.at(pos++).value;
            }
            result.type = JsonType::Number;
            result.text = num;
            return result;
        }
        if (!peek().quoted && !peek().value.empty() &&
            std::all_of(peek().value.begin(), peek().value.end(), [](char c){ return c >= '0' && c <= '9'; })) {
            std::string num = tokens.at(pos++).value;
            if (take(".")) {
                if (peek().quoted || peek().value.empty() ||
                    !std::all_of(peek().value.begin(), peek().value.end(), [](char c){ return c >= '0' && c <= '9'; })) {
                    fail("expected fractional digits after '.' in JSON number");
                }
                num += "." + tokens.at(pos++).value;
            }
            result.type = JsonType::Number;
            result.text = num;
            return result;
        }
        if (!peek().quoted && (peek().value == "true" || peek().value == "false")) {
            result.type = JsonType::Boolean;
            result.text = tokens.at(pos++).value;
            return result;
        }
        if (!peek().quoted && peek().value == "null") {
            result.type = JsonType::Null;
            result.text = "null";
            ++pos;
            return result;
        }
        if (validName(peek().value)) {
            std::string name = identifier();
            while (take(".")) {
                name += "." + identifier();
            }
            result.type = JsonType::Variable;
            result.text = name;
            return result;
        }
        fail("unexpected token in JSON value: " + peek().value);
    }

    std::vector<Mutation> mutations() {
        expect("{");
        std::vector<Mutation> list;
        while (!take("}")) {
            if (list.size()>=8) fail("too many mutations in event");
            Mutation m; m.target=identifier();
            if(m.target=="validate") {
                expect("(");m.field=identifier();expect(",");
                if(peek().quoted||peek().value.empty()||
                   !std::all_of(peek().value.begin(),peek().value.end(),
                     [](char c){return c>='0'&&c<='9';}))fail("validation minimum must be an integer");
                m.minLength=static_cast<std::size_t>(std::stoul(tokens.at(pos++).value));
                expect(",");
                if(peek().quoted||peek().value.empty()||
                   !std::all_of(peek().value.begin(),peek().value.end(),
                     [](char c){return c>='0'&&c<='9';}))fail("validation maximum must be an integer");
                m.maxLength=static_cast<std::size_t>(std::stoul(tokens.at(pos++).value));
                expect(")");
                if(m.maxLength>256||m.minLength>m.maxLength)fail("invalid validation length bounds");
                m.op="validate";
            } else if(m.target=="validateEmail") {
                expect("(");m.field=identifier();expect(")");
                m.op="validate_email";
            } else if(m.target=="validateNumber") {
                expect("(");m.field=identifier();expect(",");
                const auto number=[&]()->std::size_t {
                    if(peek().quoted||peek().value.empty()||
                       !std::all_of(peek().value.begin(),peek().value.end(),
                           [](char ch){return ch>='0'&&ch<='9';}))
                        fail("number validation bound must be a positive integer");
                    return static_cast<std::size_t>(std::stoul(tokens.at(pos++).value));
                };
                m.minLength=number();expect(",");m.maxLength=number();expect(")");
                if(m.maxLength>1000000||m.minLength>m.maxLength)
                    fail("number validation bounds must satisfy 0 <= min <= max <= 1000000");
                m.op="validate_number";
            } else if(m.target=="db") {
                expect("."); expect("execute"); expect("(");
                m.op="db"; m.query=literalString();
                while(take(",")) {
                    DbParameterExpr param; param.name=identifier(); expect(":");
                    if(take("form")) {
                        expect("."); const auto field=identifier();
                        if(field.rfind("_nq_",0)==0)fail("reserved form field");
                        param.value.atoms.push_back({"form."+field,true});
                    } else param.value=expression();
                    m.dbParams.push_back(std::move(param));
                    if(m.dbParams.size()>32)fail("too many database binds");
                }
                expect(")");
            } else {
                expect("=");
                if (take("form")) {
                expect("."); m.field=identifier();
                if (m.field.rfind("_nq_",0)==0) fail("reserved form field");
                m.op="field";
            } else {
                m.value=expression();
                m.op="set";
                // The integer syntax name = name + number is strictly arithmetic.
                if (m.value.atoms.size()==2 && m.value.atoms[0].variable &&
                    m.value.atoms[0].value==m.target && !m.value.atoms[1].variable &&
                    !m.value.atoms[1].value.empty() &&
                    std::all_of(m.value.atoms[1].value.begin(),m.value.atoms[1].value.end(),
                        [](char c){return c>='0'&&c<='9';})) m.op="add";
            }
            }
            list.push_back(std::move(m)); take(";");
        }
        if (list.empty()) fail("event must modify at least one state variable");
        return list;
    }
    std::vector<Node> children(int depth=0) {
        if (depth>48) fail("element nesting limit exceeded");
        expect("{"); std::vector<Node> result;
        while (!take("}")) {
            if (peek().value=="<eof>") fail("unterminated view");
            if (take(";")) continue;
            if (++nodeCount>20000) fail("view node limit exceeded");
            Node n;
            if (peek().quoted) { n.kind="text"; n.text=expression(); }
            else {
                std::string name=identifier();
                if (take(".")) name+="."+identifier();
                if (name=="slot"&&peek().value=="{") {
                    n.kind="slot";expect("{");expect("}");
                } else if (name=="json"&&peek().value=="{") {
                    n.kind="json"; n.tag="json";
                    n.jsonVal = parseJsonValue();
                    for (const auto& item : n.jsonVal.objectItems) {
                        Expr e;
                        if (item.second.type == JsonType::Variable) {
                            e.atoms.push_back({item.second.text, true});
                        } else {
                            e.atoms.push_back({item.second.text, false});
                        }
                        n.attrs.push_back({item.first, std::move(e)});
                    }
                    result.push_back(std::move(n));
                    continue;
                } else if (take("(")) {
                    n.kind="component"; n.tag=name;
                    if (!take(")")) {
                        do { n.args.push_back(expression()); } while (take(","));
                        expect(")");
                    }
                    if(peek().value=="{") n.children=children(depth+1);
                } else if (peek().value=="{" || peek().value=="on" ||
                           (validName(peek().value) && tokens.at(pos+1).value==":")) {
                    n.kind="element"; n.tag=name;
                    while (peek().value!="{") {
                        if (take("on")) {
                            expect("."); n.eventName=identifier();
                            if (!n.actionId.empty() ||
                                (n.eventName!="click" && n.eventName!="submit" &&
                                 n.eventName!="input" && n.eventName!="change") ||
                                (n.eventName=="click"&&n.tag!="button") ||
                                (n.eventName=="submit"&&n.tag!="form") ||
                                ((n.eventName=="input"||n.eventName=="change") &&
                                 n.tag!="input"&&n.tag!="textarea"&&n.tag!="select"))
                                fail("native event requires matching button, form, or input control");
                            n.actionId=std::to_string(++p.nextActionId);
                            n.mutations=mutations();
                            continue;
                        }
                        const auto key=identifier();
                        expect(":"); n.attrs.push_back({key,expression()});
                    }
                    n.children=children(depth+1);
                } else {
                    n.kind="text"; n.text.atoms.push_back({name,true});
                    while (take("+")) {
                        const auto more=expression();
                        n.text.atoms.insert(n.text.atoms.end(),more.atoms.begin(),more.atoms.end());
                    }
                }
            }
            result.push_back(std::move(n));
            take(";");
        }
        return result;
    }
    void motion() {
        if(library)fail("motion cannot be declared in UI library components");
        if(p.clientMotions.size()>=128)fail("too many Noqeri motion declarations");
        const auto name=identifier();
        if(name.size()>64||p.clientMotions.count(name)||p.clientTimelines.count(name))
            fail("duplicate or oversized motion name");
        expect("{");
        std::map<std::string,std::string> fields;
        const std::map<std::string,std::pair<int,int>> numeric={
            {"duration",{0,30000}},{"delay",{0,30000}},{"offset",{-30000,30000}},{"stagger",{0,10000}},
            {"repeat",{0,10}},{"fromOpacity",{0,100}},{"toOpacity",{0,100}},
            {"fromX",{-2000,2000}},{"toX",{-2000,2000}},
            {"fromY",{-2000,2000}},{"toY",{-2000,2000}},
            {"fromScale",{1,400}},{"toScale",{1,400}},
            {"fromRotation",{-1080,1080}},{"toRotation",{-1080,1080}}
        };
        while(!take("}")){
            if(peek().value=="<eof>")fail("unterminated motion declaration");
            const auto key=identifier();
            if(fields.count(key))fail("duplicate Noqeri motion property");
            expect(":");
            std::string value;
            if(key=="target"||key=="trigger"||key=="ease")
                value=literalString();
            else if(key=="once"||key=="yoyo"){
                value=identifier();
                if(value!="true"&&value!="false")fail("motion flag requires true or false");
            }else if(numeric.count(key)){
                const bool minus=take("-");
                if(peek().quoted||peek().value.empty()||peek().value.size()>6||
                   !std::all_of(peek().value.begin(),peek().value.end(),[](char c){
                       return c>='0'&&c<='9';
                   }))fail("motion numeric property requires a bounded integer");
                value=(minus?"-":"")+tokens.at(pos++).value;
                const auto parsed=std::stoi(value);
                const auto range=numeric.at(key);
                if(parsed<range.first||parsed>range.second)
                    fail("motion numeric property outside supported range");
            } else fail("unsupported Noqeri motion property: "+key);
            fields.emplace(key,std::move(value));
            take(",");take(";");
        }
        if(!fields.count("target"))fail("motion requires a target selector");
        const auto& target=fields.at("target");
        if(target.size()<2||target.size()>66||
           (target[0]!='.'&&target[0]!='#')||!wordStart(target[1])||
           !std::all_of(target.begin()+2,target.end(),[](unsigned char c){
               return std::isalnum(c)||c=='_'||c=='-';
           }))fail("motion target must be a safe .class or #id");
        const auto trigger=fields.count("trigger")?fields.at("trigger"):"mount";
        if(trigger!="mount"&&trigger!="scroll"&&trigger!="timeline")
            fail("motion trigger must be mount, scroll or timeline");
        const auto easing=fields.count("ease")?fields.at("ease"):"smooth";
        if(easing!="linear"&&easing!="in"&&easing!="out"&&
           easing!="inOut"&&easing!="back"&&easing!="smooth")
            fail("motion easing is not supported");
        if(fields.count("offset")&&fields.at("offset")!="0"&&trigger!="timeline")
            fail("motion offset requires trigger timeline");
        p.clientMotions.emplace(name,std::move(fields));
    }
    void timeline(){
        if(library)fail("timeline cannot be declared in UI library components");
        if(p.clientTimelines.size()>=32)fail("too many Noqeri motion timelines");
        const auto name=identifier();
        if(name.size()>64||p.clientTimelines.count(name)||p.clientMotions.count(name))
            fail("duplicate or oversized timeline name");
        expect("{");std::vector<std::string> steps;
        while(!take("}")){
            if(peek().value=="<eof>")fail("unterminated timeline");
            if(steps.size()>=32)fail("motion timeline exceeds 32 steps");
            steps.push_back(identifier());take(",");take(";");
        }
        if(steps.empty())fail("motion timeline must contain at least one step");
        p.clientTimelines.emplace(name,std::move(steps));
    }
    void navigation() {
        if (library) fail("navigation cannot be declared in UI library components");
        expect("{");
        std::set<std::string> fields;
        while (!take("}")) {
            const auto key=identifier();
            if (!fields.insert(key).second) fail("duplicate navigation property");
            expect(":");
            if (key=="transitions" || key=="prefetch") {
                const auto value=identifier();
                if (value!="true" && value!="false") fail("navigation flag requires true or false");
                if (key=="transitions") p.navigationTransitions=value=="true";
                else p.navigationPrefetch=value=="true";
            } else if (key=="duration") {
                if (peek().quoted || peek().value.empty() ||
                    !std::all_of(peek().value.begin(),peek().value.end(),[](char c){return c>='0'&&c<='9';}))
                    fail("navigation duration requires an integer");
                p.navigationDuration=std::stoi(tokens.at(pos++).value);
                if (p.navigationDuration<0 || p.navigationDuration>30000)
                    fail("navigation duration must be 0..30000 milliseconds");
            } else if (key=="ease") {
                p.navigationEase=literalString();
                if (p.navigationEase!="linear"&&p.navigationEase!="in"&&
                    p.navigationEase!="out"&&p.navigationEase!="inOut"&&
                    p.navigationEase!="back"&&p.navigationEase!="smooth")
                    fail("navigation easing is not supported");
            } else fail("unknown navigation property: "+key);
            take(","); take(";");
        }
    }
    void component() {
        const auto name=identifier();
        expect("("); Component c;
        if (!take(")")) {
            do {
                const auto param=identifier();
                if (take(":")) {
                    const auto type=identifier();
                    if (type!="string" && type!="int" && type!="float" && type!="bool")
                        fail("unsupported static component parameter type");
                }
                if (std::find(c.params.begin(),c.params.end(),param)!=c.params.end())
                    fail("duplicate parameter");
                c.params.push_back(param);
            } while (take(","));
            expect(")");
        }
        c.children=children();
        if (!p.components.emplace(name,std::move(c)).second) fail("duplicate component");
    }
public:
    Parser(std::string source,Project& project,bool fromLibrary=false):
        tokens(lex(source)),p(project),library(fromLibrary) {}
    void parse() {
        while (peek().value!="<eof>") {
            if (take(";")) continue;
            if (take("frontend")) {
                const auto target=identifier();
                if (target=="web") p.frontend="web";
                else if (target=="application"||target=="app") p.frontend="application";
                else fail("frontend must be web or application");
            } else if (take("module")) {
                identifier();
                while (take(".")) identifier();
            } else if (take("import")) {
                if(library) fail("native web UI imports are not allowed inside library components");
                if(peek().quoted) {
                    if(literalString()!="noqeri/ui")
                        fail("use import \"noqeri/ui\" as ui for the native UI library");
                } else {
                    if(!take("noqeri"))fail("use import \"noqeri/ui\" as ui");
                    expect("/");expect("ui"); // deprecated legacy spelling
                }
                expect("as");
                if (!p.uiAlias.empty()) fail("duplicate noqeri/ui import");
                p.uiAlias=identifier();
            } else if (take("component")) component();
            else if (!library && take("motion")) motion();
            else if (!library && take("timeline")) timeline();
            else if (!library && take("navigation")) navigation();
            else if (!library && take("load")) {
                const auto name=identifier();
                expect("from");
                const auto url=literalString();
                if(url.size()>256||url.size()<2||url.front()!='/'||url[1]=='/'||
                   url.find("//")!=std::string::npos||url.find("..")!=std::string::npos||
                   url.rfind("/__nq/",0)==0||
                   !std::all_of(url.begin(),url.end(),[](unsigned char ch) {
                       return std::isalnum(ch)!=0||ch=='/'||ch=='_'||ch=='-'||ch=='.';
                   }))fail("load requires a bounded same-origin absolute URL path");
                if(p.globals.count(name)||p.queries.count(name)||p.clientSubscriptions.count(name)||
                   !p.clientLoads.emplace(name,url).second)
                    fail("duplicate load name or name conflicts with state");
            }
            else if (!library && take("subscribe")) {
                const auto name=identifier();
                expect("from");
                const auto path=literalString();
                if(path.size()<2||path.size()>256||path.front()!='/'||path[1]=='/'||
                   path.find("//")!=std::string::npos||
                   !std::all_of(path.begin()+1,path.end(),[](unsigned char ch) {
                       return std::isalnum(ch)!=0||ch=='/'||ch=='_'||ch=='-';
                   }))fail("subscribe requires a bounded same-origin WebSocket path");
                if(p.globals.count(name)||p.queries.count(name)||p.clientLoads.count(name)||
                   !p.clientSubscriptions.emplace(name,path).second)
                    fail("duplicate subscribe name or name conflicts with state");
            }
            else if (!library && take("on")) {
                expect(".");expect("mount");
                if(p.hasClientMount)fail("duplicate on.mount declaration");
                p.hasClientMount=true;
                p.clientMount=mutations();
            }
            else if (!library && (take("let")||take("const")||take("persist"))) {
                const auto declaration=tokens.at(pos-1).value;
                const auto name=identifier(); expect("=");
                const auto value=expression();
                if(p.clientLoads.count(name)||p.clientSubscriptions.count(name)||
                   !p.globals.emplace(name,evaluate(value,{},p.globals)).second)
                    fail("duplicate global/load name");
                if (declaration=="let") p.mutableState.insert(name);
                if (declaration=="persist") p.persistentState.insert(name);
            } else if (!library && take("database")) {
                if(p.databaseConfigured) fail("database may be declared only once");
                p.databaseConfigured=true;
                expect("{"); std::set<std::string> fields;
                while(!take("}")) {
                    const auto key=identifier();expect(":");
                    if(!fields.insert(key).second)fail("duplicate database configuration field");
                    const auto value=evaluate(expression(),{},p.globals);
                    if(key=="engine")p.database.engine=value;
                    else if(key=="path")p.database.path=value;
                    else if(key=="dsn_env")p.database.dsnEnvironment=value;
                    else if(key=="binary_env")p.database.binaryEnvironment=value;
                    else if(key=="key_env")p.database.keyEnvironment=value;
                    else fail("unknown database configuration field");
                    take(",");take(";");
                }
            } else if (!library && take("query")) {
                const auto name=identifier();expect("=");
                const auto sql=literalString();
                if(!p.queries.emplace(name,sql).second || p.globals.count(name)||p.clientLoads.count(name)||p.clientSubscriptions.count(name))fail("duplicate query/global/load/subscribe name");
            } else if (!library && take("theme")) {
                expect("{");
                while (!take("}")) {
                    const auto key=identifier(); expect(":");
                    const auto value=expression();
                    if (!p.theme.emplace(key,evaluate(value,{},p.globals)).second)
                        fail("duplicate theme token");
                    take(","); take(";");
                }
            } else if (!library && take("style")) {
                if(p.hasStyles)fail("duplicate style declaration");
                p.hasStyles=true;
                p.styles=literalString();
                if(p.styles.size()>65536)fail("inline CSS exceeds 64 KiB");
                if(p.styles.find('\0')!=std::string::npos)
                    fail("inline CSS contains a NUL byte");
                for(unsigned char ch:p.styles)
                    if(ch<32 && ch!='\n' && ch!='\r' && ch!='\t')
                        fail("inline CSS contains unsupported control characters");
            } else if (!library && take("layout")) {
                if(p.hasLayout)fail("duplicate layout");
                p.hasLayout=true;p.layout=children();
            } else if (!library && take("route")) {
                const auto path=literalString();
                if (!p.routes.emplace(path,children()).second) fail("duplicate route");
            } else if (!library && take("api")) {
                std::string method = "GET";
                if (!peek().quoted && (peek().value == "get" || peek().value == "post" ||
                                       peek().value == "put" || peek().value == "delete" ||
                                       peek().value == "patch" || peek().value == "head")) {
                    method = tokens.at(pos++).value;
                    std::transform(method.begin(), method.end(), method.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                }
                const auto path = literalString();
                std::string authEnv;
                if (take("auth") || take("authorize")) {
                    authEnv = peek().quoted ? literalString() : identifier();
                }
                auto bodyNodes = children();
                ApiRoute apiRoute;
                apiRoute.method = method;
                apiRoute.path = path;
                apiRoute.authSecretEnv = authEnv;
                apiRoute.nodes = bodyNodes;
                p.apiRoutes.push_back(std::move(apiRoute));
                if (p.routes.find(path) == p.routes.end()) {
                    p.routes.emplace(path, bodyNodes);
                }
            } else if (!library && take("view")) {
                if (p.hasFallback) fail("duplicate fallback view");
                p.fallback=children(); p.hasFallback=true;
            } else fail(library?"unsupported UI library declaration":
                                    "unsupported static Noqeri declaration (no JS, events, or loaders)");
            take(";");
        }
    }
};
std::string escaped(const std::string& in) {
    std::string out; out.reserve(in.size());
    for (char c:in) {
        switch (c) {
            case '&': out+="&amp;"; break;
            case '<': out+="&lt;"; break;
            case '>': out+="&gt;"; break;
            case '"': out+="&quot;"; break;
            case '\'': out+="&#39;"; break;
            default: out+=c;
        }
    }
    return out;
}
bool validRoute(const std::string& route) {
    if(route.empty()||route[0]!='/'||route.find("//")!=std::string::npos||
       (route.size()>1&&route.back()=='/')||route.size()>256)return false;
    if(route=="/")return true;
    std::stringstream stream(route.substr(1));std::string segment;
    std::set<std::string> params;std::size_t segments=0;
    while(std::getline(stream,segment,'/')) {
        if(++segments>16||segment.empty()||segment.size()>64)return false;
        if(segment[0]==':') {
            const auto name=segment.substr(1);
            if(!validName(name)||!params.insert(name).second)return false;
        }else if(!std::all_of(segment.begin(),segment.end(),[](unsigned char c){
            return std::isalnum(c)||c=='_'||c=='-';
        }))return false;
    }
    return true;
}
bool dynamicRoute(const std::string& route) {
    return route.size()>1&&(route[1]==':'||route.find("/:")!=std::string::npos);
}

bool allowedTag(const std::string& tag) {
    static const std::set<std::string> tags={
        "a","abbr","article","aside","b","blockquote","br","button","caption","code",
        "dd","details","div","dl","dt","em","fieldset","figcaption","figure","footer",
        "form","h1","h2","h3","h4","h5","h6","header","hr","i","img","input",
        "label","li","main","nav","ol","option","p","picture","pre","section",
        "select","small","span","strong","summary","table","tbody","td","textarea",
        "th","thead","time","tr","ul"
    };
    return tags.count(tag)>0;
}
std::string safeAttr(const std::string& key) {
    static const std::set<std::string> attrs={
        "id","class","title","role","href","src","alt","type","name","value",
        "placeholder","for","disabled","checked","target","rel","tabindex",
        "action","method","required","minlength","maxlength","min","max","step","inputmode","autocomplete"
    };
    if (attrs.count(key)) return key;
    if (key.rfind("aria_",0)==0 || key.rfind("data_",0)==0) {
        for (std::size_t i=5;i<key.size();++i)
            if (!wordContinue(key[i])) throw std::runtime_error("invalid attribute name "+key);
        if (key.size()<=5) throw std::runtime_error("empty data or aria attribute");
        std::string result=key;
        std::replace(result.begin(),result.end(),'_','-');
        return result;
    }
    throw std::runtime_error("unsupported web-native attribute "+key);
}
bool safeUrl(const std::string& value) {
    const bool same=!value.empty()&&value[0]=='/'&&(value.size()<2||value[1]!='/');
    const bool https=value.rfind("https://",0)==0;
    const bool relative=value.rfind("./",0)==0&&! (value.rfind("./../",0)==0);
    const bool mail=value.rfind("mailto:",0)==0||value.rfind("tel:",0)==0;
    const bool anchor=value.rfind("#",0)==0;
    return (same||https||relative||mail||anchor) &&
        value.find('\\')==std::string::npos &&
        value.find('\r')==std::string::npos && value.find('\n')==std::string::npos;
}
// A component slot captures the caller's lexical bindings, not the callee's.
struct ComponentSlot {
    const std::vector<Node>& nodes;
    const std::map<std::string,std::string>& locals;
    const ComponentSlot* parent;
};
std::size_t componentSlotCount(const std::vector<Node>& nodes) {
    std::size_t count=0;
    for(const auto& n:nodes) {
        if(n.kind=="slot") ++count;
        count+=componentSlotCount(n.children);
    }
    return count;
}
void validateComponentSlot(const Component& component,const Node& call) {
    const auto count=componentSlotCount(component.children);
    if(count>1)throw std::runtime_error("component supports at most one slot {}");
    if(!call.children.empty()&&count==0)
        throw std::runtime_error("component has no slot for supplied children: "+call.tag);
}
std::string render(const std::vector<Node>& nodes,const Project& p,
                   const std::map<std::string,std::string>& locals={},int depth=0,
                   const std::vector<Node>* slotNodes=nullptr,const ComponentSlot* componentSlot=nullptr) {
    if (depth>32) throw std::runtime_error("component recursion limit exceeded");
    std::string result;
    for (const auto& n:nodes) {
        if(n.kind=="slot") {
            if(componentSlot) {
                result+=render(componentSlot->nodes,p,componentSlot->locals,depth+1,slotNodes,componentSlot->parent);
                continue;
            }
            if(!slotNodes)throw std::runtime_error("slot used outside component or layout");
            result+=render(*slotNodes,p,locals,depth+1,nullptr);continue;
        }
        if (n.kind=="text") {
            result+=escaped(evaluate(n.text,locals,p.globals));
            continue;
        }
        if (n.kind=="component") {
            std::string name=n.tag;
            if (name.find('.')!=std::string::npos) {
                const auto prefix=name.substr(0,name.find('.'));
                if (prefix!=p.uiAlias) throw std::runtime_error("undeclared component namespace "+prefix);
                name=name.substr(name.find('.')+1);
            }
            const auto component=p.components.find(name);
            if (component==p.components.end()) throw std::runtime_error("unknown component "+name);
            if (n.args.size()!=component->second.params.size())
                throw std::runtime_error("component argument count mismatch: "+name);
            std::map<std::string,std::string> arguments;
            for (std::size_t i=0;i<n.args.size();++i)
                arguments[component->second.params[i]]=evaluate(n.args[i],locals,p.globals);
            validateComponentSlot(component->second,n);
            const ComponentSlot frame{n.children,locals,componentSlot};
            result+=render(component->second.children,p,arguments,depth+1,slotNodes,&frame);
            continue;
        }
        if (!allowedTag(n.tag)) throw std::runtime_error("unsafe or unsupported HTML element "+n.tag);
        if (!n.actionId.empty()) throw std::runtime_error("events require serve-app, not static build");
        result+="<"+n.tag;
        bool blankTarget=false,hasRel=false;
        for (const auto& [key,expr]:n.attrs) {
            const auto attr=safeAttr(key);
            const auto value=evaluate(expr,locals,p.globals);
            if (attr=="href"||attr=="src"||attr=="action") {
                if (!safeUrl(value)) throw std::runtime_error("unsafe URL in "+attr);
            }
            if (attr=="method"&&value!="get") throw std::runtime_error("static forms support GET only");
            if (attr=="target") {
                if (value!="_self"&&value!="_blank") throw std::runtime_error("unsupported target");
                blankTarget=value=="_blank";
            }
            if (attr=="rel") hasRel=true;
            if (attr=="disabled"||attr=="checked"||attr=="required") {
                if (value!="false"&&value!="0"&&value!="") result+=" "+attr;
            } else result+=" "+attr+"=\""+escaped(value)+"\"";
        }
        if (blankTarget&&!hasRel) result+=" rel=\"noopener noreferrer\"";
        result+=">";
        if (n.tag=="input"||n.tag=="img"||n.tag=="br"||n.tag=="hr") {
            if (!n.children.empty()) throw std::runtime_error("void HTML element cannot have children");
        } else {
            result+=render(n.children,p,locals,depth+1,slotNodes,componentSlot);
            result+="</"+n.tag+">";
        }
    }
    return result;
}
std::string css(const std::map<std::string,std::string>& theme,const std::string& customStyles={}) {
    std::map<std::string,std::string> tokens={
        {"primary","#3158d5"},{"accent","#15803d"},{"background","#f7f8fc"},
        {"surface","#ffffff"},{"text","#1b2436"},{"muted","#526177"},
        {"border","#d9e0eb"},{"radius","12"}
    };
    for (const auto& [key,value]:theme) {
        if (!tokens.count(key)) throw std::runtime_error("unknown web-native theme token: "+key);
        if (key=="radius") {
            if (value.empty()||value.size()>2||
                !std::all_of(value.begin(),value.end(),[](char c){return c>='0'&&c<='9';})||
                std::stoi(value)>32) throw std::runtime_error("theme radius must be 0..32");
        } else {
            if (value.size()!=4 && value.size()!=7) throw std::runtime_error("theme color must be hex");
            if (value[0]!='#'||!std::all_of(value.begin()+1,value.end(),[](char c){
                return std::isxdigit(static_cast<unsigned char>(c))!=0;
            })) throw std::runtime_error("theme color must be hex");
        }
        tokens[key]=value;
    }
    std::string out=":root{\n";
    for (const auto& [key,value]:tokens)
        out+="--nq-"+key+":"+value+(key=="radius"?"px":"")+";\n";
    out+="}\n";
    out+=R"CSS(*,*::before,*::after{box-sizing:border-box}
body{margin:0;color:var(--nq-text);background:var(--nq-background);font:16px/1.6 system-ui,sans-serif}
button,input{font:inherit}a{color:var(--nq-primary)}
:focus-visible{outline:3px solid var(--nq-accent);outline-offset:3px}
.nq-page{width:min(100% - 2rem,72rem);margin:2rem auto}
.nq-title{margin:.2rem 0 1rem;font-size:clamp(1.8rem,3vw,3rem);line-height:1.15}
.nq-lead{color:var(--nq-muted);font-size:1.12rem}
.nq-page-header{margin:0 0 2rem;max-width:56rem}
.nq-eyebrow{margin:0 0 .5rem;color:var(--nq-primary);font-size:.78rem;font-weight:750;text-transform:uppercase;letter-spacing:.13em}
.nq-section-header{margin:1.5rem 0 1rem}
.nq-section-title{margin:0 0 .45rem;font-size:clamp(1.15rem,2vw,1.55rem);line-height:1.3}
.nq-muted,.nq-field-help,.nq-footer{color:var(--nq-muted)}
.nq-field-help{font-size:.85rem}
.nq-field-error{color:#a32132;font-size:.9rem;font-weight:600}
.nq-panel{padding:1.5rem;border:1px solid var(--nq-border);border-radius:var(--nq-radius);background:var(--nq-surface)}
.nq-empty{margin:2rem 0;padding:2rem;border:1px dashed var(--nq-border);border-radius:var(--nq-radius);text-align:center}
.nq-footer{margin-top:3rem;padding:1.5rem 0;border-top:1px solid var(--nq-border);font-size:.85rem}
.nq-button-secondary{background:transparent;color:var(--nq-primary)}
.nq-stack > * + *{margin-top:1rem}
.nq-card{padding:1.5rem;background:var(--nq-surface);border:1px solid var(--nq-border);border-radius:var(--nq-radius);margin:1rem 0}
.nq-card-title{margin:0 0 .35rem;font-size:1.2rem}
.nq-button{display:inline-flex;align-items:center;justify-content:center;border:1px solid var(--nq-primary);border-radius:var(--nq-radius);padding:.65rem 1.1rem;background:var(--nq-primary);color:white;cursor:pointer;text-decoration:none;font-weight:600}
.nq-button:disabled{opacity:.5;cursor:not-allowed}
.nq-badge{display:inline-block;padding:.16rem .65rem;border-radius:999px;background:var(--nq-background);color:var(--nq-primary);border:1px solid var(--nq-border);font-size:.85rem}
.nq-alert{padding:1rem;border-left:4px solid var(--nq-accent);border-radius:var(--nq-radius);background:var(--nq-surface)}
.nq-navbar{display:flex;flex-wrap:wrap;align-items:center;gap:1rem;padding:.8rem 0;border-bottom:1px solid var(--nq-border)}
.nq-navbar a{font-weight:600;text-decoration:none}
.nq-field{display:grid;gap:.3rem;margin-bottom:1rem}.nq-field label{font-weight:600}
.nq-field input,.nq-field textarea{width:100%;min-height:2.6rem;padding:.5rem .75rem;border:1px solid var(--nq-border);border-radius:var(--nq-radius);color:var(--nq-text);background:var(--nq-surface)}
.nq-stat-value{font-size:2rem;font-weight:750;line-height:1.2}
.nq-stat-label{font-size:.9rem;color:var(--nq-muted)}
)CSS";
    if(!customStyles.empty())out+="\n"+customStyles+"\n";
    return out;
}

int motionNumber(const std::map<std::string,std::string>& fields,const std::string& key,int fallback) {
    const auto it=fields.find(key);
    if(it==fields.end())return fallback;
    return std::stoi(it->second);
}
std::string motionField(const std::map<std::string,std::string>& fields,const std::string& key,
                        const std::string& fallback={}) {
    const auto it=fields.find(key);
    return it==fields.end()?fallback:it->second;
}
std::string motionEasing(const std::string& value) {
    if(value=="linear")return "linear";
    if(value=="in")return "ease-in";
    if(value=="out")return "ease-out";
    if(value=="inOut")return "ease-in-out";
    if(value=="back")return "cubic-bezier(.34,1.56,.64,1)";
    return "cubic-bezier(.22,1,.36,1)";
}
std::string motionTransform(const std::map<std::string,std::string>& fields,bool finish) {
    const auto x=motionNumber(fields,finish?"toX":"fromX",0);
    const auto y=motionNumber(fields,finish?"toY":"fromY",0);
    const auto scale=motionNumber(fields,finish?"toScale":"fromScale",100);
    const auto rotation=motionNumber(fields,finish?"toRotation":"fromRotation",0);
    return "translate("+std::to_string(x)+"px,"+std::to_string(y)+"px) rotate("+
           std::to_string(rotation)+"deg) scale("+std::to_string(scale/100.0)+")";
}
void validateNativeMotions(const Project& project) {
    std::set<std::string> used;
    for(const auto& [timeline,steps]:project.clientTimelines) {
        for(const auto& step:steps) {
            const auto it=project.clientMotions.find(step);
            if(it==project.clientMotions.end())
                throw std::runtime_error("unknown Noqeri motion timeline step: "+step);
            const auto trigger=motionField(it->second,"trigger","mount");
            if(trigger!="timeline")
                throw std::runtime_error("timeline step must use trigger timeline: "+step);
            if(!used.insert(step).second)
                throw std::runtime_error("motion step cannot belong to multiple timelines: "+step);
        }
    }
    for(const auto& [name,fields]:project.clientMotions)
        if(motionField(fields,"trigger","mount")=="timeline"&&!used.count(name))
            throw std::runtime_error("timeline-triggered motion has no timeline: "+name);
}
std::string motionCss(const Project& project) {
    if(project.clientMotions.empty())return {};
    validateNativeMotions(project);
    std::map<std::string,int> timelineDelay;
    for(const auto& [timeline,steps]:project.clientTimelines) {
        int cursor=0;
        for(const auto& step:steps) {
            const auto& fields=project.clientMotions.at(step);
            const int start=std::max(0,cursor+motionNumber(fields,"offset",0));
            timelineDelay[step]=start;
            const int duration=motionNumber(fields,"duration",500);
            const int repeat=motionNumber(fields,"repeat",0)+1;
            const int stagger=motionNumber(fields,"stagger",0);
            cursor=std::max(cursor,start+motionNumber(fields,"delay",0)+duration*repeat+stagger*31);
        }
    }
    std::string out="\n/* Native Noqeri motion: CSS-only, no Node.js or browser JavaScript required. */\n";
    for(const auto& [name,fields]:project.clientMotions) {
        const auto target=fields.at("target");
        const int fromOpacity=motionNumber(fields,"fromOpacity",100);
        const int toOpacity=motionNumber(fields,"toOpacity",100);
        const int duration=motionNumber(fields,"duration",500);
        const int delay=motionNumber(fields,"delay",0)+(timelineDelay.count(name)?timelineDelay.at(name):0);
        const int repeat=motionNumber(fields,"repeat",0)+1;
        const int stagger=motionNumber(fields,"stagger",0);
        const auto direction=motionField(fields,"yoyo","false")=="true"?"alternate":"normal";
        const auto easing=motionEasing(motionField(fields,"ease","smooth"));
        out+="@keyframes nq-motion-"+name+" { from { opacity:"+std::to_string(fromOpacity/100.0)+
             "; transform:"+motionTransform(fields,false)+"; } to { opacity:"+
             std::to_string(toOpacity/100.0)+"; transform:"+motionTransform(fields,true)+"; } }\n";
        out+=target+" { animation-name:nq-motion-"+name+"; animation-duration:"+
             std::to_string(duration)+"ms; animation-delay:"+std::to_string(delay)+
             "ms; animation-timing-function:"+easing+"; animation-fill-mode:both; animation-iteration-count:"+
             std::to_string(repeat)+"; animation-direction:"+direction+"; }\n";
        if(stagger>0) {
            for(int index=1;index<=32;++index)
                out+=target+":nth-child("+std::to_string(index)+") { animation-delay:"+
                     std::to_string(delay+stagger*(index-1))+"ms; }\n";
        }
        if(motionField(fields,"trigger","mount")=="scroll")
            out+="@supports (animation-timeline:view()) { "+target+
                 " { animation-timeline:view(); animation-range:entry 0% cover 35%; } }\n";
        out+="@media (prefers-reduced-motion:reduce) { "+target+" { animation:none !important; opacity:"+
             std::to_string(toOpacity/100.0)+"; transform:"+motionTransform(fields,true)+"; } }\n";
    }
    return out;
}
std::string navigationCss(const Project& project) {
    if (!project.navigationTransitions) return {};
    const auto easing=motionEasing(project.navigationEase);
    const auto duration=std::to_string(project.navigationDuration)+"ms";
    return "\n/* Native Noqeri document navigation: CSS/View Transitions, no JavaScript required. */\n"
        "@view-transition { navigation: auto; }\n"
        "::view-transition-old(root),::view-transition-new(root) { animation-duration:"+duration+
        "; animation-timing-function:"+easing+"; }\n"
        "::view-transition-old(root) { animation-name:nq-document-out; }\n"
        "::view-transition-new(root) { animation-name:nq-document-in; }\n"
        "@keyframes nq-document-out { to { opacity:0; transform:translateY(-.35rem); } }\n"
        "@keyframes nq-document-in { from { opacity:0; transform:translateY(.35rem); } }\n"
        "@media (prefers-reduced-motion:reduce) { @view-transition { navigation:none; } }\n";
}
std::string navigationHead(const Project& project) {
    if (!project.navigationPrefetch) return {};
    std::string head;
    for (const auto& [route,_]:project.routes)
        if (route!="/") head+="<link rel=\"prefetch\" as=\"document\" href=\""+route+"\">";
    return head;
}
std::string applicationManifest(const Project& project) {
    return "{\n  \"schema\": 1,\n  \"frontend\": \"application\",\n  \"runtime\": \"noqeri-native-web\",\n  \"javascript_required\": false,\n  \"entry\": \"index.html\",\n  \"navigation_transitions\": "+
        std::string(project.navigationTransitions?"true":"false")+",\n  \"routes\": "+
        std::to_string(project.routes.size())+"\n}\n";
}
fs::path uiSource(const char* argv0) {
    if (const char* env=std::getenv("NOQERI_WEB_UI_PATH")) return env;
    const fs::path executable=fs::absolute(argv0).parent_path();
    const std::vector<fs::path> locations={
        fs::current_path()/"Lib/web/ui.noqeri",
        executable/"../share/noqeri/Lib/web/ui.noqeri",
        executable/"../Lib/web/ui.noqeri",
#ifdef NOQERI_UI_SOURCE
        fs::path(NOQERI_UI_SOURCE),
#endif
    };
    for (const auto& path:locations) {
        std::error_code ec;
        if (fs::is_regular_file(path,ec)) return path;
    }
    throw std::runtime_error("cannot find Lib/web/ui.noqeri (set NOQERI_WEB_UI_PATH)");
}
void writeText(const fs::path& file,const std::string& content) {
    fs::create_directories(file.parent_path());
    std::error_code ec;
    if(fs::is_regular_file(file,ec)&&fs::file_size(file,ec)==content.size()&&!ec){
        std::ifstream existing(file,std::ios::binary);
        std::string current((std::istreambuf_iterator<char>(existing)),std::istreambuf_iterator<char>());
        if(!existing.bad()&&current==content)return;
    }
    std::ofstream output(file,std::ios::binary|std::ios::trunc);
    if (!output) throw std::runtime_error("cannot write output "+file.string());
    output << content;
    if (!output) throw std::runtime_error("failed writing "+file.string());
}
std::string htmlPage(const std::string& page,const std::string& cssPath,bool reactive=false,
                     const Project* project=nullptr) {
    const std::string scriptPolicy=reactive?"; script-src 'self'; connect-src 'self'":"";
    const std::string clientScript=reactive?
        "<script defer src=\"/__nq/reactive.js\"></script>":"";
    const std::string navigation=project?navigationHead(*project):std::string{};
    const std::string frontend=project&&project->frontend=="application"?
        "<meta name=\"noqeri-frontend\" content=\"application\">":"";
    return "<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           +frontend+navigation+
           "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
           "style-src 'self'; img-src 'self' data:"+scriptPolicy+"; form-action 'self'; base-uri 'none'\">"
           "<title>Noqeri native web</title><link rel=\"stylesheet\" href=\""+cssPath+
           "\">"+clientScript+"</head><body>"+page+"</body></html>\n";
}
// A single view is a complete Noqeri web application: treat it as the
// home route for native static output and server-rendered actions. Explicit
// routes keep their existing 404 fallback semantics unchanged.
void promoteStandaloneView(Project& project) {
    if(project.routes.empty()&&project.hasFallback) {
        project.routes.emplace("/",std::move(project.fallback));
        project.hasFallback=false;
    }
}
// Accept an application directory or a single .noqeri file. A file does not
// need a manifest, a JS bundler or a separate CSS file.
fs::path webEntry(const fs::path& input) {
    const auto resolved=fs::weakly_canonical(input);
    std::error_code ec;
    if(fs::is_directory(resolved,ec))return resolved/"main.noqeri";
    if(fs::is_regular_file(resolved,ec)&&resolved.extension()==".noqeri")return resolved;
    throw std::runtime_error("native web input must be a .noqeri file or project directory");
}
void build(const fs::path& input,const fs::path& output,const char* executable,bool application=false) {
    const fs::path sourceFile=webEntry(input);
    const fs::path root=sourceFile.parent_path();
    const fs::path dest=fs::absolute(output).lexically_normal();
    if (root==dest || dest.string().rfind(root.string()+std::string(1,fs::path::preferred_separator),0)==0)
        throw std::runtime_error("output must not be inside the source project");
    Project project;
    Parser(readText(sourceFile),project).parse();
    if (application) project.frontend="application";
    promoteStandaloneView(project);
    if(!project.clientLoads.empty()||!project.clientSubscriptions.empty()||project.hasClientMount)
        throw std::runtime_error("browser load/subscribe/mount requires build-client, not static build");
    if (project.routes.empty()) throw std::runtime_error("native web app requires at least one view or route");
    if(project.databaseConfigured||!project.queries.empty())
        throw std::runtime_error("database queries require serve-app, not static build");
    if (!project.uiAlias.empty()) Parser(readText(uiSource(executable)),project,true).parse();
    for (const auto& [route,_]:project.routes)
        if (!validRoute(route)) throw std::runtime_error("unsafe static route: "+route);
    for(const auto& [route,_]:project.routes)
        if(dynamicRoute(route))throw std::runtime_error("parameterized routes require serve-app, not static build");
    // Validate ALL routes and fallback before creating any output files.
    std::map<fs::path,std::string> pages;
    for (const auto& [route,nodes]:project.routes) {
        fs::path relative="index.html";
        int depth=0;
        if (route!="/") {
            std::stringstream ss(route.substr(1)); std::string segment; fs::path parts;
            while (std::getline(ss,segment,'/')) { parts/=segment; ++depth; }
            relative=parts/"index.html";
        }
        std::string cssPath;
        for(int d=0;d<depth;++d)cssPath+="../";
        cssPath+="theme.css";
        pages.emplace(relative,htmlPage(project.hasLayout?
            render(project.layout,project,{},0,&nodes):render(nodes,project),cssPath,false,&project));
    }
    if (project.hasFallback) pages.emplace("404.html",htmlPage(project.hasLayout?
        render(project.layout,project,{},0,&project.fallback):render(project.fallback,project),"theme.css",false,&project));
    const auto styles=css(project.theme,project.styles)+motionCss(project)+navigationCss(project);
    fs::create_directories(dest);
    for (const auto& [name,html]:pages) writeText(dest/name,html);
    writeText(dest/"theme.css",styles);
    if (project.frontend=="application") writeText(dest/"noqeri-application.json",applicationManifest(project));
    std::cout << "noqeri-web: rendered "<<project.routes.size()
              <<" static routes (no Node.js, JavaScript, or runtime dependencies) into "<<dest<<"\n";
}
#include "web_native_client.hpp"
#if !defined(_WIN32)
void sendAll(int fd,const std::string& data) {
    std::size_t offset=0;
    while (offset<data.size()) {
        const auto sent=::send(fd,data.data()+offset,data.size()-offset,0);
        if (sent>0) {
            offset+=static_cast<std::size_t>(sent);
        } else if (sent<0 && errno==EINTR) {
            continue;
        } else if (sent<0 && (errno==EAGAIN||errno==EWOULDBLOCK)) {
            pollfd pfd{fd,POLLOUT,0};
            if (::poll(&pfd,1,4000)<=0) return;
        } else {
            return;
        }
    }
}
void sendParts(int fd,const std::string& head,const std::string& body) {
    if (body.empty()) { sendAll(fd,head); return; }
    std::size_t off0=0, off1=0;
    while (off0<head.size() || off1<body.size()) {
        struct iovec iov[2];
        int iovcnt=0;
        if (off0<head.size()) {
            iov[iovcnt].iov_base=const_cast<char*>(head.data()+off0);
            iov[iovcnt].iov_len=head.size()-off0;
            ++iovcnt;
        }
        if (off1<body.size()) {
            iov[iovcnt].iov_base=const_cast<char*>(body.data()+off1);
            iov[iovcnt].iov_len=body.size()-off1;
            ++iovcnt;
        }
        const auto sent=::writev(fd,iov,iovcnt);
        if (sent>0) {
            std::size_t rem=static_cast<std::size_t>(sent);
            if (off0<head.size()) {
                const std::size_t take=std::min(rem,head.size()-off0);
                off0+=take; rem-=take;
            }
            if (rem>0 && off1<body.size()) {
                off1+=std::min(rem,body.size()-off1);
            }
        } else if (sent<0 && errno==EINTR) {
            continue;
        } else if (sent<0 && (errno==EAGAIN||errno==EWOULDBLOCK)) {
            pollfd pfd{fd,POLLOUT,0};
            if (::poll(&pfd,1,4000)<=0) return;
        } else {
            return;
        }
    }
}
// Static preview workers own one connection at a time.
thread_local bool previewKeepAlive=false;
void respond(int fd,int status,const std::string& mime,const std::string& data,bool head,const std::string& cache="no-store",const std::string& extraHeaders="") {
    const std::string reason=status==200?"OK":status==404?"Not Found":
                             status==405?"Method Not Allowed":status==304?"Not Modified":"Bad Request";
    const std::string header="HTTP/1.1 "+std::to_string(status)+" "+reason+"\r\n"
        "Content-Type: "+mime+"\r\n"+(status==304?std::string{}:"Content-Length: "+std::to_string(data.size())+"\r\n")+
        (previewKeepAlive?std::string("Connection: keep-alive\r\nKeep-Alive: timeout=2, max=100\r\n"):std::string("Connection: close\r\n"))+
        "X-Content-Type-Options: nosniff\r\n"
        "X-Frame-Options: DENY\r\nCross-Origin-Resource-Policy: same-origin\r\n"
        "Cross-Origin-Opener-Policy: same-origin\r\nReferrer-Policy: no-referrer\r\n"
        "Permissions-Policy: geolocation=(), microphone=(), camera=(), payment=(), usb=()\r\n"
        "Cache-Control: "+cache+"\r\n"+extraHeaders+
        "Content-Security-Policy: default-src 'none'; style-src 'self'; script-src 'self' 'wasm-unsafe-eval'; "
        "connect-src 'self'; img-src 'self' data:; font-src 'self'; form-action 'self'; frame-ancestors 'none'; base-uri 'none'\r\n\r\n";
    sendAll(fd,header);
    if (!head && status!=304) sendAll(fd,data);
}
std::string previewTrim(std::string s){
    const auto a=s.find_first_not_of(" \t"),b=s.find_last_not_of(" \t");
    return a==std::string::npos?std::string{}:s.substr(a,b-a+1);
}
std::string previewHeader(const std::string& request,const std::string& name) {
    std::istringstream in(request);std::string line;std::getline(in,line);std::string result;
    while(std::getline(in,line)){
        if(!line.empty()&&line.back()=='\r')line.pop_back();if(line.empty())break;
        const auto pos=line.find(':');if(pos==std::string::npos)continue;
        auto key=line.substr(0,pos);for(char& c:key)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if(key==name){if(!result.empty())result+=",";result+=line.substr(pos+1);}
    }
    return result;
}
double previewQuality(const std::string& header,const std::string& encoding){
    std::istringstream in(header);std::string item;double wildcard=0;
    while(std::getline(in,item,',')){
        const auto semi=item.find(';');auto name=previewTrim(item.substr(0,semi));
        for(char& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        double q=1;
        if(semi!=std::string::npos){
            const auto param=previewTrim(item.substr(semi+1));
            try{std::size_t used=0;if(param.rfind("q=",0)!=0)q=0;else {q=std::stod(param.substr(2),&used);if(used!=param.size()-2||!std::isfinite(q)||q<0||q>1)q=0;}}catch(...){q=0;}
        }
        if(name==encoding)return q;if(name=="*")wildcard=q;
    }
    return wildcard;
}
std::string previewAsset(const fs::path& path){
    std::ifstream stream(path,std::ios::binary);
    if(!stream)throw std::runtime_error("cannot open static asset");
    std::string data;char bytes[16384];
    while(stream.read(bytes,sizeof bytes)||stream.gcount()){
        if(data.size()+static_cast<std::size_t>(stream.gcount())>16*1024*1024)throw std::runtime_error("static asset too large");
        data.append(bytes,static_cast<std::size_t>(stream.gcount()));
    }
    if(stream.bad())throw std::runtime_error("cannot read static asset");return data;
}
// SHA-256 validates content-addressed filenames before granting immutable cache
// policy. This is a public asset hash, not a signature or authentication token.
std::string previewSha256(const std::string& data){
    static constexpr std::uint32_t k[64]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    std::uint32_t h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const auto rot=[](std::uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));};
    const auto bits=static_cast<std::uint64_t>(data.size())*8;
    const std::size_t padded=((data.size()+9+63)/64)*64;
    for(std::size_t off=0;off<padded;off+=64){
        std::uint32_t w[64]={};
        for(unsigned i=0;i<64;++i){
            const auto pos=off+i;
            unsigned byte=0;
            if(pos<data.size())byte=static_cast<unsigned char>(data[pos]);
            else if(pos==data.size())byte=128;
            else if(pos>=padded-8)byte=static_cast<unsigned>((bits>>((padded-1-pos)*8))&255);
            w[i/4]|=static_cast<std::uint32_t>(byte)<<(24-8*(i%4));
        }
        for(unsigned i=16;i<64;++i){
            const auto a=w[i-15],b=w[i-2];
            w[i]=w[i-16]+(rot(a,7)^rot(a,18)^(a>>3))+w[i-7]+(rot(b,17)^rot(b,19)^(b>>10));
        }
        auto a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],j=h[7];
        for(unsigned i=0;i<64;++i){
            const auto t1=j+(rot(e,6)^rot(e,11)^rot(e,25))+((e&f)^((~e)&g))+k[i]+w[i];
            const auto t2=(rot(a,2)^rot(a,13)^rot(a,22))+((a&b)^(a&c)^(b&c));
            j=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=j;
    }
    std::ostringstream out;out<<std::hex<<std::setfill('0');
    for(auto x:h)out<<std::setw(8)<<x;
    return out.str();
}
bool previewImmutable(const fs::path& relative,const std::string& data){
    if(relative.parent_path().generic_string()!="__noqeri/immutable")return false;
    const auto hash=relative.stem().string();
    return hash.size()==64&&hash==previewSha256(data);
}
std::string previewEtag(const std::string& data,const std::string& encoding){
    // Weak cache validator, not an integrity or authentication hash.
    std::uint64_t h=14695981039346656037ULL;
    for(unsigned char c:data){h^=c;h*=1099511628211ULL;}
    std::ostringstream tag;tag<<"W/\""<<std::hex<<h<<"-"<<data.size()<<"-"<<encoding<<"\"";return tag.str();
}
bool previewMatch(const std::string& header,const std::string& tag){
    std::istringstream in(header);std::string item;
    while(std::getline(in,item,',')){item=previewTrim(item);if(item=="*"||item==tag||"W/"+item==tag)return true;}
    return false;
}
std::string nativeStaticHost() {
    const char* configured=std::getenv("NOQERI_WEB_HOST");
    const std::string host=configured&&*configured?configured:"127.0.0.1";
    in_addr parsed{};
    if(host!="localhost"&&::inet_pton(AF_INET,host.c_str(),&parsed)!=1)
        throw std::runtime_error("NOQERI_WEB_HOST must be localhost or an IPv4 address");
    return host=="localhost"?"127.0.0.1":host;
}
bool previewReadRequest(int client,std::string& buffered,std::string& request){
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    for(;;){
        const auto end=buffered.find("\r\n\r\n");
        if(end!=std::string::npos){
            if(end+4>8192)return false;
            request=buffered.substr(0,end+4);buffered.erase(0,end+4);return true;
        }
        if(buffered.size()>=8192)return false;
        const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now()).count();
        if(remaining<=0)return false;
        pollfd pfd{client,POLLIN,0};
        const int ready=::poll(&pfd,1,static_cast<int>(remaining));
        if(ready<0&&errno==EINTR)continue;
        if(ready<=0)return false;
        char bytes[4096];const auto got=::recv(client,bytes,sizeof bytes,0);
        if(got<0&&errno==EINTR)continue;
        if(got<=0)return false;
        buffered.append(bytes,static_cast<std::size_t>(got));
    }
}
bool previewHeadersValid(const std::string& request,bool http11){
    std::istringstream in(request);std::string line;std::getline(in,line);
    unsigned host=0,cl=0;
    while(std::getline(in,line)){
        if(!line.empty()&&line.back()=='\r')line.pop_back();else return false;
        if(line.empty())break;
        const auto pos=line.find(':');if(pos==0||pos==std::string::npos)return false;
        auto key=line.substr(0,pos);
        for(char& ch:key){
            const unsigned char c=static_cast<unsigned char>(ch);
            if(!(std::isalnum(c)||std::string("!#$%&'*+-.^_").find(ch)!=std::string::npos||ch=='\x60'||ch=='|'||ch=='~'))return false;
            ch=static_cast<char>(std::tolower(c));
        }
        const auto val=previewTrim(line.substr(pos+1));
        for(unsigned char ch:val)if((ch<32&&ch!='\t')||ch==127)return false;
        if(key=="host"){if(++host>1||val.empty()||val.find(',')!=std::string::npos)return false;}
        if(key=="transfer-encoding"||key=="expect"||key=="upgrade")return false;
        if(key=="content-length"&&(++cl>1||val!="0"))return false;
    }
    return !http11||host==1;
}
bool previewConnectionToken(const std::string& request,const std::string& token){
    std::istringstream in(previewHeader(request,"connection"));std::string value;
    while(std::getline(in,value,',')){
        value=previewTrim(value);
        for(char& c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if(value==token)return true;
    }
    return false;
}
void serve(const fs::path& input,int port) {
    if (port<1024||port>65535) throw std::runtime_error("port must be 1024..65535");
    const auto root=fs::canonical(input);
    const int server=::socket(AF_INET,SOCK_STREAM,0);
    if (server<0) throw std::runtime_error("cannot open HTTP listening socket");
    const int reuse=1;
    ::setsockopt(server,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));
    sockaddr_in addr{};
    addr.sin_family=AF_INET; addr.sin_port=htons(static_cast<unsigned short>(port));
    const auto host=nativeStaticHost();
    if(::inet_pton(AF_INET,host.c_str(),&addr.sin_addr)!=1)
        throw std::runtime_error("invalid native web bind address");
    if (::bind(server,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))!=0 ||
        ::listen(server,16)!=0) {
        ::close(server);
        throw std::runtime_error("cannot bind localhost HTTP port");
    }
    ::signal(SIGPIPE,SIG_IGN);
    std::cout<<"noqeri-web: serving http://"<<host<<":"<<port<<" (Ctrl+C to stop)\n"<<std::flush;
    // Bounded workers avoid a single idle persistent connection blocking all
    // other clients. Each worker handles complete request framing and pipelining.
    std::mutex guard;std::condition_variable ready;std::deque<int> queue;
    auto handle=[&](int client){
        timeval timeout{};timeout.tv_sec=2;
        ::setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        ::setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
        std::string buffered,line;
        for(unsigned requestCount=0;requestCount<100;++requestCount){
        previewKeepAlive=false;
        if(!previewReadRequest(client,buffered,line))break;
        const auto end=line.find("\r\n");
        const auto first=line.substr(0,end);
        std::istringstream parts(first);
        std::string method,path,protocol,extra;
        parts>>method>>path>>protocol>>extra;
        const bool head=method=="HEAD";
        const bool validProtocol=protocol=="HTTP/1.1"||protocol=="HTTP/1.0";
        if(!validProtocol||!previewHeadersValid(line,protocol=="HTTP/1.1")){
            respond(client,400,"text/plain","Bad Request",head);break;
        }
        previewKeepAlive=requestCount<99&&!previewConnectionToken(line,"close")&&
            (protocol=="HTTP/1.1"||previewConnectionToken(line,"keep-alive"));
        if (method!="GET"&&!head){previewKeepAlive=false;respond(client,405,"text/plain","Method Not Allowed",false);break;}
        if (!extra.empty()||(protocol!="HTTP/1.1"&&protocol!="HTTP/1.0")||
                 path.empty()||path[0]!='/'||path.find('%')!=std::string::npos||
                 path.find('\\')!=std::string::npos||path.find("//")!=std::string::npos||
                 path.find("..")!=std::string::npos||path.find('\0')!=std::string::npos) {
            previewKeepAlive=false;respond(client,400,"text/plain","Bad Request",head);
        } else {
            path=path.substr(0,path.find('?'));
            if (path=="/") path="/index.html";
            else if (path.back()=='/') path+="index.html";
            else if (path.find('.')==std::string::npos) path+="/index.html";
            const fs::path filename=root/path.substr(1);
            std::error_code ec;
            const auto canonicalFile=fs::weakly_canonical(filename,ec);
            const auto relativeFile=canonicalFile.lexically_relative(root);
            const bool inside=!ec && !relativeFile.empty() &&
                *relativeFile.begin()!=".." && !relativeFile.is_absolute();
            static const std::map<std::string,std::string> previewTypes={
                {".html","text/html; charset=utf-8"},
                {".css","text/css; charset=utf-8"},
                {".mjs","text/javascript; charset=utf-8"},
                {".js","text/javascript; charset=utf-8"},
                {".json","application/json; charset=utf-8"},
                {".svg","image/svg+xml"},
                {".png","image/png"},
                {".webp","image/webp"},
                {".ico","image/x-icon"},
                {".woff2","font/woff2"},{".woff","font/woff"},{".wasm","application/wasm"},{".jpg","image/jpeg"},{".jpeg","image/jpeg"},{".gif","image/gif"},{".txt","text/plain; charset=utf-8"},{".webmanifest","application/manifest+json"}
            };
            const auto accepted=previewTypes.find(canonicalFile.extension().string());
            if (inside && fs::is_regular_file(canonicalFile,ec) &&
                fs::file_size(canonicalFile,ec)<=16*1024*1024 &&
                accepted!=previewTypes.end()) {
                try{
                    const auto acceptEncoding=previewHeader(line,"accept-encoding");
                    fs::path selected=canonicalFile;std::string encoding="identity";
                    const double br=previewQuality(acceptEncoding,"br"),gz=previewQuality(acceptEncoding,"gzip");
                    std::array<std::pair<std::string,double>,2> choices{{{"br",br},{"gzip",gz}}};
                    if(gz>br)std::swap(choices[0],choices[1]);
                    for(const auto& choice:choices){
                        if(choice.second<=0)continue;
                        auto candidate=fs::weakly_canonical(canonicalFile.string()+(choice.first=="br"?".br":".gz"),ec);
                        auto rel=candidate.lexically_relative(root);
                        if(ec||rel.empty()||rel.is_absolute()||*rel.begin()==".."||!fs::is_regular_file(candidate,ec))continue;
                        if(fs::file_size(candidate,ec)>16*1024*1024||ec)continue;
                        auto modified=fs::last_write_time(candidate,ec);if(ec)continue;
                        auto original=fs::last_write_time(canonicalFile,ec);if(ec||modified<original)continue;
                        selected=candidate;encoding=choice.first;break;
                    }
                    const auto data=previewAsset(selected),tag=previewEtag(data,encoding);
                    const bool immutable=relativeFile.parent_path().generic_string()=="__noqeri/immutable"&&previewImmutable(relativeFile,encoding=="identity"?data:previewAsset(canonicalFile));
                    std::string headers="Vary: Accept-Encoding\r\nETag: "+tag+"\r\n";
                    if(encoding!="identity")headers+="Content-Encoding: "+encoding+"\r\n";
                    const bool unchanged=previewMatch(previewHeader(line,"if-none-match"),tag);
                    respond(client,unchanged?304:200,accepted->second,data,head,immutable?"public, max-age=31536000, immutable":"public, no-cache",headers);
                }catch(const std::exception&){respond(client,404,"text/plain","Not Found",head);}
            } else {
                const auto fallback=root/"404.html";
                const auto data=fs::is_regular_file(fallback,ec)?readText(fallback):std::string("Not Found");
                respond(client,404,"text/html; charset=utf-8",data,head);
            }
        }
        if(!previewKeepAlive)break;
        }
        previewKeepAlive=false;::close(client);
    };
    for(unsigned i=0;i<8;++i)std::thread([&]{
        for(;;){int client;{
            std::unique_lock<std::mutex> lock(guard);ready.wait(lock,[&]{return !queue.empty();});
            client=queue.front();queue.pop_front();
        }try{handle(client);}catch(...){previewKeepAlive=false;::close(client);}}
    }).detach();
    for(;;){
        const int client=::accept(server,nullptr,nullptr);if(client<0)continue;
        std::lock_guard<std::mutex> lock(guard);
        if(queue.size()>=32){::close(client);continue;}
        queue.push_back(client);ready.notify_one();
    }
}
#endif
#include "web_native_db.hpp"
#include "web_native_app.hpp"
#if !defined(NOQERI_WEB_BUNDLED)
#include "web_native_bundle.hpp"
#endif
} // namespace
#if defined(NOQERI_WEB_ENGINE_OBJECT) && !defined(_WIN32)
int noqeriWebBundledMain(int argc,char** argv,const char* embeddedSource,const char* embeddedUi) {
    try {
        const std::string source=embeddedSource,ui=embeddedUi;
        if(argc>3)throw std::runtime_error("usage: app [port] [state-file]");
        int port=8080;
        if(argc>=2){
            const std::string digits=argv[1];
            if(digits.empty()||!std::all_of(digits.begin(),digits.end(),[](char c){return c>='0'&&c<='9';}))
                throw std::runtime_error("invalid port");
            port=std::stoi(digits);
        }
        serveApp(fs::current_path(),port,argc==3?fs::path(argv[2]):fs::path("noqeri-data/app-state.nqkv"),argv[0],&source,&ui);
        return 0;
    }catch(const std::exception& e){std::cerr<<"Noqeri app: "<<e.what()<<'\n';return 1;}
}
#endif
#if !defined(NOQERI_WEB_BUNDLED)
int main(int argc,char** argv) {
    try {
        auto configuredPort=[](int fallback) {
            const char* value=std::getenv("PORT");
            if(!value||!*value) return fallback;
            const std::string supplied=value;
            if(supplied.empty()||!std::all_of(supplied.begin(),supplied.end(),
                [](char c){return c>='0'&&c<='9';}))
                throw std::runtime_error("PORT must be a numeric HTTP port");
            const int port=std::stoi(supplied);
            if(port<1024||port>65535) throw std::runtime_error("PORT must be 1024..65535");
            return port;
        };
        if (argc==2 && std::string(argv[1])=="drivers") {
            const char* noesql=std::getenv("NOESQL_BIN");
            const char* provider=std::getenv("NOESQL_NATIVE_PROVIDER");
            std::cout<<"noesql: "<<(provider&&*provider?"session-v2 provider configured":
                (noesql&&*noesql?"native CLI configured":"requires NOESQL_NATIVE_PROVIDER or NOESQL_BIN"))
                <<" (NoeSQL owns the engine)\n";
#ifdef NOQERI_WEB_SQLITE
            std::cout<<"sqlite: compiled\n";
#else
            std::cout<<"sqlite: not compiled\n";
#endif
#ifdef NOQERI_WEB_POSTGRES
            std::cout<<"postgresql: compiled (requires live connection)\n";
#else
            std::cout<<"postgresql: not compiled\n";
#endif
#ifdef NOQERI_WEB_DUCKDB
            std::cout<<"duckdb: compiled\n";
#else
            std::cout<<"duckdb: not compiled\n";
#endif
#ifdef NOQERI_WEB_MYSQL
            std::cout<<"mysql: compiled (requires live connection)\n";
#else
            std::cout<<"mysql: not compiled\n";
#endif
#ifdef NOQERI_WEB_POSTGRES
            std::cout<<"neon: compiled via PostgreSQL/libpq (TLS required)\n";
#else
            std::cout<<"neon: not compiled\n";
#endif
#ifdef NOQERI_WEB_CURL
            std::cout<<"supabase: compiled (server-side HTTPS)\n";
            std::cout<<"firebase: compiled (Realtime Database HTTPS)\n";
#else
            std::cout<<"supabase: not compiled (libcurl required)\n";
            std::cout<<"firebase: not compiled (libcurl required)\n";
#endif
            return 0;
        }
        if(argc>=4&&std::string(argv[1])=="compile") {
#if !defined(_WIN32)
            bool dev=false,timing=false,cache=true;
            for(int i=4;i<argc;++i){
                const std::string flag=argv[i];
                if(flag=="--dev")dev=true;
                else if(flag=="--release")dev=false;
                else if(flag=="--time-passes")timing=true;
                else if(flag=="--no-cache")cache=false;
                else throw std::runtime_error("unknown web compile option: "+flag);
            }
            compileApplication(argv[2],argv[3],argv[0],dev,timing,cache);return 0;
#else
            throw std::runtime_error("native app compiler requires a POSIX host");
#endif
        }
        if (argc>=2 && (std::string(argv[1])=="serve-app" || std::string(argv[1])=="run" ||
                        std::string(argv[1])=="app" || std::string(argv[1])=="backend") &&
            (argc==3||argc==4||argc==5)) {
#if !defined(_WIN32)
            int port=configuredPort(8080);
            if (argc>=4) {
                const std::string supplied=argv[3];
                if (supplied.empty()||!std::all_of(supplied.begin(),supplied.end(),
                    [](char c){return c>='0'&&c<='9';})) throw std::runtime_error("invalid HTTP port");
                port=std::stoi(supplied);
            }
            serveApp(argv[2],port,argc==5?fs::path(argv[4]):fs::path("noqeri-data/state.nqkv"),argv[0]);
            return 0;
#else
            throw std::runtime_error("native app server requires POSIX sockets");
#endif
        }
        if (argc>=2 && std::string(argv[1])=="build-client" && argc==4) {
            buildClient(argv[2],argv[3],argv[0]); return 0;
        }
        if (argc>=2 && (std::string(argv[1])=="build"||std::string(argv[1])=="build-app"||
                        std::string(argv[1])=="frontend") && argc==4) {
            build(argv[2],argv[3],argv[0],std::string(argv[1])=="build-app"); return 0;
        }
        if (argc>=2 && std::string(argv[1])=="serve" && (argc==3||argc==4)) {
#if !defined(_WIN32)
            int port=configuredPort(8080);
            if (argc==4) { const std::string supplied=argv[3];
                if (supplied.empty()||!std::all_of(supplied.begin(),supplied.end(),[](char c){return c>='0'&&c<='9';}))
                    throw std::runtime_error("invalid HTTP port");
                port=std::stoi(supplied);
            }
            serve(argv[2],port);
            return 0;
#else
            throw std::runtime_error("native HTTP serve is currently supported on POSIX platforms only");
#endif
        }
        std::cerr<<"Usage: noqeri-web build <project-dir> <output-dir>\n"
                 <<"       noqeri-web frontend <project-dir> <output-dir> (short static frontend build)\n"
                 <<"       noqeri-web build-app <project-dir|file.noqeri> <output-dir> (application frontend bundle)\n"
                 <<"       noqeri-web build-client <project-dir> <output-dir>  (native browser ESM, no Node)\n"
                 <<"       noqeri-web serve <output-dir> [port]  (native static server, POSIX)\n"
                 <<"       noqeri-web serve-app <source-dir|file.noqeri> [port] [state-file]  (server actions, POSIX)\n"
                 <<"       noqeri-web app <file.noqeri> [port] [state-file]  (short full-stack app command)\n"
                 <<"       noqeri-web backend <file.noqeri> [port] [state-file]  (short backend command)\n"
                 <<"       noqeri-web run <file.noqeri> [port] [state-file]  (standalone one-file app, POSIX)\n"
                 <<"       noqeri-web drivers      show available external DB provider status\n"
                 <<"       noqeri-web compile <source-dir> <native-executable> [--dev|--release] [--time-passes] [--no-cache] (POSIX)\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr<<"noqeri-web: "<<e.what()<<"\n";
        return 1;
    }
}

#endif // NOQERI_WEB_BUNDLED
