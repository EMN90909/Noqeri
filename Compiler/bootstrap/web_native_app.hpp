// SPDX-License-Identifier: MIT OR Apache-2.0
// Native server-driven Noqeri interactions. Included only by web_native.cpp.
// No JS runtime. Every mutation is an explicitly declared, bounded server action.
// Binds loopback by default. Set NOQERI_WEB_HOST=0.0.0.0 behind a VPS/cloud
// ingress; the default remains safe for local development.
#pragma once
#if !defined(_WIN32)

struct AppSession {
    std::map<std::string,std::string> values;
    std::string csrf;
    std::string principal;
    std::chrono::steady_clock::time_point seen;
};
struct AppStore {
    Project project;
    fs::path stateFile;
    std::map<std::string,std::string> persisted;
    std::unordered_map<std::string,AppSession> sessions;
    // Process-local sessions only. Oldest at front; stateGuard owns both indexes.
    std::list<std::string> sessionRecency;
    std::unordered_map<std::string,std::list<std::string>::iterator> sessionPositions;
    std::string styles;
};
inline volatile sig_atomic_t nqWebStop = 0;
inline thread_local bool nqCurrentKeepAlive = false;
inline void nqWebSignal(int) { nqWebStop = 1; }
class NqWebWorkerPool {
public:
    explicit NqWebWorkerPool(std::size_t count) { if(count==0)count=1; for(std::size_t i=0;i<count;++i)workers_.emplace_back([this]{for(;;){std::function<void()> task;{std::unique_lock<std::mutex> lock(mutex_);cv_.wait(lock,[this]{return stopping_||!tasks_.empty();});if(tasks_.empty()&&stopping_)return;task=std::move(tasks_.front());tasks_.pop_front();}task();}}); }
    ~NqWebWorkerPool(){shutdown();}
    bool submit(std::function<void()> task){if(!task)return false;std::lock_guard<std::mutex> lock(mutex_);if(stopping_||tasks_.size()>=4096)return false;tasks_.push_back(std::move(task));cv_.notify_one();return true;}
    void shutdown(){ {std::lock_guard<std::mutex> lock(mutex_);if(stopping_)return;stopping_=true;}cv_.notify_all();for(auto& worker:workers_)if(worker.joinable())worker.join(); }
private:
    std::mutex mutex_;std::condition_variable cv_;std::deque<std::function<void()>> tasks_;std::vector<std::thread> workers_;bool stopping_=false;
};
std::string randomToken() {
    std::array<unsigned char,24> bytes{};
#if defined(__linux__) && !defined(__ANDROID__)
    std::size_t off=0;
    while (off<bytes.size()) {
        const ssize_t got=::getrandom(bytes.data()+off,bytes.size()-off,0);
        if (got>0) off+=static_cast<std::size_t>(got);
        else if (got<0 && errno==EINTR) continue;
        else break;
    }
    if (off!=bytes.size()) {
        std::ifstream source("/dev/urandom",std::ios::binary);
        if (!source.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))
            throw std::runtime_error("secure system randomness unavailable");
    }
#else
    std::ifstream source("/dev/urandom",std::ios::binary);
    if (!source.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))
        throw std::runtime_error("secure system randomness unavailable");
#endif
    static const char digits[]="0123456789abcdef";
    std::string result;
    result.reserve(48);
    for (const auto b:bytes) { result+=digits[b>>4]; result+=digits[b&15]; }
    return result;
}
std::string hexEncode(const std::string& data) {
    static const char hex[]="0123456789abcdef";
    std::string result;
    for (unsigned char c:data) { result+=hex[c>>4];result+=hex[c&15]; }
    return result;
}
std::string hexDecode(const std::string& data) {
    if (data.size()%2 || data.size()>2048) throw std::runtime_error("corrupt native data length");
    std::string value;
    for (std::size_t i=0;i<data.size();i+=2) {
        const auto n=[](char c)->int {
            if (c>='0'&&c<='9') return c-'0';
            if (c>='a'&&c<='f') return c-'a'+10;
            throw std::runtime_error("corrupt native data hex");
        };
        value+=static_cast<char>((n(data[i])<<4)|n(data[i+1]));
    }
    return value;
}
std::string escapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\b') out += "\\b";
        else if (c == '\f') out += "\\f";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 32) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}
inline void drainAndClose(int fd) {
    ::shutdown(fd, SHUT_WR);
    timeval tv{};
    tv.tv_sec = 0;
    tv.tv_usec = 50000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    char buf[2048];
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
    std::size_t totalBytes = 0;
    constexpr std::size_t maxDrainBytes = 64 * 1024;
    while (totalBytes < maxDrainBytes && std::chrono::steady_clock::now() < deadline) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        totalBytes += static_cast<std::size_t>(n);
    }
    ::close(fd);
}
std::string renderJsonValue(const JsonValue& jv,
                            const std::map<std::string, std::string>& params,
                            const std::map<std::string, std::string>& globals,
                            const std::map<std::string, JsonValue>* typedParams = nullptr) {
    switch (jv.type) {
        case JsonType::String:
            return "\"" + escapeJson(jv.text) + "\"";
        case JsonType::Number:
        case JsonType::Boolean:
            return jv.text;
        case JsonType::Null:
            return "null";
        case JsonType::Variable: {
            if (typedParams) {
                auto tit = typedParams->find(jv.text);
                if (tit != typedParams->end()) {
                    return renderJsonValue(tit->second, params, globals, nullptr);
                }
            }
            auto it = params.find(jv.text);
            if (it != params.end()) {
                return "\"" + escapeJson(it->second) + "\"";
            }
            auto git = globals.find(jv.text);
            if (git != globals.end()) {
                return "\"" + escapeJson(git->second) + "\"";
            }
            return "\"\"";
        }
        case JsonType::Array: {
            std::string out = "[";
            for (size_t i = 0; i < jv.arrayItems.size(); ++i) {
                if (i > 0) out += ",";
                out += renderJsonValue(jv.arrayItems[i], params, globals, typedParams);
            }
            out += "]";
            return out;
        }
        case JsonType::Object: {
            std::string out = "{";
            for (size_t i = 0; i < jv.objectItems.size(); ++i) {
                if (i > 0) out += ",";
                out += "\"" + escapeJson(jv.objectItems[i].first) + "\":" +
                       renderJsonValue(jv.objectItems[i].second, params, globals, typedParams);
            }
            out += "}";
            return out;
        }
    }
    return "null";
}

struct JsonValidator {
    const std::string& src;
    std::size_t pos = 0;
    int depth = 0;
    static constexpr int maxDepth = 64;

    struct DepthGuard {
        int& d;
        explicit DepthGuard(int& depthRef) : d(depthRef) { ++d; }
        ~DepthGuard() { --d; }
    };

    void skipWs() {
        while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n')) {
            ++pos;
        }
    }

    bool parseHex4(uint32_t& cp) {
        if (pos + 4 > src.size()) return false;
        cp = 0;
        for (int k = 0; k < 4; ++k) {
            char ch = src[pos++];
            cp <<= 4;
            if (ch >= '0' && ch <= '9') cp |= static_cast<uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') cp |= static_cast<uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') cp |= static_cast<uint32_t>(ch - 'A' + 10);
            else return false;
        }
        return true;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out += static_cast<char>(cp);
        } else if (cp <= 0x7FF) {
            out += static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
            out += static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | ((cp >> 18) & 0x07));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool parseString(std::string* outStr = nullptr) {
        if (pos >= src.size() || src[pos] != '"') return false;
        ++pos;
        if (outStr) outStr->clear();
        while (pos < src.size()) {
            char c = src[pos++];
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= src.size()) return false;
                char esc = src[pos++];
                if (esc == '"' || esc == '\\' || esc == '/') {
                    if (outStr) *outStr += esc;
                } else if (esc == 'b') { if (outStr) *outStr += '\b'; }
                else if (esc == 'f') { if (outStr) *outStr += '\f'; }
                else if (esc == 'n') { if (outStr) *outStr += '\n'; }
                else if (esc == 'r') { if (outStr) *outStr += '\r'; }
                else if (esc == 't') { if (outStr) *outStr += '\t'; }
                else if (esc == 'u') {
                    uint32_t cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos + 2 > src.size() || src[pos] != '\\' || src[pos + 1] != 'u') {
                            return false;
                        }
                        pos += 2;
                        uint32_t low = 0;
                        if (!parseHex4(low) || low < 0xDC00 || low > 0xDFFF) {
                            return false;
                        }
                        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return false;
                    }
                    if (outStr) appendUtf8(*outStr, cp);
                } else {
                    return false;
                }
            } else {
                if (outStr) *outStr += c;
            }
        }
        return false;
    }

    bool parseNumber(std::string* outNum = nullptr) {
        std::size_t start = pos;
        if (pos < src.size() && src[pos] == '-') ++pos;
        if (pos >= src.size()) return false;
        if (src[pos] == '0') {
            ++pos;
        } else if (src[pos] >= '1' && src[pos] <= '9') {
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        } else return false;

        if (pos < src.size() && src[pos] == '.') {
            ++pos;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') return false;
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        }

        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
            ++pos;
            if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') return false;
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        }
        if (outNum) *outNum = src.substr(start, pos - start);
        return true;
    }

    bool parseValue(JsonValue* outVal = nullptr) {
        skipWs();
        if (pos >= src.size()) return false;
        char c = src[pos];
        if (c == '"') {
            std::string s;
            if (!parseString(outVal ? &s : nullptr)) return false;
            if (outVal) {
                outVal->type = JsonType::String;
                outVal->text = std::move(s);
            }
            return true;
        } else if (c == '{') {
            return parseObject(nullptr, nullptr, outVal);
        } else if (c == '[') {
            return parseArray(outVal);
        } else if (c == 't') {
            if (src.compare(pos, 4, "true") != 0) return false;
            pos += 4;
            if (outVal) {
                outVal->type = JsonType::Boolean;
                outVal->text = "true";
            }
            return true;
        } else if (c == 'f') {
            if (src.compare(pos, 5, "false") != 0) return false;
            pos += 5;
            if (outVal) {
                outVal->type = JsonType::Boolean;
                outVal->text = "false";
            }
            return true;
        } else if (c == 'n') {
            if (src.compare(pos, 4, "null") != 0) return false;
            pos += 4;
            if (outVal) {
                outVal->type = JsonType::Null;
                outVal->text = "null";
            }
            return true;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            std::string num;
            if (!parseNumber(outVal ? &num : nullptr)) return false;
            if (outVal) {
                outVal->type = JsonType::Number;
                outVal->text = std::move(num);
            }
            return true;
        }
        return false;
    }

    bool parseArray(JsonValue* outArr = nullptr) {
        DepthGuard guard(depth);
        if (depth > maxDepth) return false;
        if (pos >= src.size() || src[pos] != '[') return false;
        ++pos;
        if (outArr) {
            outArr->type = JsonType::Array;
            outArr->arrayItems.clear();
        }
        skipWs();
        if (pos < src.size() && src[pos] == ']') {
            ++pos;
            return true;
        }
        while (pos < src.size()) {
            JsonValue item;
            if (!parseValue(outArr ? &item : nullptr)) return false;
            if (outArr) outArr->arrayItems.push_back(std::move(item));
            skipWs();
            if (pos >= src.size()) return false;
            if (src[pos] == ',') {
                ++pos;
                skipWs();
                continue;
            }
            if (src[pos] == ']') {
                ++pos;
                return true;
            }
            return false;
        }
        return false;
    }

    bool parseObject(std::map<std::string, std::string>* topOut,
                     std::map<std::string, JsonValue>* typedOut = nullptr,
                     JsonValue* outObj = nullptr) {
        DepthGuard guard(depth);
        if (depth > maxDepth) return false;
        if (pos >= src.size() || src[pos] != '{') return false;
        ++pos;
        if (outObj) {
            outObj->type = JsonType::Object;
            outObj->objectItems.clear();
        }
        skipWs();
        if (pos < src.size() && src[pos] == '}') {
            ++pos;
            return true;
        }
        while (pos < src.size()) {
            skipWs();
            std::string key;
            if (!parseString(&key)) return false;
            skipWs();
            if (pos >= src.size() || src[pos] != ':') return false;
            ++pos;
            skipWs();
            JsonValue val;
            const bool needVal = (topOut != nullptr || typedOut != nullptr || outObj != nullptr);
            if (!parseValue(needVal ? &val : nullptr)) return false;
            if (topOut) {
                const std::string flat = (val.type == JsonType::String || val.type == JsonType::Number ||
                                          val.type == JsonType::Boolean || val.type == JsonType::Null)
                                             ? val.text
                                             : renderJsonValue(val, {}, {});
                (*topOut)[key] = flat;
                (*topOut)["body." + key] = flat;
                (*topOut)["params." + key] = flat;
            }
            if (typedOut) {
                (*typedOut)[key] = val;
                (*typedOut)["body." + key] = val;
                (*typedOut)["params." + key] = val;
            }
            if (outObj) {
                outObj->objectItems.emplace_back(std::move(key), std::move(val));
            }
            skipWs();
            if (pos >= src.size()) return false;
            if (src[pos] == ',') {
                ++pos;
                skipWs();
                continue;
            }
            if (src[pos] == '}') {
                ++pos;
                return true;
            }
            return false;
        }
        return false;
    }
};

inline bool parseJsonBody(const std::string& body,
                          std::map<std::string, std::string>& out,
                          std::map<std::string, JsonValue>* typedOut = nullptr) {
    if (body.empty() || body.size() > 1048576) return false;
    JsonValidator v{body};
    v.skipWs();
    if (!v.parseObject(&out, typedOut)) return false;
    v.skipWs();
    return v.pos == body.size();
}

inline std::string renderJsonRouteNode(const Node& jsonNode,
                                       const std::map<std::string, std::string>& params,
                                       const std::map<std::string, std::string>& globals,
                                       const std::map<std::string, JsonValue>* typedParams = nullptr) {
    if (jsonNode.jsonVal.type == JsonType::Object) {
        return renderJsonValue(jsonNode.jsonVal, params, globals, typedParams);
    }
    std::string jsonContent = "{";
    bool first = true;
    for (const auto& attr : jsonNode.attrs) {
        if (!first) jsonContent += ",";
        first = false;
        const auto val = evaluate(attr.second, params, globals);
        jsonContent += "\"" + attr.first + "\":\"" + escapeJson(val) + "\"";
    }
    jsonContent += "}";
    return jsonContent;
}
void loadPersisted(AppStore& store) {
    for (const auto& name:store.project.persistentState)
        store.persisted[name]=store.project.globals.at(name);
    std::error_code ec;
    if (!fs::exists(store.stateFile,ec)) return;
    if (fs::is_symlink(store.stateFile,ec))
        throw std::runtime_error("refusing symlinked native data store");
    const auto data=readText(store.stateFile);
    std::istringstream in(data);std::string line;
    if (!std::getline(in,line) || line!="NQKV1")
        throw std::runtime_error("unsupported native data format");
    std::set<std::string> seen;
    while(std::getline(in,line)) {
        if (line.empty()) continue;
        const auto colon=line.find(':');
        if (colon==std::string::npos) throw std::runtime_error("corrupt native data record");
        const auto name=line.substr(0,colon);
        if (!store.project.persistentState.count(name) || !seen.insert(name).second)
            throw std::runtime_error("unrecognized or duplicate native data field");
        const auto value=hexDecode(line.substr(colon+1));
        if (value.size()>512) throw std::runtime_error("native data value too large");
        store.persisted[name]=value;
    }
}
void savePersisted(const AppStore& store,const std::map<std::string,std::string>& values) {
    if (store.project.persistentState.empty()) return;
    std::string data="NQKV1\n";
    for(const auto& [name,value]:values) {
        if (value.size()>512) throw std::runtime_error("native data value too large");
        data+=name+":"+hexEncode(value)+"\n";
    }
    if (data.size()>65536) throw std::runtime_error("native data store too large");
    const auto parent=store.stateFile.parent_path();
    if (!parent.empty()) fs::create_directories(parent);
    const auto temporary=fs::path(store.stateFile.string()+"."+randomToken()+".tmp");
    try {
        // Create mode-0600 data files with exclusive creation. A normal
        // ofstream creates world-readable files under permissive umasks.
        const int fd=::open(temporary.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
        if(fd<0)throw std::runtime_error("cannot securely create native state file");
        std::size_t offset=0;
        bool complete=true;
        while(offset<data.size()) {
            const auto written=::write(fd,data.data()+offset,data.size()-offset);
            if(written<=0) {complete=false;break;}
            offset+=static_cast<std::size_t>(written);
        }
        if(::fsync(fd)!=0)complete=false;
        if(::close(fd)!=0)complete=false;
        if(!complete)throw std::runtime_error("native data write or fsync failed");
        fs::rename(temporary,store.stateFile);
        // Sync the directory entry as well, so a successful response survives
        // an ordinary crash/power-loss boundary on supported local filesystems.
        const auto directory=parent.empty()?fs::path("."):parent;
        const int dir=::open(directory.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
        if(dir<0)throw std::runtime_error("cannot open native data directory");
        const bool synced=::fsync(dir)==0;
        ::close(dir);
        if(!synced)throw std::runtime_error("cannot sync native data directory");
    }catch(...) { std::error_code ec;fs::remove(temporary,ec);throw; }
}
// Validate and collect actions before accepting requests; never accept action names
// from clients unless declared on the exact requested route.
void validateActions(const std::vector<Node>& nodes,const Project& p,
                     std::map<std::string,const Node*>& actions,bool nestedForm=false) {
    for (const auto& n:nodes) {
        const bool form=n.tag=="form";
        if (form && nestedForm) throw std::runtime_error("nested forms are unsupported");
        if (!n.actionId.empty()) {
            // These are browser-only events; never expose them as server POST
            // actions or accidentally reuse client-event mutation semantics.
            if(n.eventName!="click"&&n.eventName!="submit")
                throw std::runtime_error("input/change events require build-client");
            std::size_t databaseCalls=0;
            for(const auto& mutation:n.mutations)if(mutation.op=="db")++databaseCalls;
            std::size_t mutatingCalls=0;
            for(const auto& mutation:n.mutations)if(mutation.op!="validate"&&mutation.op!="validate_email"&&
               mutation.op!="validate_number")++mutatingCalls;
            if(databaseCalls>0&&mutatingCalls!=1)
                throw std::runtime_error("database actions require one independently committed statement");
            if (!actions.emplace(n.actionId,&n).second)
                throw std::runtime_error("duplicate native action ID");
            for(const auto& mutation:n.mutations) {
                if(mutation.op=="validate"||mutation.op=="validate_email"||
                   mutation.op=="validate_number") {
                    if(n.eventName!="submit")throw std::runtime_error("field validation requires on.submit");
                    continue;
                }
                if(mutation.op=="db") {
                    if(!p.databaseConfigured)throw std::runtime_error("db.execute requires database declaration");
                    if(mutation.query.empty())throw std::runtime_error("empty native DB action");
                    for(const auto& param:mutation.dbParams) {
                        if(!validName(param.name))throw std::runtime_error("invalid database bind name");
                        if(param.value.atoms.size()==1&&param.value.atoms[0].variable&&
                           param.value.atoms[0].value.rfind("form.",0)==0&&n.eventName!="submit")
                            throw std::runtime_error("form values require on.submit");
                    }
                    continue;
                }
                if (!p.mutableState.count(mutation.target) &&
                    !p.persistentState.count(mutation.target))
                    throw std::runtime_error("action can only mutate let/persist variables: "+mutation.target);
                if (mutation.op=="field"&&n.eventName!="submit")
                    throw std::runtime_error("form fields require on.submit");
                if (mutation.op=="add" && mutation.value.atoms.size()!=2)
                    throw std::runtime_error("invalid numeric action");
            }
        }
        if (form && n.eventName=="submit") {
            for(const auto& [name,_]:n.attrs)
                if (name=="action"||name=="method") throw std::runtime_error("Noqeri owns native form action/method");
        }
        if (n.eventName=="click")
            for(const auto& [name,_]:n.attrs)
                if (name=="type"||name=="formaction"||name=="formmethod")
                    throw std::runtime_error("native click button type/action is framework-managed");
        if (!n.children.empty()) validateActions(n.children,p,actions,nestedForm||form);
    }
}
std::string hiddenAction(const Node& n,const std::string& csrf) {
    return "<input type=\"hidden\" name=\"_nq_action\" value=\""+escaped(n.actionId)+"\">"
           "<input type=\"hidden\" name=\"_nq_csrf\" value=\""+escaped(csrf)+"\">";
}
struct AppRenderContext {
    std::string path,csrf;
    const std::map<std::string,std::string>* globals=nullptr;
};
std::string renderApp(const std::vector<Node>& nodes,const Project& p,
                      const AppRenderContext& ctx,
                      const std::map<std::string,std::string>& locals={},int depth=0,bool inForm=false,
                      const std::vector<Node>* slotNodes=nullptr,const ComponentSlot* componentSlot=nullptr) {
    if (depth>32) throw std::runtime_error("component recursion limit");
    const auto& globals=ctx.globals?*ctx.globals:p.globals;
    std::string result;
    result.reserve(256);
    for(const auto& n:nodes) {
        if(n.kind=="slot") {
            if(componentSlot) {
                result+=renderApp(componentSlot->nodes,p,ctx,componentSlot->locals,depth+1,inForm,slotNodes,componentSlot->parent);
                continue;
            }
            if(!slotNodes)throw std::runtime_error("slot outside component or layout");
            result+=renderApp(*slotNodes,p,ctx,locals,depth+1,inForm,nullptr);continue;
        }
        if (n.kind=="text") {
            result+=escaped(evaluate(n.text,locals,globals)); continue;
        }
        if (n.kind=="component") {
            std::string name=n.tag;
            const auto dot=name.find('.');
            if (dot!=std::string::npos) {
                if (name.substr(0,dot)!=p.uiAlias) throw std::runtime_error("undeclared UI namespace");
                name=name.substr(dot+1);
            }
            const auto it=p.components.find(name);
            if (it==p.components.end()||it->second.params.size()!=n.args.size())
                throw std::runtime_error("invalid component call: "+name);
            std::map<std::string,std::string> args;
            for(std::size_t i=0;i<n.args.size();++i)
                args[it->second.params[i]]=evaluate(n.args[i],locals,globals);
            validateComponentSlot(it->second,n);
            const ComponentSlot frame{n.children,locals,componentSlot};
            result+=renderApp(it->second.children,p,ctx,args,depth+1,inForm,slotNodes,&frame);
            continue;
        }
        if (!allowedTag(n.tag)) throw std::runtime_error("unsafe native element");
        if (n.tag=="form"&&inForm) throw std::runtime_error("nested forms");
        if (!n.actionId.empty() && inForm)
            throw std::runtime_error("native action cannot be nested inside another form");
        if (n.eventName=="click") {
            result+="<form method=\"post\" action=\""+escaped(ctx.path)+"\""+
                    (std::getenv("NOQERI_WEB_REACTIVE")&&
                     std::string(std::getenv("NOQERI_WEB_REACTIVE"))=="1"?
                     " data-nq-reactive=\"1\"":"")+">"+
                    hiddenAction(n,ctx.csrf);
        }
        result+="<"+n.tag;
        bool blankTarget=false,hasRel=false;
        for(const auto& [name,expr]:n.attrs) {
            const auto attr=safeAttr(name);
            const auto value=evaluate(expr,locals,globals);
            if ((attr=="href"||attr=="src"||attr=="action")&&!safeUrl(value))
                throw std::runtime_error("unsafe native URL attribute");
            if (attr=="method"&&value!="get") throw std::runtime_error("native forms only permit framework-owned POST");
            if (attr=="target") {
                if(value!="_self"&&value!="_blank") throw std::runtime_error("unsafe target");
                blankTarget=value=="_blank";
            }
            if(attr=="rel")hasRel=true;
            if(attr=="name"&&value.rfind("_nq_",0)==0)
                throw std::runtime_error("reserved native form field");
            if(attr=="disabled"||attr=="checked"||attr=="required") {
                if(value!="false"&&value!="0"&&!value.empty())result+=" "+attr;
            }else result+=" "+attr+"=\""+escaped(value)+"\"";
        }
        if(blankTarget&&!hasRel)result+=" rel=\"noopener noreferrer\"";
        if(n.eventName=="submit") result+=" method=\"post\" action=\""+escaped(ctx.path)+"\""+
            (std::getenv("NOQERI_WEB_REACTIVE")&&
             std::string(std::getenv("NOQERI_WEB_REACTIVE"))=="1"?
             " data-nq-reactive=\"1\"":"");
        if(n.eventName=="click") result+=" type=\"submit\"";
        result+=">";
        if(n.eventName=="submit")result+=hiddenAction(n,ctx.csrf);
        if(n.tag=="input"||n.tag=="img"||n.tag=="br"||n.tag=="hr") {
            if(!n.children.empty())throw std::runtime_error("void element has children");
        }else{
            result+=renderApp(n.children,p,ctx,locals,depth+1,inForm||n.tag=="form",slotNodes,componentSlot);
            result+="</"+n.tag+">";
        }
        if(n.eventName=="click")result+="</form>";
    }
    return result;
}
bool parseDecimal(const std::string& s,std::int64_t& value) {
    if(s.empty()||s.size()>18)return false;
    for(char c:s)if(c<'0'||c>'9')return false;
    try{value=std::stoll(s);return true;}catch(...){return false;}
}
std::string applyMutation(const Mutation& mutation,const std::map<std::string,std::string>& values,
                          const std::map<std::string,std::string>& fields) {
    if(mutation.op=="field") {
        const auto item=fields.find(mutation.field);
        if(item==fields.end())throw std::runtime_error("missing form field "+mutation.field);
        if(item->second.size()>256)throw std::runtime_error("form field too long");
        return item->second;
    }
    if(mutation.op=="add") {
        const auto old=values.find(mutation.target);
        if(old==values.end())throw std::runtime_error("undeclared state");
        std::int64_t current=0,delta=0;
        if(!parseDecimal(old->second,current)||!parseDecimal(mutation.value.atoms[1].value,delta) ||
           delta>1000000 || current>std::numeric_limits<std::int64_t>::max()-delta)
            throw std::runtime_error("unsafe integer increment");
        return std::to_string(current+delta);
    }
    return evaluate(mutation.value,{},values);
}
std::string urlDecode(const std::string& raw) {
    std::string result;
    for(std::size_t i=0;i<raw.size();++i) {
        if(raw[i]=='+') result+=' ';
        else if(raw[i]=='%') {
            if(i+2>=raw.size())throw std::runtime_error("incomplete form encoding");
            const auto decode=[](char c)->int {
                if(c>='0'&&c<='9')return c-'0';
                if(c>='A'&&c<='F')return c-'A'+10;
                if(c>='a'&&c<='f')return c-'a'+10;
                throw std::runtime_error("invalid URL encoding");
            };
            const unsigned char value=static_cast<unsigned char>((decode(raw[i+1])<<4)|decode(raw[i+2]));
            if(value==0||value==13||value==10) throw std::runtime_error("control character in form field");
            result+=static_cast<char>(value);i+=2;
        }else if(raw[i]=='\0'||raw[i]=='\r'||raw[i]=='\n')throw std::runtime_error("control character in form");
        else result+=raw[i];
    }
    return result;
}
std::map<std::string,std::string> parseFormBody(const std::string& data) {
    if(data.size()>4096) throw std::runtime_error("form body too large");
    std::map<std::string,std::string> result;
    std::istringstream in(data);std::string pair;
    while(std::getline(in,pair,'&')) {
        const auto eq=pair.find('=');
        if(eq==std::string::npos)throw std::runtime_error("invalid form field");
        auto name=urlDecode(pair.substr(0,eq));
        if(!validName(name)||name.size()>64)throw std::runtime_error("invalid form field name");
        auto value=urlDecode(pair.substr(eq+1));
        if(value.size()>512||!result.emplace(std::move(name),std::move(value)).second)
            throw std::runtime_error("duplicate or oversized form field");
        if(result.size()>32)throw std::runtime_error("too many form fields");
    }
    return result;
}
std::string lower(std::string text) {
    std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return std::tolower(c);});
    return text;
}
struct RequestTooLarge : std::runtime_error {
    RequestTooLarge():std::runtime_error("request body exceeds limit"){}
};
struct AppRequest {
    std::string method,path,host,origin,body,cookie,type,authorization;
    bool hasOrigin=false;
    bool keepAlive=false;
};
bool tryParseAppRequest(std::string& received,AppRequest& req) {
    const auto at=received.find("\r\n\r\n");
    if(at==std::string::npos) {
        if(received.size()>8192)throw std::runtime_error("HTTP headers too large");
        return false;
    }
    if(at>8192)throw std::runtime_error("HTTP headers too large");
    // Require CRLF framing, rejecting ambiguous bare-LF and lone-CR headers
    // that an upstream reverse proxy might interpret differently.
    for(std::size_t i=0;i<at+4;++i) {
        if(received[i]=='\r'&&(i+1>=at+4||received[i+1]!='\n'))
            throw std::runtime_error("invalid HTTP header line ending");
        if(received[i]=='\n'&&(i==0||received[i-1]!='\r'))
            throw std::runtime_error("invalid HTTP header line ending");
    }
    std::istringstream head(received.substr(0,at));
    std::string first;std::getline(head,first);
    if(!first.empty()&&first.back()=='\r')first.pop_back();
    req=AppRequest{};
    const auto sep1=first.find(' ');
    const auto sep2=sep1==std::string::npos?sep1:first.find(' ',sep1+1);
    if(sep1==std::string::npos||sep2==std::string::npos||first.find(' ',sep2+1)!=std::string::npos)
        throw std::runtime_error("invalid HTTP request line");
    req.method=first.substr(0,sep1);req.path=first.substr(sep1+1,sep2-sep1-1);
    const auto protocol=first.substr(sep2+1);
    if((protocol!="HTTP/1.0"&&protocol!="HTTP/1.1")||
       (req.method!="GET"&&req.method!="POST"&&req.method!="HEAD"&&
        req.method!="PUT"&&req.method!="DELETE"&&req.method!="PATCH"))
        throw std::runtime_error("invalid HTTP request line");
    if(req.path.empty()||req.path[0]!='/'||
       std::any_of(req.path.begin(),req.path.end(),[](unsigned char c){return c<=32||c>=127;})||
       req.path.find('%')!=std::string::npos||
       req.path.find("//")!=std::string::npos||req.path.find("..")!=std::string::npos||
       req.path.find('\\')!=std::string::npos)
        throw std::runtime_error("unsafe HTTP path");
    req.keepAlive=protocol=="HTTP/1.1";
    std::string line;std::size_t length=0;bool hasLength=false;
    unsigned singletonHeaders=0;
    std::size_t headerCount=0;
    while(std::getline(head,line)) {
        if(++headerCount>64)throw std::runtime_error("too many HTTP headers");
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty())continue;
        const auto split=line.find(':');
        if(split==std::string::npos)throw std::runtime_error("invalid HTTP header");
        auto name=lower(line.substr(0,split));
        if(name.empty()||!std::all_of(name.begin(),name.end(),[](unsigned char c){
            return std::isalnum(c)!=0||c=='-';
        }))throw std::runtime_error("invalid HTTP header name");
        std::string val=line.substr(split+1);
        if(std::any_of(val.begin(),val.end(),[](unsigned char c){
            return c==0||c==127||(c<32&&c!=9);
        }))throw std::runtime_error("control byte in HTTP header");
        const unsigned singletonBit=name=="host"?1u:name=="origin"?2u:name=="cookie"?4u:
            name=="content-type"?8u:name=="content-length"?16u:
            name=="transfer-encoding"?32u:name=="authorization"?64u:name=="connection"?128u:0u;
        if(singletonHeaders&singletonBit)
            throw std::runtime_error("duplicate HTTP routing or framing header");
        singletonHeaders|=singletonBit;
        const auto firstValue=val.find_first_not_of(" \t");
        if(firstValue==std::string::npos)val.clear();
        else { if(firstValue)val.erase(0,firstValue); val.erase(val.find_last_not_of(" \t")+1); }
        if(name=="transfer-encoding"||name=="expect")throw std::runtime_error("unsupported HTTP transfer mode");
        if(name=="content-length") {
            if(hasLength||val.empty()||val.size()>5||
               !std::all_of(val.begin(),val.end(),[](char c){return c>='0'&&c<='9';}))
                throw std::runtime_error("invalid content-length");
            hasLength=true;length=static_cast<std::size_t>(std::stoul(val));
            if(length>4096)throw RequestTooLarge{};
        }
        if(name=="content-type")req.type=lower(val);
        if(name=="cookie")req.cookie=val;
        if(name=="origin"){req.origin=val;req.hasOrigin=true;}
        if(name=="host"){
            if(val.empty()||std::any_of(val.begin(),val.end(),[](unsigned char c){return c<=32||c>=127||c==',';}))
                throw std::runtime_error("invalid HTTP Host header");
            req.host=val;
        }
        if(name=="authorization")req.authorization=val;
        if(name=="connection") {
            const auto connection=lower(val);
            if(connection=="close")req.keepAlive=false;
            else if(connection=="keep-alive")req.keepAlive=true;
            else throw std::runtime_error("unsupported Connection directive");
        }
    }
    if(protocol=="HTTP/1.1"&&req.host.empty())
        throw std::runtime_error("missing HTTP Host header");
    if((req.method=="GET"||req.method=="HEAD")&&length!=0)throw std::runtime_error("body not supported for HTTP read method");
    const bool isBodyMethod = (req.method=="POST"||req.method=="PUT"||req.method=="PATCH");
    if(isBodyMethod && length>0 &&
        (req.type!="application/x-www-form-urlencoded"&&
         req.type!="application/x-www-form-urlencoded; charset=utf-8"&&
         req.type!="application/x-www-form-urlencoded;charset=utf-8"&&
         req.type!="application/json"&&
         req.type!="application/json; charset=utf-8"&&
         req.type!="application/json;charset=utf-8"))
        throw std::runtime_error("unsupported request body encoding");
    if(req.method=="POST" && req.hasOrigin && req.origin.empty())
        throw std::runtime_error("empty Origin is not valid");
    if(req.method=="POST" && !req.hasOrigin) {
        static const bool strictOrigin=[]{
            const char* s=std::getenv("NOQERI_WEB_REQUIRE_ORIGIN");
            return s&&std::string(s)=="1";
        }();
        if(strictOrigin)
            throw std::runtime_error("POST requires Origin in strict mode");
    }
    if(!isBodyMethod&&length!=0)throw std::runtime_error("unexpected request body");
    const std::size_t bodyStart=at+4;
    if(received.size()-bodyStart<length)return false;
    req.body.assign(received,bodyStart,length);
    if(received.size()==bodyStart+length) {
        received.clear();
    } else {
        received.erase(0,bodyStart+length);
    }
    return true;
}
[[maybe_unused]] AppRequest receiveAppRequest(int fd,std::string& pending) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    timeval sendTimeout{};sendTimeout.tv_sec=4;
    ::setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&sendTimeout,sizeof(sendTimeout));
    std::string received=std::move(pending);
    char buffer[4096];
    AppRequest req;
    while(!tryParseAppRequest(received,req)) {
        const auto remaining=std::chrono::duration_cast<std::chrono::microseconds>(
            deadline-std::chrono::steady_clock::now()).count();
        if(remaining<=0)throw std::runtime_error("HTTP request deadline exceeded");
        timeval timeout{};
        timeout.tv_sec=static_cast<decltype(timeout.tv_sec)>(remaining/1000000);
        timeout.tv_usec=static_cast<decltype(timeout.tv_usec)>(remaining%1000000);
        if(::setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))!=0)
            throw std::runtime_error("cannot set request timeout");
        const auto n=::recv(fd,buffer,sizeof(buffer),0);
        if(n<=0)throw std::runtime_error("incomplete or timed-out HTTP request");
        received.append(buffer,static_cast<std::size_t>(n));
    }
    pending=std::move(received);
    return req;
}
std::string getSid(const std::string& cookie) {
    std::istringstream in(cookie);std::string part;
    bool seen=false;
    while(std::getline(in,part,';')) {
        while(!part.empty()&&part.front()==' ')part.erase(part.begin());
        if(part.rfind("_nq_sid=",0)!=0)continue;
        if(seen)return ""; // duplicated authentication cookie is ambiguous
        seen=true;
        const auto sid=part.substr(8);
        if(sid.size()!=48 ||
           !std::all_of(sid.begin(),sid.end(),[](char c){return std::isxdigit(static_cast<unsigned char>(c))!=0;}))
            return "";
        return sid;
    }
    return "";
}
#if defined(__linux__)
inline thread_local bool (*nqReactorSendParts)(int fd, const std::string& head, const std::string& body, void* ctx) = nullptr;
inline thread_local void* nqReactorSendCtx = nullptr;
#endif
void appReply(int fd,int status,const std::string& data,const std::string& cookie="",
              const std::string& redirect="",bool head=false,const std::string& mime="text/html; charset=utf-8",
              const std::string& extraHeader="",const char* cacheControl=nullptr) {
    struct ReplyConfig {
        bool reactive=false;
        bool hasBearer=false;
        bool secureCookie=false;
        bool accessLog=false;
        std::string secHeaders;
        ReplyConfig() {
            const char* r=std::getenv("NOQERI_WEB_REACTIVE");
            reactive=r&&std::string(r)=="1";
            hasBearer=std::getenv("NOQERI_WEB_BEARER_TOKEN")!=nullptr;
            const char* sec=std::getenv("NOQERI_WEB_SECURE_COOKIE");
            secureCookie=(sec&&std::string(sec)=="1")||(std::getenv("NOQERI_WEB_PUBLIC_ORIGIN")!=nullptr);
            const char* al=std::getenv("NOQERI_WEB_ACCESS_LOG");
            accessLog=al&&std::string(al)=="1";
            secHeaders="\r\nX-Content-Type-Options: nosniff\r\n"
                "X-Frame-Options: DENY\r\nCross-Origin-Resource-Policy: same-origin\r\n"
                "Cross-Origin-Opener-Policy: same-origin\r\n"
                "Permissions-Policy: geolocation=(), microphone=(), camera=(), payment=(), usb=()\r\n"
                "Referrer-Policy: same-origin\r\nContent-Security-Policy: default-src 'none'; style-src 'self'; img-src 'self' data:"
                +std::string(reactive?"; script-src 'self'; connect-src 'self'":"")
                +"; form-action 'self'; frame-ancestors 'none'; base-uri 'none'\r\n";
        }
    };
    static const ReplyConfig cfg;
    const char* reason=status==200?"OK":status==303?"See Other":status==400?"Bad Request":
        status==401?"Unauthorized":status==403?"Forbidden":status==404?"Not Found":status==405?"Method Not Allowed":
        status==413?"Payload Too Large":
        status==422?"Unprocessable Content":status==429?"Too Many Requests":status==503?"Service Unavailable":"Internal Server Error";
    std::string header;
    header.reserve(768);
    header+="HTTP/1.1 ";
    header+=std::to_string(status);
    header+=' ';
    header+=reason;
    header+="\r\nContent-Type: ";
    header+=mime;
    header+="\r\nContent-Length: ";
    header+=std::to_string(data.size());
    header+="\r\nCache-Control: ";
    header+=(cacheControl ? cacheControl :
             (mime.rfind("text/css",0)==0 || mime.rfind("text/javascript",0)==0 ?
              "private, max-age=300, must-revalidate" : "no-store"));
    header+="\r\nConnection: ";
    header+=(nqCurrentKeepAlive?"keep-alive":"close");
    header+=cfg.secHeaders;
    if(!extraHeader.empty()) {
        header+=extraHeader;
        header+="\r\n";
    }
    if(status==401 && extraHeader.find("WWW-Authenticate")==std::string::npos) {
        header+=cfg.hasBearer?
            "WWW-Authenticate: Bearer realm=\"Noqeri native preview\"\r\n":
            "WWW-Authenticate: Basic realm=\"Noqeri native preview\", charset=\"UTF-8\"\r\n";
    }
    if(!cookie.empty()) {
        header+="Set-Cookie: _nq_sid=";
        header+=cookie;
        header+="; Path=/; HttpOnly; SameSite=Strict";
        if(cfg.secureCookie) header+="; Secure";
        header+="\r\n";
    }
    if(!redirect.empty()) {
        header+="Location: ";
        header+=redirect;
        header+="\r\n";
    }
    header+="\r\n";
#if defined(__linux__)
    if(nqReactorSendParts && nqReactorSendParts(fd, header, head ? std::string{} : data, nqReactorSendCtx)) {
        // Queued or sent non-blockingly via epoll reactor
    } else
#endif
    if(head || data.empty()) sendAll(fd,header);
    else sendParts(fd,header,data);
    if(cfg.accessLog) {
        std::cerr<<"{\"service\":\"noqeri-web\",\"event\":\"http_response\",\"status\":"<<status<<"}\n";
    }
}
// Only called while stateGuard is held. SQLite-loaded sessions retain the
// original timestamp-based pruning path because their recency is shared.
void forgetLocalSession(AppStore& app,const std::string& sid) {
    const auto position=app.sessionPositions.find(sid);
    if(position!=app.sessionPositions.end()) {
        app.sessionRecency.erase(position->second);
        app.sessionPositions.erase(position);
    }
}
void touchLocalSession(AppStore& app,const std::string& sid) {
    const auto position=app.sessionPositions.find(sid);
    if(position!=app.sessionPositions.end()) {
        app.sessionRecency.splice(app.sessionRecency.end(),app.sessionRecency,position->second);
    } else {
        app.sessionRecency.push_back(sid);
        try {
            app.sessionPositions.emplace(sid,std::prev(app.sessionRecency.end()));
        } catch(...) {
            app.sessionRecency.pop_back();
            throw;
        }
    }
}
void sessionPrune(AppStore& app,std::chrono::seconds ttl,bool localSessions) {
    if(localSessions) {
        const auto now=std::chrono::steady_clock::now();
        // Recency is ordered by successful touches, so a live front means
        // all later entries are live. Eviction does not scan all 256 entries.
        while(!app.sessionRecency.empty()) {
            const auto& sid=app.sessionRecency.front();
            const auto session=app.sessions.find(sid);
            if(session!=app.sessions.end()&&app.sessions.size()<256&&now-session->second.seen<=ttl)break;
            if(session!=app.sessions.end())app.sessions.erase(session);
            app.sessionPositions.erase(sid);
            app.sessionRecency.pop_front();
        }
        return;
    }
    const auto now=std::chrono::steady_clock::now();
    for(auto i=app.sessions.begin();i!=app.sessions.end();) {
        if(now-i->second.seen>ttl)i=app.sessions.erase(i);
        else ++i;
    }
    while(app.sessions.size()>=256) {
        auto oldest=app.sessions.begin();
        for(auto it=app.sessions.begin();it!=app.sessions.end();++it)
            if(it->second.seen<oldest->second.seen)oldest=it;
        app.sessions.erase(oldest);
    }
}
std::map<std::string,std::string> currentValues(const AppStore& app,const AppSession& session) {
    auto result=app.project.globals;
    for(const auto& [k,v]:session.values)result[k]=v;
    for(const auto& [k,v]:app.persisted)result[k]=v;
    return result;
}

struct RouteSelection {
    const std::vector<Node>* nodes=nullptr;
    std::map<std::string,std::string> params;
};
std::vector<std::string> splitRoute(const std::string& path) {
    std::vector<std::string> result;
    if(path=="/")return result;
    std::stringstream ss(path.substr(1));std::string item;
    while(std::getline(ss,item,'/'))result.push_back(item);
    return result;
}
bool routePatternsOverlap(const std::string& one,const std::string& two) {
    const auto a=splitRoute(one),b=splitRoute(two);
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i) {
        if(a[i]==b[i]||a[i][0]==':'||b[i][0]==':')continue;
        return false;
    }
    return true;
}
bool matchPath(const std::string& pattern, const std::string& path, std::map<std::string, std::string>& params) {
    if (pattern == path) return true;
    if (!dynamicRoute(pattern)) return false;
    const auto patSegments = splitRoute(pattern);
    const auto pathSegments = splitRoute(path);
    if (patSegments.size() != pathSegments.size()) return false;
    std::map<std::string, std::string> localParams;
    for (size_t i = 0; i < patSegments.size(); ++i) {
        if (patSegments[i][0] == ':') {
            const std::string paramName = patSegments[i].substr(1);
            const std::string& part = pathSegments[i];
            if (part.empty() || part.size() > 64) return false;
            localParams[paramName] = part;
            localParams["params." + paramName] = part;
        } else if (patSegments[i] != pathSegments[i]) {
            return false;
        }
    }
    params.insert(localParams.begin(), localParams.end());
    return true;
}
RouteSelection matchAppRoute(const Project& project,const std::string& path) {
    const auto direct=project.routes.find(path);
    if(direct!=project.routes.end())return {&direct->second,{}};
    const auto parts=splitRoute(path);
    for(const auto& [pattern,nodes]:project.routes) {
        if(!dynamicRoute(pattern))continue;
        const auto segments=splitRoute(pattern);
        if(parts.size()!=segments.size())continue;
        std::map<std::string,std::string> params;
        bool matches=true;
        for(std::size_t i=0;i<segments.size();++i) {
            if(segments[i][0]==':') {
                if(parts[i].empty()||parts[i].size()>64||
                   !std::all_of(parts[i].begin(),parts[i].end(),[](unsigned char ch){
                       return std::isalnum(ch)||ch=='_'||ch=='-';
                   })) {matches=false;break;}
                params.emplace(segments[i].substr(1),parts[i]);
                params.emplace("params."+segments[i].substr(1),parts[i]);
            }else if(segments[i]!=parts[i]) {matches=false;break;}
        }
        if(matches)return {&nodes,std::move(params)};
    }
    return {};
}
std::size_t layoutSlotCount(const std::vector<Node>& nodes) {
    std::size_t count=0;
    for(const auto& n:nodes) {
        if(n.kind=="slot")++count;
        count+=layoutSlotCount(n.children);
    }
    return count;
}

bool constantTimeEquals(const std::string& a,const std::string& b) {
    const auto length=std::max(a.size(),b.size());
    unsigned mismatch=static_cast<unsigned>(a.size()^b.size());
    for(std::size_t i=0;i<length;++i) {
        const auto left=i<a.size()?static_cast<unsigned char>(a[i]):0;
        const auto right=i<b.size()?static_cast<unsigned char>(b[i]):0;
        mismatch|=left^right;
    }
    return mismatch==0;
}
std::string basicDecode(const std::string& input) {
    if(input.empty()||input.size()>684||input.size()%4!=0)return "";
    static const std::string chars=
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for(std::size_t i=0;i<input.size();i+=4) {
        unsigned values[4]={};
        bool padded=false;
        for(int k=0;k<4;++k) {
            const auto c=input[i+static_cast<std::size_t>(k)];
            if(c=='=') {
                if(i+4!=input.size()||k<2)return "";
                padded=true; values[k]=0;
            } else {
                if(padded)return "";
                const auto at=chars.find(c);
                if(at==std::string::npos)return "";
                values[k]=static_cast<unsigned>(at);
            }
        }
        const bool a=input[i+2]=='=',b=input[i+3]=='=';
        if(a&&!b)return "";
        if((a&&(values[1]&15))||(b&&!a&&(values[2]&3)))return "";
        result+=static_cast<char>((values[0]<<2)|(values[1]>>4));
        if(!a)result+=static_cast<char>((values[1]<<4)|(values[2]>>2));
        if(!b)result+=static_cast<char>((values[2]<<6)|values[3]);
    }
    return result;
}
bool nativeBasicAllowed(const std::string& auth,const std::string& expected) {
    if(expected.empty())return true;
    if(auth.rfind("Basic ",0)!=0)return false;
    return constantTimeEquals(basicDecode(auth.substr(6)),expected);
}
std::string nativeWebHost() {
    const char* configured=std::getenv("NOQERI_WEB_HOST");
    const std::string host=configured&&*configured?configured:"127.0.0.1";
    in_addr parsed{};
    if (host!="localhost" && ::inet_pton(AF_INET,host.c_str(),&parsed)!=1)
        throw std::runtime_error("NOQERI_WEB_HOST must be localhost or an IPv4 address");
    return host=="localhost"?"127.0.0.1":host;
}
#include "web_native_authz.hpp"
// Opt-in progressive enhancement. No client-side framework or Node runtime;
// server-side validation and CSRF always remain authoritative.
std::string reactiveClientScript() {
    return R"NQJS("use strict";
// Native Noqeri SSR hydration: event delegation preserves existing server DOM.
// Navigation only fetches same-origin server HTML; actions remain CSRF checked.
(() => {
  const MAX_HTML = 1024 * 1024;
  let sequence = 0;
  let activeGet = null;
  const sameOrigin = (value) => {
    try {
      const url = new URL(value, location.href);
      return url.origin === location.origin && /^https?:$/.test(url.protocol)
        && !url.pathname.startsWith("/__nq/");
    } catch { return false; }
  };
  function syncAttributes(node, incoming) {
    for (const attribute of Array.from(node.attributes))
      if (!incoming.hasAttribute(attribute.name)) node.removeAttribute(attribute.name);
    for (const attribute of Array.from(incoming.attributes))
      if (node.getAttribute(attribute.name) !== attribute.value)
        node.setAttribute(attribute.name, attribute.value);
  }
  function reconcile(parent, incoming, depth = 0) {
    if (depth > 64) throw Error("Noqeri DOM depth limit exceeded");
    let oldNode = parent.firstChild;
    for (const next of Array.from(incoming.childNodes)) {
      if (!oldNode) {
        parent.appendChild(document.importNode(next, true));
        continue;
      }
      const following = oldNode.nextSibling;
      const compatible = oldNode.nodeType === next.nodeType
        && (oldNode.nodeType !== 1 || oldNode.localName === next.localName)
        && (oldNode.nodeType !== 1 || !oldNode.id || oldNode.id === next.id);
      if (!compatible) {
        parent.replaceChild(document.importNode(next, true), oldNode);
      } else if (oldNode.nodeType === 3 || oldNode.nodeType === 8) {
        if (oldNode.nodeValue !== next.nodeValue) oldNode.nodeValue = next.nodeValue;
      } else if (oldNode.nodeType === 1) {
        syncAttributes(oldNode, next);
        reconcile(oldNode, next, depth + 1);
      }
      oldNode = following;
    }
    while (oldNode) {
      const following = oldNode.nextSibling;
      parent.removeChild(oldNode);
      oldNode = following;
    }
  }
  async function show(response, mode, requestedUrl, ticket) {
    if (!response.ok || !sameOrigin(response.url)
      || !(response.headers.get("content-type") || "").toLowerCase().includes("text/html"))
      throw Error("Noqeri navigation rejected");
    const html = await response.text();
    if (html.length > MAX_HTML) throw Error("Noqeri HTML response too large");
    const incoming = new DOMParser().parseFromString(html, "text/html");
    if (!incoming.body || !incoming.querySelector('link[href="/theme.css"]'))
      throw Error("Not a native Noqeri document");
    if (ticket !== sequence) return;
    reconcile(document.body, incoming.body);
    if (incoming.title) document.title = incoming.title;
    const address = new URL(response.url);
    if (mode === "push" && address.pathname + address.search !== location.pathname + location.search)
      history.pushState(null, "", address.pathname + address.search);
    if (mode === "replace")
      history.replaceState(null, "", address.pathname + address.search);
    if (mode !== "replace" && mode !== "initial") window.scrollTo(0, 0);
    document.dispatchEvent(new CustomEvent("noqeri:updated"));
  }
  async function showWithTransition(response, mode, requestedUrl, ticket) {
    const reduced = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    if (!reduced && document.startViewTransition) {
      const transition = document.startViewTransition(() => show(response, mode, requestedUrl, ticket));
      await transition.finished;
      return;
    }
    await show(response, mode, requestedUrl, ticket);
  }
  async function navigate(url, mode) {
    if (!sameOrigin(url)) return false;
    const ticket = ++sequence;
    activeGet?.abort();
    const controller = new AbortController();
    activeGet = controller;
    try {
      const response = await fetch(url, {
        method: "GET", credentials: "same-origin", redirect: "follow",
        headers: {Accept: "text/html"}, signal: controller.signal
      });
      await showWithTransition(response, mode, url, ticket);
    } catch (error) {
      if (error.name !== "AbortError" && ticket === sequence) location.assign(url);
    } finally {
      if (activeGet === controller) activeGet = null;
    }
    return true;
  }
  document.addEventListener("click", (event) => {
    if (event.defaultPrevented || event.button !== 0 || event.ctrlKey || event.metaKey
      || event.altKey || event.shiftKey) return;
    const link = event.target?.closest?.("a[href]");
    if (!link || link.hasAttribute("download") || (link.target && link.target !== "_self")) return;
    const href = link.getAttribute("href");
    if (!href || href.startsWith("#") || !sameOrigin(href)) return;
    const url = new URL(href, location.href);
    if (url.pathname === location.pathname && url.search === location.search && url.hash) return;
    event.preventDefault();
    void navigate(url.href, "push");
  });
  document.addEventListener("submit", async (event) => {
    const form = event.target;
    if (!(form instanceof HTMLFormElement) || form.dataset.nqReactive !== "1"
      || form.method.toLowerCase() !== "post" || !sameOrigin(form.action)) return;
    if (!form.reportValidity()) return;
    event.preventDefault();
    if (form.dataset.nqBusy === "1") return;
    form.dataset.nqBusy = "1";
    const ticket = ++sequence;
    activeGet?.abort();
    try {
      const data = new FormData(form);
      if (Array.from(data.values()).some(value => typeof value !== "string"))
        throw Error("File uploads are unsupported");
      const response = await fetch(form.action, {
        method: "POST", credentials: "same-origin", redirect: "follow",
        headers: {Accept: "text/html"},
        body: new URLSearchParams(data)
      });
      await showWithTransition(response, "replace", form.action, ticket);
    } catch (_) {
      // Never repeat the POST automatically: the server may already have committed it.
      if (ticket === sequence) location.assign(form.action);
    } finally {
      delete form.dataset.nqBusy;
    }
  });
  window.addEventListener("popstate", () => { void navigate(location.href, "pop"); });
  document.documentElement.dataset.noqeriHydrated = "1";
})();
)NQJS";
}
#include "web_native_sessions.hpp"
void serveApp(const fs::path& input,int port,const fs::path& stateFile,const char* executable,
              const std::string* sourceOverride=nullptr,const std::string* uiOverride=nullptr) {
    if(port<1024||port>65535)throw std::runtime_error("port must be 1024..65535");
    const bool reactive=std::getenv("NOQERI_WEB_REACTIVE")&&
        std::string(std::getenv("NOQERI_WEB_REACTIVE"))=="1";
    const char* configuredUser=std::getenv("NOQERI_WEB_BASIC_USER");
    const char* configuredPassword=std::getenv("NOQERI_WEB_BASIC_PASSWORD");
    if(bool(configuredUser)!=bool(configuredPassword))
        throw std::runtime_error("both native Basic environment credentials are required");
    if(configuredUser&&(!*configuredUser||!*configuredPassword))
        throw std::runtime_error("Basic credentials may not be empty");
    const std::string basicExpected=configuredUser?
        std::string(configuredUser)+":"+configuredPassword:"";
    const char* configuredBearer=std::getenv("NOQERI_WEB_BEARER_TOKEN");
    const std::string bearerExpected=configuredBearer?configuredBearer:"";
    if(configuredBearer&&(bearerExpected.size()<32||bearerExpected.size()>512||
       bearerExpected.find_first_of("\r\n")!=std::string::npos))
        throw std::runtime_error("Bearer token must be 32..512 bytes without newlines");
    if(!basicExpected.empty()&&!bearerExpected.empty())
        throw std::runtime_error("configure either Basic or Bearer authentication, not both");
    const auto routePermissions=loadRoutePermissions();
    if(!routePermissions.empty()&&(!basicExpected.empty()||!bearerExpected.empty()))
        throw std::runtime_error("route bearer authorization cannot mix with global Basic/Bearer gates");
    // TLS terminates at a separately configured loopback reverse proxy. Never
    // trust X-Forwarded-* from arbitrary callers as an origin authority.
    std::string publicOrigin;
    if(const char* configured=std::getenv("NOQERI_WEB_PUBLIC_ORIGIN")) {
        publicOrigin=configured;
        constexpr const char* scheme="https://";
        if(publicOrigin.rfind(scheme,0)!=0||publicOrigin.size()<=8||
           publicOrigin.size()>256)
            throw std::runtime_error("public origin must be https://hostname[:port]");
        const auto authority=publicOrigin.substr(8);
        if(authority.front()=='.'||authority.back()=='.'||authority.front()=='-'||
           authority.find("..")!=std::string::npos||
           !std::all_of(authority.begin(),authority.end(),[](unsigned char ch){
               return std::isalnum(ch)||ch=='.'||ch=='-'||ch==':';
           }))
            throw std::runtime_error("invalid public HTTPS origin authority");
        if(authority.find(':')!=std::string::npos) {
            const auto portText=authority.substr(authority.find(':')+1);
            if(portText.empty()||portText.size()>5||
               !std::all_of(portText.begin(),portText.end(),[](char ch){return ch>='0'&&ch<='9';})||
               std::stoul(portText)==0||std::stoul(portText)>65535)
                throw std::runtime_error("invalid HTTPS origin port");
        }
    }
    // Explicit TTL supports short-lived sessions without changing the cookie
    // format; this is also used to test expiry without waiting an hour.
    std::chrono::seconds sessionTtl{3600};
    if(const char* setting=std::getenv("NOQERI_WEB_SESSION_TTL_SECONDS")) {
        const std::string value(setting);
        if(value.empty()||value.size()>4||
           !std::all_of(value.begin(),value.end(),[](char c){return c>='0'&&c<='9';}))
            throw std::runtime_error("session TTL must be 1..3600 seconds");
        const auto seconds=std::stoi(value);
        if(seconds<1||seconds>3600)
            throw std::runtime_error("session TTL must be 1..3600 seconds");
        sessionTtl=std::chrono::seconds(seconds);
    }
    [[maybe_unused]] unsigned sharedSessionMax=4096;
    if(const char* setting=std::getenv("NOQERI_WEB_SESSION_MAX")) {
        const std::string value(setting);
        if(value.empty()||value.size()>5||
           !std::all_of(value.begin(),value.end(),[](char c){return c>='0'&&c<='9';}))
            throw std::runtime_error("shared session max must be 1..65536");
        sharedSessionMax=static_cast<unsigned>(std::stoul(value));
        if(sharedSessionMax<1||sharedSessionMax>65536)
            throw std::runtime_error("shared session max must be 1..65536");
    }
    AppStore app;
    app.stateFile=fs::absolute(stateFile).lexically_normal();
    Parser(sourceOverride?*sourceOverride:readText(webEntry(input)),app.project).parse();
    if(!app.project.uiAlias.empty())
        Parser(uiOverride?*uiOverride:readText(uiSource(executable)),app.project,true).parse();
    promoteStandaloneView(app.project);
    if(!app.project.clientLoads.empty()||!app.project.clientSubscriptions.empty()||
       app.project.hasClientMount)
        throw std::runtime_error("browser load/subscribe/mount requires build-client, not serve-app");
    if(app.project.routes.empty())throw std::runtime_error("serve-app requires a view or route");
    if(app.project.databaseConfigured)verifyDbConfig(app.project.database);
    if(!app.project.queries.empty()&&!app.project.databaseConfigured)
        throw std::runtime_error("queries require database declaration");
    for(const auto& [name,statement]:app.project.queries) {
        if(app.project.globals.count(name))throw std::runtime_error("query name conflicts with state: "+name);
        if(statement.empty())throw std::runtime_error("empty query");
        // These values are injected into escaped HTML and may never be used for writes.
        if(app.project.database.engine=="noesql") {
            const auto split=statement.find(' ');
            if(split==std::string::npos || !validName(statement.substr(0,split)) ||
               statement.substr(split+1,4)!="get " ||
               statement.find_first_of("\r\n;{}")!=std::string::npos)
                throw std::runtime_error("NoeSQL view query must be a single table get statement");
        }else if(app.project.database.engine=="supabase"||
                 app.project.database.engine=="firebase") {
            if(statement.rfind("GET /",0)!=0||statement.size()>2048||
               statement.find_first_of("\r\n")!=std::string::npos)
                throw std::runtime_error("cloud view queries must use a single GET /path statement");
        }else {
            auto pos=statement.find_first_not_of(" \t\r\n");
            if(pos==std::string::npos||lower(statement.substr(pos,6))!="select")
                throw std::runtime_error("SQL view query must use SELECT");
        }
    }
    if(app.project.hasLayout) {
        if(layoutSlotCount(app.project.layout)!=1)
            throw std::runtime_error("native layout must contain exactly one slot {}");
        std::map<std::string,const Node*> found;
        validateActions(app.project.layout,app.project,found);
        if(!found.empty())throw std::runtime_error("actions in layout are unsupported");
    }
    for(const auto& [route,nodes]:app.project.routes) {
        if(!dynamicRoute(route))continue;
        for(const auto& [other,_]:app.project.routes) {
            if(other==route||!dynamicRoute(other))continue;
            if(routePatternsOverlap(route,other))
                throw std::runtime_error("ambiguous dynamic route patterns: "+route+" and "+other);
        }
        for(const auto& seg:splitRoute(route))if(!seg.empty()&&seg[0]==':') {
            const auto name=seg.substr(1);
            if(app.project.globals.count(name)||app.project.queries.count(name))
                throw std::runtime_error("route parameter conflicts with application state: "+name);
        }
    }
    app.styles=css(app.project.theme,app.project.styles)+motionCss(app.project)+navigationCss(app.project);
    for(const auto& [name,_]:app.project.components) {
        std::map<std::string,const Node*> found;
        validateActions(app.project.components.at(name).children,app.project,found);
        if(!found.empty())throw std::runtime_error("actions in reusable components are not supported yet");
    }
    for(const auto& [route,nodes]:app.project.routes) {
        if(!validRoute(route))throw std::runtime_error("unsafe route path");
        std::map<std::string,const Node*> found;
        validateActions(nodes,app.project,found);
    }
    loadPersisted(app);
#if defined(NOQERI_WEB_SQLITE)
    std::unique_ptr<NativeSqliteSessions> sqliteSessions;
    if(const char* path=std::getenv("NOQERI_WEB_SESSION_SQLITE")) {
        if(!*path)throw std::runtime_error("SQLite session path may not be empty");
        if(!app.project.persistentState.empty())
            throw std::runtime_error("shared SQLite sessions cannot be mixed with process-local persist state");
        sqliteSessions=std::make_unique<NativeSqliteSessions>(fs::absolute(path));
    }
#else
    if(std::getenv("NOQERI_WEB_SESSION_SQLITE"))
        throw std::runtime_error("SQLite session backend requires NOQERI_WEB_SQLITE build option");
#endif
#if defined(NOQERI_WEB_SQLITE)
    const bool localSessions=!sqliteSessions;
#else
    const bool localSessions=true;
#endif
    const int server=::socket(AF_INET,SOCK_STREAM,0);
    if(server<0)throw std::runtime_error("cannot create native app socket");
    int reuse=1;::setsockopt(server,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));
#if defined(__linux__) && defined(SO_REUSEPORT)
    ::setsockopt(server,SOL_SOCKET,SO_REUSEPORT,&reuse,sizeof(reuse));
#endif
    sockaddr_in addr{};addr.sin_family=AF_INET;
    addr.sin_port=htons(static_cast<unsigned short>(port));
    const auto host=nativeWebHost();
    if(::inet_pton(AF_INET,host.c_str(),&addr.sin_addr)!=1)
        throw std::runtime_error("invalid native web bind address");
    if(::bind(server,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))!=0||
       ::listen(server,1024)!=0) {
        ::close(server);throw std::runtime_error("cannot bind native app port");
    }
    const int serverFlags=::fcntl(server,F_GETFL,0);
    if(serverFlags<0||::fcntl(server,F_SETFL,serverFlags|O_NONBLOCK)!=0) {
        ::close(server); throw std::runtime_error("cannot make native listener nonblocking");
    }
    ::signal(SIGPIPE,SIG_IGN);
    nqWebStop=0;
    // Do not use signal() for lifecycle signals: several libc implementations
    // install SA_RESTART there, which leaves accept() blocked after SIGTERM.
    // A non-restarting handler lets the accept loop observe nqWebStop and
    // close the listening socket before the process exits.
    struct sigaction stopAction{};
    stopAction.sa_handler=nqWebSignal;
    sigemptyset(&stopAction.sa_mask);
    stopAction.sa_flags=0;
    ::sigaction(SIGINT,&stopAction,nullptr);
    ::sigaction(SIGTERM,&stopAction,nullptr);
    std::cout<<"noqeri-web: server-rendered app at http://"<<host<<":"<<port
             <<" (no Node or JavaScript; set NOQERI_WEB_HOST=0.0.0.0 for VPS/cloud ingress)\n"<<std::flush;
    std::mutex stateGuard;
    std::mutex persistGuard;
    std::uint64_t persistVersion=0;
    std::uint64_t flushedPersistVersion=0;
    // Optional per-principal fixed-window limit for a *single* process.
    // The reverse proxy must enforce shared/IP limits before authentication.
    unsigned requestsPerMinute=0;
    if(const char* setting=std::getenv("NOQERI_WEB_RATE_LIMIT_PER_MINUTE")) {
        const std::string value=setting;
        if(value.empty()||value.size()>5||
           !std::all_of(value.begin(),value.end(),[](char ch){return ch>='0'&&ch<='9';}))
            throw std::runtime_error("rate limit must be an integer 1..10000");
        requestsPerMinute=static_cast<unsigned>(std::stoul(value));
        if(requestsPerMinute<1||requestsPerMinute>10000)
            throw std::runtime_error("rate limit must be 1..10000");
    }
    std::mutex rateGuard;
    struct RequestBudget {
        unsigned used=0;
        std::chrono::steady_clock::time_point start;
    };
    std::map<std::string,RequestBudget> requestBudgets;
    auto withinBudget=[&](const std::string& principal)->bool {
        if(!requestsPerMinute)return true;
        std::lock_guard<std::mutex> lock(rateGuard);
        const auto now=std::chrono::steady_clock::now();
        // Bound memory, including when callers rotate bearer identities.
        if(requestBudgets.size()>1024) {
            for(auto it=requestBudgets.begin();it!=requestBudgets.end();) {
                if(now-it->second.start>=std::chrono::minutes(1))it=requestBudgets.erase(it);
                else ++it;
            }
        }
        if(requestBudgets.size()>=2048&&!requestBudgets.count(principal))return false;
        auto& budget=requestBudgets[principal];
        if(now-budget.start>=std::chrono::minutes(1)) {
            budget.start=now;budget.used=0;
        }
        if(budget.used>=requestsPerMinute)return false;
        ++budget.used;return true;
    };
    std::atomic<unsigned> activeClients{0};
    constexpr unsigned maxConcurrentClients=1024;
#if !defined(__linux__)
    const auto hardware=std::thread::hardware_concurrency();
    std::mutex clientGuard;
    std::set<int> clientSockets;
    NqWebWorkerPool clientWorkers(std::min<std::size_t>(128,std::max<std::size_t>(64,hardware?hardware*8:64)));
#endif
    const auto allowedHostA="127.0.0.1:"+std::to_string(port);
    const auto allowedHostB="localhost:"+std::to_string(port);
    const auto allowedPublicHost=publicOrigin.empty()?std::string{}:publicOrigin.substr(8);
    auto dispatchRequest=[&](int client,const AppRequest& req) {
            const auto routePath=req.path.substr(0,req.path.find('?'));
            if(!req.host.empty()&&req.host!=allowedHostA&&req.host!=allowedHostB&&
               (allowedPublicHost.empty()||req.host!=allowedPublicHost))
                throw std::runtime_error("Host is not a configured native origin");
            if(routePath=="/healthz"||routePath=="/readyz") {
                if(req.method!="GET"&&req.method!="HEAD") {
                    appReply(client,405,"Method Not Allowed","","",false,"text/plain; charset=utf-8","Allow: GET, HEAD");return;
                }
                const bool ready=routePath=="/readyz";
                appReply(client,200,ready?"{\"status\":\"ready\"}":"{\"status\":\"ok\"}","","",req.method=="HEAD","application/json; charset=utf-8");
                return;
            }
            const auto authorization=authorizeRoute(routePermissions,req.method,routePath,req.authorization);
            // Authenticate and validate the origin before acquiring the state lock.
            // GET rendering and independent database reads can now run concurrently.
            if(!bearerExpected.empty() ?
               !(req.authorization.rfind("Bearer ",0)==0&&
                 constantTimeEquals(req.authorization.substr(7),bearerExpected)) :
               !nativeBasicAllowed(req.authorization,basicExpected)) {
                appReply(client,401,"Authentication required");
            } else if(!authorization.allowed) {
                appReply(client,403,"Route access denied");
            } else if(!withinBudget(authorization.principal.empty()?
                         std::string("anonymous"):authorization.principal)) {
                appReply(client,429,"Too Many Requests");
            } else {
            auto path=routePath;
            if(path.size()>1&&path.back()=='/')path.pop_back();
            const bool head=req.method=="HEAD";
            if(path=="/theme.css"&&req.method!="POST") {
                appReply(client,200,app.styles,"","",head,"text/css; charset=utf-8");
            } else if(reactive&&path=="/__nq/reactive.js"&&req.method!="POST") {
                appReply(client,200,reactiveClientScript(),"","",head,"text/javascript; charset=utf-8");
            } else {
                std::vector<const ApiRoute*> matchingPathApiRoutes;
                std::map<std::string, std::string> apiParams;
                for (const auto& ar : app.project.apiRoutes) {
                    std::map<std::string, std::string> tempParams;
                    if (matchPath(ar.path, path, tempParams)) {
                        matchingPathApiRoutes.push_back(&ar);
                        apiParams.insert(tempParams.begin(), tempParams.end());
                    }
                }

                if (!matchingPathApiRoutes.empty()) {
                    const ApiRoute* matchedMethodRoute = nullptr;
                    std::set<std::string> allowedMethods;
                    for (const auto* ar : matchingPathApiRoutes) {
                        allowedMethods.insert(ar->method);
                        if (ar->method == req.method || (req.method == "HEAD" && ar->method == "GET")) {
                            matchedMethodRoute = ar;
                        }
                    }

                    if (!matchedMethodRoute) {
                        std::string allowHeader;
                        for (const auto& m : allowedMethods) {
                            if (!allowHeader.empty()) allowHeader += ", ";
                            allowHeader += m;
                        }
                        if (allowedMethods.count("GET") && !allowedMethods.count("HEAD")) {
                            allowHeader += ", HEAD";
                        }
                        appReply(client, 405, "{\"error\":\"Method Not Allowed\"}", "", "", head, "application/json; charset=utf-8", "Allow: " + allowHeader);
                    } else {
                        bool authOk = true;
                        if (!matchedMethodRoute->authSecretEnv.empty()) {
                            const char* secret = std::getenv(matchedMethodRoute->authSecretEnv.c_str());
                            std::string expectedSecret = (secret && *secret) ? secret : "";
                            if (expectedSecret.empty() || expectedSecret.size() < 16) {
                                authOk = false;
                            } else if (req.authorization.rfind("Bearer ", 0) != 0) {
                                authOk = false;
                            } else {
                                std::string authVal = req.authorization.substr(7);
                                const auto firstChar = authVal.find_first_not_of(" \t");
                                if (firstChar == std::string::npos) {
                                    authOk = false;
                                } else {
                                    const auto lastChar = authVal.find_last_not_of(" \t");
                                    authVal = authVal.substr(firstChar, lastChar - firstChar + 1);
                                    if (!constantTimeEquals(authVal, expectedSecret)) {
                                        authOk = false;
                                    }
                                }
                            }
                        }

                        if (!authOk) {
                            appReply(client, 401, "{\"error\":\"Unauthorized\"}", "", "", head, "application/json; charset=utf-8");
                        } else {
                            bool jsonOk = true;
                            std::map<std::string, JsonValue> typedBodyParams;
                            if ((req.method == "POST" || req.method == "PUT" || req.method == "PATCH") && !req.body.empty()) {
                                std::map<std::string, std::string> bodyParams;
                                if (!parseJsonBody(req.body, bodyParams, &typedBodyParams)) {
                                    jsonOk = false;
                                } else {
                                    apiParams.insert(bodyParams.begin(), bodyParams.end());
                                }
                            }

                            if (!jsonOk) {
                                appReply(client, 400, "{\"error\":\"Invalid JSON body\"}", "", "", head, "application/json; charset=utf-8");
                            } else {
                                std::string jsonContent = "{}";
                                if (!matchedMethodRoute->nodes.empty()) {
                                    const auto& n = matchedMethodRoute->nodes.front();
                                    if (n.kind == "json" || n.tag == "json") {
                                        jsonContent = renderJsonRouteNode(n, apiParams, app.project.globals, &typedBodyParams);
                                    }
                                }
                                appReply(client, 200, jsonContent, "", "", head, "application/json; charset=utf-8");
                            }
                        }
                    }
                } else {
                    const auto page=matchAppRoute(app.project,path);
                    if(!page.nodes) {
                        const auto content=app.project.hasFallback?
                            htmlPage(app.project.hasLayout?
                                render(app.project.layout,app.project,{},0,&app.project.fallback):
                                render(app.project.fallback,app.project),"/theme.css",false,&app.project):"Page not found";
                        appReply(client,404,content,"","",head);
                    } else if(!page.nodes->empty() && (page.nodes->front().kind=="json" || page.nodes->front().tag=="json")) {
                        const std::string jsonContent = renderJsonRouteNode(page.nodes->front(), page.params, app.project.globals);
                        appReply(client,200,jsonContent,"","",head,"application/json; charset=utf-8");
                    } else if(req.method=="POST") {
                    std::unique_lock<std::mutex> locked(stateGuard);
                    const auto sid=getSid(req.cookie);
#if defined(NOQERI_WEB_SQLITE)
                    std::unique_ptr<NativeSqliteSessions::Lease> sessionLease;
                    if(sqliteSessions) {
                        sessionPrune(app,sessionTtl,false);
                        sessionLease=std::make_unique<NativeSqliteSessions::Lease>(*sqliteSessions);
                        AppSession loaded;
                        if(sqliteSessions->load(sid,loaded,sessionTtl))
                            app.sessions[sid]=std::move(loaded);
                        else app.sessions.erase(sid);
                    }
#endif
                    auto session=app.sessions.find(sid);
                    if(session==app.sessions.end() ||
                       session->second.principal!=authorization.principal ||
                       (localSessions && std::chrono::steady_clock::now()-session->second.seen>sessionTtl)) {
                        appReply(client,403,"Session expired");
                    } else if(!publicOrigin.empty() ?
                              req.origin!=publicOrigin :
                              (!req.origin.empty()&&
                               req.origin!="http://127.0.0.1:"+std::to_string(port)&&
                               req.origin!="http://localhost:"+std::to_string(port))) {
                        appReply(client,403,"Invalid origin");
                    } else {
                        const auto fields=parseFormBody(req.body);
                        const auto action=fields.find("_nq_action");
                        const auto csrf=fields.find("_nq_csrf");
                        std::map<std::string,const Node*> actions;
                        validateActions(*page.nodes,app.project,actions);
                        const auto specified=action==fields.end()?actions.end():actions.find(action->second);
                        if(specified==actions.end()||csrf==fields.end()||!constantTimeEquals(csrf->second,session->second.csrf))
                            appReply(client,403,"Invalid native action");
                        else {
                            std::string validationError;
                            for(const auto& mutation:specified->second->mutations) {
                                if(mutation.op!="validate"&&mutation.op!="validate_email"&&
                                   mutation.op!="validate_number")continue;
                                const auto supplied=fields.find(mutation.field);
                                const auto length=supplied==fields.end()?0:supplied->second.size();
                                if(mutation.op=="validate_email") {
                                    const auto value=supplied==fields.end()?std::string{}:supplied->second;
                                    const auto at=value.find('@'), dot=value.rfind('.');
                                    const bool ascii=std::all_of(value.begin(),value.end(),[](unsigned char ch){
                                        return ch>32 && ch<127 && ch!='<' && ch!='>' && ch!='"' && ch!='\\';
                                    });
                                    if(value.size()>254||at==std::string::npos||at==0||
                                       dot==std::string::npos||dot<=at+1||dot+1>=value.size()||
                                       value.find('@',at+1)!=std::string::npos||!ascii) {
                                        validationError="Invalid email address for "+mutation.field;
                                        break;
                                    }
                                    continue;
                                }
                                if(mutation.op=="validate_number") {
                                    std::int64_t number=0;
                                    if(supplied==fields.end()||!parseDecimal(supplied->second,number)||
                                       number<static_cast<std::int64_t>(mutation.minLength)||
                                       number>static_cast<std::int64_t>(mutation.maxLength)) {
                                        validationError="Invalid number for "+mutation.field;
                                        break;
                                    }
                                    continue;
                                }
                                if(length<mutation.minLength||length>mutation.maxLength) {
                                    validationError="Invalid length for "+mutation.field+
                                        " (expected "+std::to_string(mutation.minLength)+
                                        ".."+std::to_string(mutation.maxLength)+" bytes)";
                                    break;
                                }
                            }
                            if(!validationError.empty()) {
                                const auto content=htmlPage(
                                    "<main class=\"nq-page\"><h1>Input validation failed</h1><p role=\"alert\">"+
                                    escaped(validationError)+"</p><a href=\""+escaped(path)+"\">Return</a></main>",
                                    "/theme.css",false,&app.project);
                                appReply(client,422,content);
                            } else {
                            auto updated=currentValues(app,session->second);
                            for(const auto& [name,value]:page.params)updated[name]=value;
                            bool hasDb=false,hasPersist=false;
                            for(const auto& mutation:specified->second->mutations) {
                                if(mutation.op=="db")hasDb=true;
                                if(app.project.persistentState.count(mutation.target))hasPersist=true;
                            }
                            if(hasDb&&hasPersist)throw std::runtime_error("cannot atomically mix DB writes and .nqkv persist");
                            for(const auto& mutation:specified->second->mutations) {
                                if(mutation.op=="validate"||mutation.op=="validate_email"||
                                   mutation.op=="validate_number")continue;
                                if(mutation.op=="db") {
                                    std::vector<DbParameter> params;
                                    for(const auto& param:mutation.dbParams) {
                                        std::string value;
                                        if(param.value.atoms.size()==1&&param.value.atoms[0].variable&&
                                           param.value.atoms[0].value.rfind("form.",0)==0) {
                                            const auto field=param.value.atoms[0].value.substr(5);
                                            const auto data=fields.find(field);
                                            if(data==fields.end())throw std::runtime_error("missing bound form field");
                                            value=data->second;
                                        }else value=evaluate(param.value,{},updated);
                                        if(value.size()>512)throw std::runtime_error("database binding too long");
                                        params.push_back({param.name,std::move(value)});
                                    }
                                    try {(void)executeDatabase(app.project.database,mutation.query,params);}
                                    catch(const std::exception&) {throw NativeDatabaseFailure{};}
                                }else {
                                    auto value=applyMutation(mutation,updated,fields);
                                    if(value.size()>512)throw std::runtime_error("action result too long");
                                    updated[mutation.target]=std::move(value);
                                }
                            }
                            std::map<std::string,std::string> persistSnap;
                            std::uint64_t persistVer=0;
                            bool persistNeeded=false;
                            if(!app.project.persistentState.empty()) {
                                auto nextPersist=app.persisted;
                                for(const auto& name:app.project.persistentState)
                                    nextPersist[name]=updated.at(name);
                                if(nextPersist!=app.persisted) {
                                    app.persisted=nextPersist;
                                    persistSnap=std::move(nextPersist);
                                    persistVer=++persistVersion;
                                    persistNeeded=true;
                                }
                            }
                            for(const auto& name:app.project.mutableState)
                                session->second.values[name]=updated.at(name);
                            session->second.csrf=randomToken(); // invalidate replayed form posts
                            session->second.seen=std::chrono::steady_clock::now();
                            if(localSessions)touchLocalSession(app,sid);
#if defined(NOQERI_WEB_SQLITE)
                            if(sqliteSessions) {
                                sqliteSessions->save(sid,session->second);
                                sessionLease->commit();
                            }
#endif
                            locked.unlock();
                            if(persistNeeded) {
                                std::lock_guard<std::mutex> persistLock(persistGuard);
                                if(persistVer>flushedPersistVersion) {
                                    savePersisted(app,persistSnap);
                                    flushedPersistVersion=persistVer;
                                }
                            }
                            appReply(client,303,"","",path);
                            }
                        }
                    }
                } else {
                    std::map<std::string,std::string> reqGlobals;
                    std::string newCookie, sessionCsrf;
                    std::map<std::string,const Node*> pageActions;
                    validateActions(*page.nodes,app.project,pageActions);
                    if(app.project.hasLayout)validateActions(app.project.layout,app.project,pageActions);
                    const bool needsSession=!pageActions.empty()||!app.project.mutableState.empty()||!authorization.principal.empty();
                    const bool staticPublicHtml=!needsSession&&req.cookie.empty()&&app.project.queries.empty()&&app.project.persistentState.empty();
                    if(needsSession||!req.cookie.empty()) {
                    std::lock_guard<std::mutex> locked(stateGuard);
                    auto sid=getSid(req.cookie);
#if defined(NOQERI_WEB_SQLITE)
                    std::unique_ptr<NativeSqliteSessions::Lease> sessionLease;
                    if(sqliteSessions) {
                        sessionPrune(app,sessionTtl,false);
                        // GET can refresh, prune or create a session. Start
                        // IMMEDIATE so concurrent workers never upgrade a
                        // stale WAL read snapshot into a write transaction.
                        sessionLease=std::make_unique<NativeSqliteSessions::Lease>(*sqliteSessions);
                        AppSession loaded;
                        if(sqliteSessions->load(sid,loaded,sessionTtl))
                            app.sessions[sid]=std::move(loaded);
                        else app.sessions.erase(sid);
                    }
#endif
                    auto session=app.sessions.find(sid);
                    if(session!=app.sessions.end() &&
                       (localSessions && std::chrono::steady_clock::now()-session->second.seen>sessionTtl)) {
                        if(localSessions)forgetLocalSession(app,sid);
                        app.sessions.erase(session);
                        session=app.sessions.end();
                    }
                    if(session!=app.sessions.end() &&
                       session->second.principal!=authorization.principal)
                        session=app.sessions.end();
                    if(session==app.sessions.end()&&needsSession) {
                        sessionPrune(app,sessionTtl,localSessions);
#if defined(NOQERI_WEB_SQLITE)
                        if(sqliteSessions)sqliteSessions->prune(sessionTtl,sharedSessionMax);
#endif
                        sid=randomToken();
                        AppSession created;
                        created.csrf=randomToken();
                        created.principal=authorization.principal;
                        created.seen=std::chrono::steady_clock::now();
                        for(const auto& name:app.project.mutableState)
                            created.values[name]=app.project.globals.at(name);
                        session=app.sessions.emplace(sid,std::move(created)).first;
                        newCookie=sid;
                    }
                    if(session!=app.sessions.end()) {
                        const auto nowSeen=std::chrono::steady_clock::now();
                        session->second.seen=nowSeen;
                        if(localSessions)touchLocalSession(app,sid);
#if defined(NOQERI_WEB_SQLITE)
                        if(sqliteSessions) {
                            // Persist each successful access. Throttled
                            // timestamp updates can expire a still-active
                            // session before its last-access TTL.
                            if(!newCookie.empty())sqliteSessions->save(sid,session->second);
                            else sqliteSessions->touch(sid);
                            sessionLease->commit();
                        }
#endif
                        if(!app.project.queries.empty()||!page.params.empty()||!app.project.mutableState.empty()||!app.project.persistentState.empty()) {
                            reqGlobals=currentValues(app,session->second);
                            for(const auto& [name,value]:page.params)reqGlobals[name]=value;
                        }
                        sessionCsrf=session->second.csrf;
                    } else {
                        if(!app.project.queries.empty()||!page.params.empty()||!app.project.persistentState.empty()) {
                            reqGlobals=app.project.globals;
                            for(const auto& [name,value]:app.persisted)reqGlobals[name]=value;
                            for(const auto& [name,value]:page.params)reqGlobals[name]=value;
                        }
                    }
                    } else if(!page.params.empty()||!app.project.queries.empty()||!app.project.persistentState.empty()) {
                        if(!app.project.persistentState.empty()) {
                            std::lock_guard<std::mutex> locked(stateGuard);
                            reqGlobals=app.project.globals;
                            for(const auto& [name,value]:app.persisted)reqGlobals[name]=value;
                        } else {
                            reqGlobals=app.project.globals;
                        }
                        for(const auto& [name,value]:page.params)reqGlobals[name]=value;
                    } // release state lock before slow, read-only database queries and rendering
                    for(const auto& [name,statement]:app.project.queries)
                        try {reqGlobals[name]=executeDatabase(app.project.database,statement,{});}
                        catch(const std::exception&) {throw NativeDatabaseFailure{};}
                    const auto* globalsPtr=(!app.project.queries.empty()||!page.params.empty()||!app.project.mutableState.empty()||!app.project.persistentState.empty())
                        ?&reqGlobals:&app.project.globals;
                    const AppRenderContext context{path,sessionCsrf,globalsPtr};
                    const auto body=app.project.hasLayout?
                        renderApp(app.project.layout,app.project,context,{},0,false,page.nodes):
                        renderApp(*page.nodes,app.project,context);
                    if(body.size()>1024*1024)throw std::runtime_error("generated HTML too large");
                    appReply(client,200,htmlPage(body,"/theme.css",reactive,&app.project),newCookie,"",head,
                             "text/html; charset=utf-8","",staticPublicHtml?"public, max-age=60":nullptr);
                }
            }
            }
            }
    };
#if defined(__linux__)
    struct EpollConn {
        int fd=-1;
        std::string pending;
        std::string writePending;
        std::size_t writeOffset=0;
        unsigned requestCount=0;
        std::chrono::steady_clock::time_point deadline;
        bool hasPartial=false;
        bool closeAfterWrite=false;
    };
    struct ReactorWriteCtx {
        int epollFd=-1;
        std::unordered_map<int,EpollConn>* conns=nullptr;
    };
    auto reactorSendFn=[](int fd,const std::string& head,const std::string& body,void* rawCtx)->bool {
        auto* rctx=static_cast<ReactorWriteCtx*>(rawCtx);
        if(!rctx||!rctx->conns)return false;
        auto it=rctx->conns->find(fd);
        if(it==rctx->conns->end())return false;
        auto& conn=it->second;
        std::size_t off0=0, off1=0;
        if(conn.writePending.empty()) {
            while(off0<head.size()||off1<body.size()) {
                struct iovec iov[2];
                int iovcnt=0;
                if(off0<head.size()) {
                    iov[iovcnt].iov_base=const_cast<char*>(head.data()+off0);
                    iov[iovcnt].iov_len=head.size()-off0;
                    ++iovcnt;
                }
                if(off1<body.size()) {
                    iov[iovcnt].iov_base=const_cast<char*>(body.data()+off1);
                    iov[iovcnt].iov_len=body.size()-off1;
                    ++iovcnt;
                }
                const auto sent=::writev(fd,iov,iovcnt);
                if(sent>0) {
                    std::size_t rem=static_cast<std::size_t>(sent);
                    if(off0<head.size()) {
                        const std::size_t take=std::min(rem,head.size()-off0);
                        off0+=take; rem-=take;
                    }
                    if(rem>0&&off1<body.size()) {
                        off1+=std::min(rem,body.size()-off1);
                    }
                } else if(sent<0&&errno==EINTR) {
                    continue;
                } else if(sent<0&&(errno==EAGAIN||errno==EWOULDBLOCK)) {
                    break;
                } else {
                    conn.closeAfterWrite=true;
                    return true;
                }
            }
            if(off0==head.size()&&off1==body.size())return true;
        }
        const std::size_t rem0=head.size()-off0;
        const std::size_t rem1=body.size()-off1;
        conn.writePending.reserve(conn.writePending.size()+rem0+rem1);
        if(rem0>0)conn.writePending.append(head.data()+off0,rem0);
        if(rem1>0)conn.writePending.append(body.data()+off1,rem1);
        epoll_event ev{};
        ev.events=EPOLLIN|EPOLLOUT|EPOLLRDHUP;
        ev.data.fd=fd;
        ::epoll_ctl(rctx->epollFd,EPOLL_CTL_MOD,fd,&ev);
        return true;
    };
    auto runReactor=[&](int listenFd,bool ownsListenFd) {
        const int epollFd=::epoll_create1(EPOLL_CLOEXEC);
        if(epollFd<0) {
            if(ownsListenFd)::close(listenFd);
            return;
        }
        {
            epoll_event sev{};
            sev.events=EPOLLIN;
            sev.data.fd=listenFd;
            if(::epoll_ctl(epollFd,EPOLL_CTL_ADD,listenFd,&sev)!=0) {
                ::close(epollFd);
                if(ownsListenFd)::close(listenFd);
                return;
            }
        }
        std::unordered_map<int,EpollConn> epollConns;
        epollConns.reserve(256);
        ReactorWriteCtx rctx{epollFd,&epollConns};
        nqReactorSendParts=+reactorSendFn;
        nqReactorSendCtx=&rctx;
        auto closeConn=[&](int cfd) {
            ::epoll_ctl(epollFd,EPOLL_CTL_DEL,cfd,nullptr);
            ::shutdown(cfd,SHUT_WR);
            char drainBuf[512];
            ::recv(cfd,drainBuf,sizeof(drainBuf),MSG_DONTWAIT);
            ::close(cfd);
            nqCurrentKeepAlive=false;
            epollConns.erase(cfd);
            activeClients.fetch_sub(1,std::memory_order_relaxed);
        };
        std::array<epoll_event,128> epollEvents{};
        auto nextSweep=std::chrono::steady_clock::now()+std::chrono::milliseconds(250);
        char buf[4096];
        for(;!nqWebStop;) {
            const int nfds=::epoll_wait(epollFd,epollEvents.data(),static_cast<int>(epollEvents.size()),250);
            if(nfds<0) {
                if(errno==EINTR)continue;
                break;
            }
            const auto now=std::chrono::steady_clock::now();
            for(int i=0;i<nfds;++i) {
                const int fd=epollEvents[i].data.fd;
                const uint32_t ev=epollEvents[i].events;
                if(fd==listenFd) {
                    for(;!nqWebStop;) {
                        const int client=::accept4(listenFd,nullptr,nullptr,SOCK_NONBLOCK|SOCK_CLOEXEC);
                        if(client<0)break;
                        if(activeClients.fetch_add(1,std::memory_order_relaxed)>=maxConcurrentClients) {
                            nqCurrentKeepAlive=false;
                            appReply(client,503,"Server at capacity");
                            ::close(client);
                            activeClients.fetch_sub(1,std::memory_order_relaxed);
                            continue;
                        }
                        int nodelay=1;
                        ::setsockopt(client,IPPROTO_TCP,TCP_NODELAY,&nodelay,sizeof(nodelay));
                        auto& conn=epollConns[client];
                        conn.fd=client;
                        conn.deadline=now+std::chrono::seconds(30);
                        epoll_event cev{};
                        cev.events=EPOLLIN|EPOLLRDHUP;
                        cev.data.fd=client;
                        if(::epoll_ctl(epollFd,EPOLL_CTL_ADD,client,&cev)!=0) {
                            closeConn(client);
                        }
                    }
                    continue;
                }
                auto it=epollConns.find(fd);
                if(it==epollConns.end())continue;
                auto& conn=it->second;
                if((ev&(EPOLLERR|EPOLLHUP)) && !(ev&(EPOLLIN|EPOLLOUT))) {
                    closeConn(fd);
                    continue;
                }
                if(ev&EPOLLOUT) {
                    bool writeErr=false;
                    while(conn.writeOffset<conn.writePending.size()) {
                        const ssize_t sent=::send(fd,conn.writePending.data()+conn.writeOffset,
                                                  conn.writePending.size()-conn.writeOffset,MSG_NOSIGNAL);
                        if(sent>0) {
                            conn.writeOffset+=static_cast<std::size_t>(sent);
                        } else if(sent<0&&errno==EINTR) {
                            continue;
                        } else if(sent<0&&(errno==EAGAIN||errno==EWOULDBLOCK)) {
                            break;
                        } else {
                            writeErr=true;
                            break;
                        }
                    }
                    if(writeErr) {
                        closeConn(fd);
                        continue;
                    }
                    if(conn.writeOffset>=conn.writePending.size()) {
                        conn.writePending.clear();
                        conn.writeOffset=0;
                        if(conn.closeAfterWrite||nqWebStop) {
                            closeConn(fd);
                            continue;
                        }
                        epoll_event cev{};
                        cev.events=EPOLLIN|EPOLLRDHUP;
                        cev.data.fd=fd;
                        ::epoll_ctl(epollFd,EPOLL_CTL_MOD,fd,&cev);
                    }
                    if(!(ev&EPOLLIN))continue;
                }
                try {
                    bool peerClosed=false;
                    for(;;) {
                        const ssize_t n=::recv(fd,buf,sizeof(buf),0);
                        if(n>0) {
                            conn.pending.append(buf,static_cast<std::size_t>(n));
                            if(conn.pending.size()>16384)throw std::runtime_error("HTTP request too large");
                        } else if(n==0) {
                            peerClosed=true;
                            break;
                        } else {
                            if(errno==EINTR)continue;
                            if(errno==EAGAIN||errno==EWOULDBLOCK)break;
                            peerClosed=true;
                            break;
                        }
                    }
                    bool closed=false;
                    while(!conn.pending.empty()) {
                        AppRequest req;
                        if(!tryParseAppRequest(conn.pending,req))break;
                        nqCurrentKeepAlive=req.keepAlive && conn.requestCount++<10000;
                        dispatchRequest(fd,req);
                        if(!nqCurrentKeepAlive||nqWebStop||conn.closeAfterWrite) {
                            if(conn.writePending.empty()) {
                                closeConn(fd);
                                closed=true;
                            } else {
                                conn.closeAfterWrite=true;
                            }
                            break;
                        }
                    }
                    if(closed)continue;
                    if(peerClosed) {
                        if(!conn.pending.empty()) {
                            nqCurrentKeepAlive=false;
                            appReply(fd,400,"Bad Request");
                        }
                        if(conn.writePending.empty()) {
                            closeConn(fd);
                        } else {
                            conn.closeAfterWrite=true;
                        }
                        continue;
                    }
                    const bool partial=!conn.pending.empty();
                    if(!partial || !conn.hasPartial) {
                        conn.deadline=now+(partial?std::chrono::seconds(4):std::chrono::seconds(30));
                    }
                    conn.hasPartial=partial;
                } catch(const RequestTooLarge&) {
                    nqCurrentKeepAlive=false;
                    appReply(fd,413,"Payload Too Large");
                    closeConn(fd);
                } catch(const NativeDatabaseFailure&) {
                    nqCurrentKeepAlive=false;
                    std::cerr<<"{\"service\":\"noqeri-web\",\"event\":\"database_failure\"}\n";
                    appReply(fd,503,"Database temporarily unavailable");
                    closeConn(fd);
                } catch(const std::exception& e) {
                    nqCurrentKeepAlive=false;
                    std::cerr<<"noqeri-web request error: "<<e.what()<<"\n";
                    appReply(fd,400,"Bad Request");
                    closeConn(fd);
                }
            }
            if(now>=nextSweep) {
                nextSweep=now+std::chrono::milliseconds(250);
                std::vector<int> expired;
                for(const auto& [cfd,conn]:epollConns) {
                    if(now>conn.deadline) expired.push_back(cfd);
                }
                for(const int cfd:expired) {
                    auto it=epollConns.find(cfd);
                    if(it!=epollConns.end() && it->second.hasPartial) {
                        nqCurrentKeepAlive=false;
                        appReply(cfd,400,"Bad Request");
                    }
                    closeConn(cfd);
                }
            }
        }
        std::vector<int> remaining;
        remaining.reserve(epollConns.size());
        for(const auto& [cfd,_]:epollConns) remaining.push_back(cfd);
        for(const int cfd:remaining) closeConn(cfd);
        if(ownsListenFd)::close(listenFd);
        ::close(epollFd);
    };
    // On Linux with SO_REUSEPORT, default to up to 4 reactors (bounded by
    // hardware_concurrency) for concurrent epoll request handling; deployments
    // can override via NOQERI_WEB_REACTORS (1..16).
#if defined(SO_REUSEPORT)
    const unsigned int hw=std::thread::hardware_concurrency();
    std::size_t reactorCount=hw>0?std::min<std::size_t>(4,hw):1;
#else
    std::size_t reactorCount=1;
#endif
    if(const char* configured=std::getenv("NOQERI_WEB_REACTORS")) {
        const std::string value=configured;
        if(value.empty()||value.size()>2||
           !std::all_of(value.begin(),value.end(),[](char ch){return ch>='0'&&ch<='9';}))
            throw std::runtime_error("NOQERI_WEB_REACTORS must be an integer 1..16");
        reactorCount=static_cast<std::size_t>(std::stoul(value));
        if(reactorCount<1||reactorCount>16)
            throw std::runtime_error("NOQERI_WEB_REACTORS must be an integer 1..16");
    }
    std::vector<std::thread> reactorThreads;
#if defined(SO_REUSEPORT)
    for(std::size_t r=1;r<reactorCount;++r) {
        const int wfd=::socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
        if(wfd<0)break;
        int wreuse=1;
        ::setsockopt(wfd,SOL_SOCKET,SO_REUSEADDR,&wreuse,sizeof(wreuse));
        ::setsockopt(wfd,SOL_SOCKET,SO_REUSEPORT,&wreuse,sizeof(wreuse));
        if(::bind(wfd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))!=0 || ::listen(wfd,1024)!=0) {
            ::close(wfd);
            break;
        }
        reactorThreads.emplace_back([&,wfd]{ runReactor(wfd,true); });
    }
#endif
    runReactor(server,false);
    ::close(server);
    for(auto& t:reactorThreads) if(t.joinable()) t.join();
#else
    for (;!nqWebStop;) {
        pollfd listener{server,POLLIN,0};
        const int readiness=::poll(&listener,1,250);
        if(readiness<0) { if(errno==EINTR)continue; throw std::runtime_error("native listener reactor failed"); }
        if(readiness==0)continue;
        if(!(listener.revents&POLLIN)) { if(nqWebStop)break; continue; }
        const int client=::accept(server,nullptr,nullptr);
        if(client<0) { if(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)continue; if(nqWebStop)break; throw std::runtime_error("native listener accept failed"); }
        if(activeClients.fetch_add(1)>=maxConcurrentClients) {
            appReply(client,503,"Server at capacity");
            ::close(client);
            activeClients.fetch_sub(1);
            continue;
        }
        int nodelay=1;
        ::setsockopt(client,IPPROTO_TCP,TCP_NODELAY,&nodelay,sizeof(nodelay));
        {
            std::lock_guard<std::mutex> lock(clientGuard);
            clientSockets.insert(client);
        }
        try {
        if(!clientWorkers.submit([&,client] {
        try {
            std::string pending;
            unsigned requestCount=0;
            for (;;) {
                const AppRequest req=receiveAppRequest(client,pending);
                nqCurrentKeepAlive=req.keepAlive && requestCount++<10000;
                dispatchRequest(client,req);
                if(!nqCurrentKeepAlive||nqWebStop)break;
            }
        } catch(const RequestTooLarge&) {
            appReply(client,413,"Payload Too Large");
        } catch(const NativeDatabaseFailure&) {
            std::cerr<<"{\"service\":\"noqeri-web\",\"event\":\"database_failure\"}\n";
            appReply(client,503,"Database temporarily unavailable");
        } catch(const std::exception& e) {
            std::cerr<<"noqeri-web request error: "<<e.what()<<"\n";
            appReply(client,400,"Bad Request");
        }
        drainAndClose(client);
        nqCurrentKeepAlive=false;
        {
            std::lock_guard<std::mutex> lock(clientGuard);
            clientSockets.erase(client);
        }
        activeClients.fetch_sub(1);
        })) throw std::runtime_error("native web worker pool is at capacity");
        } catch (...) {
            {
                std::lock_guard<std::mutex> lock(clientGuard);
                clientSockets.erase(client);
            }
            ::close(client);
            activeClients.fetch_sub(1);
            throw;
        }
    }
    ::close(server);
    {
        std::lock_guard<std::mutex> lock(clientGuard);
        for (const int client : clientSockets) ::shutdown(client,SHUT_RDWR);
    }
    clientWorkers.shutdown();
#endif
}
#endif
