#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#if !defined(_WIN32)
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace fs = std::filesystem;
namespace {
constexpr size_t max_message = 1024 * 1024;
constexpr size_t max_file = 1024 * 1024;

std::string env(const char *name) { const char *v = std::getenv(name); return v ? v : ""; }

std::string json_escape(std::string_view value) {
  std::string out; out.reserve(value.size() + 8);
  for (unsigned char c : value) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 32) {
          const char *hex = "0123456789abcdef";
          out += "\\u00";
          out += hex[c >> 4];
          out += hex[c & 15];
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out;
}

std::string json_string(std::string_view value) { return "\"" + json_escape(value) + "\""; }

std::optional<std::string> field(std::string_view json, std::string_view name) {
  const std::string needle = "\"" + std::string(name) + "\"";
  size_t p = json.find(needle); if (p == std::string_view::npos) return std::nullopt;
  p = json.find(':', p + needle.size()); if (p == std::string_view::npos) return std::nullopt;
  ++p; while (p < json.size() && (json[p] == ' ' || json[p] == '\n' || json[p] == '\r' || json[p] == '\t')) ++p;
  if (p >= json.size() || json[p] != '"') return std::nullopt;
  ++p; std::string out;
  while (p < json.size()) { const char c = json[p++]; if (c == '"') return out; if (c == '\\' && p < json.size()) { const char e = json[p++]; switch (e) { case 'n': out += '\n'; break; case 'r': out += '\r'; break; case 't': out += '\t'; break; default: out += e; } } else out += c; }
  return std::nullopt;
}

std::string id_value(std::string_view json) {
  const std::string needle = "\"id\""; size_t p = json.find(needle); if (p == std::string_view::npos) return "null";
  p = json.find(':', p + needle.size()); if (p == std::string_view::npos) return "null"; ++p; while (p < json.size() && std::isspace(static_cast<unsigned char>(json[p]))) ++p;
  if (p < json.size() && json[p] == '"') { auto s = field(json, "id"); return s ? json_string(*s) : "null"; }
  const size_t end = json.find_first_of(",}", p); return std::string(json.substr(p, end == std::string_view::npos ? json.size() - p : end - p));
}

fs::path workspace() { const auto configured = env("NOQERI_MCP_WORKSPACE"); return fs::weakly_canonical(configured.empty() ? fs::current_path() : fs::path(configured)); }
std::vector<fs::path> sdk_roots() {
  std::vector<fs::path> roots{workspace()};
  const auto configured = env("NOQERI_ROOT");
  if (!configured.empty()) roots.emplace_back(fs::weakly_canonical(configured));
  roots.emplace_back(fs::weakly_canonical(fs::current_path()));
  std::vector<fs::path> unique;
  for (const auto &root : roots) {
    if (std::find(unique.begin(), unique.end(), root) == unique.end()) unique.push_back(root);
  }
  return unique;
}
bool within(const fs::path &root, const fs::path &candidate) { const auto r = root.lexically_normal().generic_string(); const auto c = candidate.lexically_normal().generic_string(); return c == r || (c.size() > r.size() && c.rfind(r + "/", 0) == 0); }
std::optional<fs::path> safe_path(const std::string &relative, bool allow_missing) {
  if (relative.empty() || relative.size() > 4096 || relative[0] == '/' || relative.find('\0') != std::string::npos) return std::nullopt;
  fs::path root = workspace(); fs::path candidate = root / fs::path(relative);
  if (relative == "." || relative.find("..") != std::string::npos) {
    for (const auto &part : fs::path(relative)) {
      if (part == "..") return std::nullopt;
    }
  }
  std::error_code ec; const auto resolved = allow_missing ? fs::weakly_canonical(candidate, ec) : fs::canonical(candidate, ec); if (ec || !within(root, resolved)) return std::nullopt; return resolved;
}

std::string tool_list() {
  return R"([{"name":"noqeri.project_scaffold","description":"Create a bounded Noqeri application or web project in the selected workspace.","inputSchema":{"type":"object","properties":{"path":{"type":"string"},"kind":{"type":"string","enum":["app","web"]}},"required":["path"]}},
{"name":"noqeri.file_write","description":"Write one source file inside the selected workspace; parent directories are created and existing files are not overwritten unless overwrite is true.","inputSchema":{"type":"object","properties":{"path":{"type":"string"},"content":{"type":"string"},"overwrite":{"type":"boolean"}},"required":["path","content"]}},
{"name":"noqeri.compiler_check","description":"Run the Noqeri compiler check command on a workspace file and return its diagnostics.","inputSchema":{"type":"object","properties":{"path":{"type":"string"}},"required":["path"]}},
{"name":"noqeri.compiler_build","description":"Run the bounded Noqeri build command on a workspace source file.","inputSchema":{"type":"object","properties":{"path":{"type":"string"}},"required":["path"]}},
{"name":"noqeri.syntax_reference","description":"Return the current supported syntax and safety guidance for generating Noqeri source.","inputSchema":{"type":"object"}},
{"name":"noqeri.libraries_list","description":"List bundled Noqeri standard-library and framework modules available to an agent.","inputSchema":{"type":"object"}},
{"name":"noqeri.docs_search","description":"Search bounded Noqeri documentation and library sources by keyword.","inputSchema":{"type":"object","properties":{"query":{"type":"string"}},"required":["query"]}},
{"name":"noqeri.capabilities","description":"Report working, partial, and proposed Noqeri capabilities without overstating support.","inputSchema":{"type":"object"}},
{"name":"noqeri.rev_record","description":"Run a Noqeri program under REV record mode and emit a .nqrev trace (plus optional .nqrev.json and .nqrev.lock).","inputSchema":{"type":"object","properties":{"path":{"type":"string"},"out":{"type":"string"},"json":{"type":"string"},"lock":{"type":"string"}},"required":["path"]}},
{"name":"noqeri.rev_replay","description":"Replay a recorded .nqrev trace offline with zero live side effects.","inputSchema":{"type":"object","properties":{"trace":{"type":"string"},"program":{"type":"string"}},"required":["trace"]}},
{"name":"noqeri.rev_verify","description":"Verify a .nqrev trace integrity, optional lock file, and emit a .nqproof verification artifact.","inputSchema":{"type":"object","properties":{"trace":{"type":"string"},"program":{"type":"string"},"proof":{"type":"string"},"lock":{"type":"string"}},"required":["trace"]}},
{"name":"noqeri.rev_inspect","description":"Inspect a .nqrev trace timeline, causal parents, and event hashes.","inputSchema":{"type":"object","properties":{"trace":{"type":"string"},"json":{"type":"boolean"}},"required":["trace"]}},
{"name":"noqeri.rev_diff","description":"Diff two .nqrev traces and report the exact first divergence point and causal parent.","inputSchema":{"type":"object","properties":{"trace_a":{"type":"string"},"trace_b":{"type":"string"}},"required":["trace_a","trace_b"]}},
{"name":"noqeri.rev_fork","description":"Fork a .nqrev trace at a specific event sequence into a new .nqrev file.","inputSchema":{"type":"object","properties":{"trace":{"type":"string"},"event":{"type":"string"},"out":{"type":"string"}},"required":["trace","event","out"]}},
{"name":"noqeri.rev_effect_schema","description":"Extract declared effect schemas from a Noqeri source file into a .nqeffect artifact.","inputSchema":{"type":"object","properties":{"path":{"type":"string"},"out":{"type":"string"}},"required":["path"]}},
{"name":"noqeri.rev_explain_divergence","description":"Replay a trace against a program and return structured divergence explanation and remediation guidance.","inputSchema":{"type":"object","properties":{"trace":{"type":"string"},"program":{"type":"string"}},"required":["trace","program"]}}])";
}

std::string capabilities() { return R"({"working":["Noqeri syntax checking","native compiler build","workspace-confined file operations","standard-library source discovery","native web REST routes","MCP stdio framing","REV record/replay/verify/inspect/diff/fork/effect-schema MCP tools"],"partial":["Stage-2 language parity","cross-platform native AOT","PostgREST/Redis/TLS integration tests","full Prowl relay parity"],"proposed":["remote streamable HTTP MCP","automatic package installation","unrestricted shell execution","full self-hosted compiler"]})"; }

std::string syntax_reference() { return R"({"version":"0.1.6","style":"readable systems programming","rules":["Prefer explicit types on public functions.","Use checked bounds and ownership-aware APIs.","Declare external effects with effect Name { op(...) -> T } and uses clauses.","Use revObserve(effectId, input, result) or std/rev for custom replayable steps.","Use @abi(\"C\") extern function only for reviewed native boundaries."],"examples":{"function":"function add(a: int, b: int): int { return a + b }","effect":"effect AI { complete(model: string, prompt: string) -> string }\nfunction ask(p: string) -> string uses AI { return aiComplete(\"local\", p) }","web":"api get \"/hello\" { json { message: \"Hello from Noqeri!\" } }","record":"record User { id: i64, name: string }"}})"; }

std::string libraries() {
  std::vector<std::string> names; std::error_code ec;
  for (const auto &root : sdk_roots()) {
    const fs::path lib = root / "Lib";
    if (!fs::exists(lib, ec)) continue;
    for (const auto &entry : fs::recursive_directory_iterator(lib, ec)) {
      if (ec || !entry.is_regular_file(ec) || entry.path().extension() != ".noqeri") continue;
      auto rel = fs::relative(entry.path(), lib, ec).generic_string();
      if (!ec && rel.size() < 512) names.push_back(rel);
      if (names.size() >= 2000) break;
    }
    if (names.size() >= 2000) break;
  }
  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());
  std::string out = "["; for (size_t i = 0; i < names.size(); ++i) { if (i) out += ","; out += json_string(names[i]); } return out + "]";
}

std::string docs_search(const std::string &query) {
  if (query.empty() || query.size() > 256) return R"({"error":"query must be 1..256 bytes"})";
  const fs::path root = workspace(); std::vector<std::string> hits; std::error_code ec;
  for (const auto &sdk_root : sdk_roots()) for (const auto &base : {sdk_root / "Doc", sdk_root / "Lib", sdk_root / "MCP"}) {
    if (!fs::exists(base, ec)) continue;
    for (const auto &entry : fs::recursive_directory_iterator(base, ec)) {
      if (ec || !entry.is_regular_file(ec)) continue;
      const auto ext = entry.path().extension().string();
      if (ext != ".md" && ext != ".noqeri" && ext != ".json") continue;
      std::ifstream in(entry.path()); std::string line; size_t lineNo = 0; while (std::getline(in, line) && lineNo < 2000) { ++lineNo; if (line.find(query) != std::string::npos) { std::error_code relEc; auto rel = fs::relative(entry.path(), root, relEc).generic_string(); hits.push_back("{" + std::string("\"path\":") + json_string(rel) + ",\"line\":" + std::to_string(lineNo) + ",\"text\":" + json_string(line.substr(0, 512)) + "}"); if (hits.size() >= 100) break; } } if (hits.size() >= 100) break;
    }
  }
  std::string out = "["; for (size_t i = 0; i < hits.size(); ++i) { if (i) out += ","; out += hits[i]; } return out + "]";
}

std::string scaffold(const std::string &relative, const std::string &kind) {
  auto path = safe_path(relative, true);
  if (!path) return R"({"error":"unsafe workspace path"})";
  std::error_code ec;
  fs::create_directories(*path, ec);
  if (ec) return R"({"error":"cannot create project directory"})";
  const auto main = *path / "main.noqeri";
  if (fs::exists(main)) return R"({"error":"project already exists"})";
  std::ofstream out(main);
  if (!out) return R"({"error":"cannot create main.noqeri"})";
  if (kind == "web") out << "api get \"/health\" { json { status: \"ok\", service: \"noqeri-app\" } }\n";
  else out << "function main(): int { return 0 }\nprint(main())\n";
  std::ofstream manifest(*path / "project.nqon");
  manifest << "name = " << json_string(path->filename().string())
           << "\nversion = \"0.1.0\"\nedition = \"2026\"\nentry = \"main.noqeri\"\nprofile = \""
           << (kind == "web" ? "web" : "app") << "\"\n";
  return "{\"path\":" + json_string(fs::relative(*path, workspace(), ec).generic_string()) + ",\"entry\":\"main.noqeri\",\"kind\":" + json_string(kind) + "}";
}

std::string write_file(const std::string &relative, const std::string &content, bool overwrite) {
  if (content.size() > max_file) return R"({"error":"file exceeds 1 MiB"})";
  auto path = safe_path(relative, true); if (!path) return R"({"error":"unsafe workspace path"})";
  std::error_code ec; fs::create_directories(path->parent_path(), ec); if (ec) return R"({"error":"cannot create parent directory"})";
  if (fs::exists(*path) && !overwrite) return R"({"error":"file exists; set overwrite true"})";
  std::ofstream out(*path, std::ios::binary); if (!out) return R"({"error":"cannot open file"})";
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  return "{\"written\":" + json_string(relative) + ",\"bytes\":" + std::to_string(content.size()) + "}";
}

#if !defined(_WIN32)
std::string run_compiler_args(const std::vector<std::string> &args, int *out_code = nullptr) {
  fs::path compiler = env("NOQERI_COMPILER");
  if (compiler.empty()) {
    const auto root = env("NOQERI_ROOT");
    compiler = root.empty() ? fs::current_path() / "build" / "noqeri" : fs::path(root) / "build" / "noqeri";
  }
  if (!fs::exists(compiler)) {
    if (out_code) *out_code = 127;
    return R"({"error":"Noqeri compiler not found; set NOQERI_COMPILER"})";
  }
  int pipefd[2];
  if (pipe(pipefd) != 0) return R"({"error":"cannot create compiler pipe"})";
  const pid_t pid = fork();
  if (pid == 0) {
    dup2(pipefd[1], STDOUT_FILENO);
    dup2(pipefd[1], STDERR_FILENO);
    close(pipefd[0]);
    close(pipefd[1]);
    std::vector<char *> argv;
    argv.push_back(const_cast<char *>(compiler.c_str()));
    for (const auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    execv(compiler.c_str(), argv.data());
    _exit(127);
  }
  close(pipefd[1]);
  int status = 0;
  bool finished = false;
  for (int i = 0; i < 600; ++i) {
    const pid_t result = waitpid(pid, &status, WNOHANG);
    if (result == pid) { finished = true; break; }
    if (result < 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  if (!finished) { kill(pid, SIGKILL); waitpid(pid, &status, 0); }
  std::string output;
  char buffer[4096];
  ssize_t n;
  while ((n = read(pipefd[0], buffer, sizeof(buffer))) > 0 && output.size() < max_file) {
    output.append(buffer, static_cast<size_t>(n));
  }
  close(pipefd[0]);
  const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 124;
  if (out_code) *out_code = code;
  return "{\"exit_code\":" + std::to_string(code) + ",\"output\":" + json_string(output) + "}";
}
std::string run_compiler(const std::string &relative, const char *command) {
  auto source = safe_path(relative, false);
  if (!source || source->extension() != ".noqeri") return R"({"error":"source must be a safe existing .noqeri file"})";
  return run_compiler_args({command, source->string()});
}
#else
std::string quote_win_arg(const std::string &arg) {
  if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) return arg;
  std::string out = "\"";
  for (size_t i = 0; i < arg.size(); ++i) {
    size_t backslashes = 0;
    while (i < arg.size() && arg[i] == '\\') { ++backslashes; ++i; }
    if (i == arg.size()) {
      out.append(backslashes * 2, '\\');
      break;
    } else if (arg[i] == '"') {
      out.append(backslashes * 2 + 1, '\\');
      out.push_back('"');
    } else {
      out.append(backslashes, '\\');
      out.push_back(arg[i]);
    }
  }
  out.push_back('"');
  return out;
}
std::string run_compiler_args(const std::vector<std::string> &args, int *out_code = nullptr) {
  fs::path compiler = env("NOQERI_COMPILER");
  if (compiler.empty()) {
    const auto root = env("NOQERI_ROOT");
    const fs::path base = root.empty() ? fs::current_path() : fs::path(root);
    compiler = base / "build" / "Release" / "noqeri.exe";
    if (!fs::exists(compiler)) compiler = base / "build" / "noqeri.exe";
  }
  if (!fs::exists(compiler)) {
    if (out_code) *out_code = 127;
    return R"({"error":"Noqeri compiler not found; set NOQERI_COMPILER"})";
  }
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE hRead = nullptr, hWrite = nullptr;
  if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return R"({"error":"cannot create compiler pipe"})";
  SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOA si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = hWrite;
  si.hStdError = hWrite;
  si.hStdInput = INVALID_HANDLE_VALUE;
  PROCESS_INFORMATION pi{};
  std::string cmd = quote_win_arg(compiler.string());
  for (const auto &a : args) { cmd.push_back(' '); cmd += quote_win_arg(a); }
  std::vector<char> cmdBuf(cmd.begin(), cmd.end());
  cmdBuf.push_back('\0');
  BOOL ok = CreateProcessA(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
  CloseHandle(hWrite);
  if (!ok) {
    CloseHandle(hRead);
    if (out_code) *out_code = 127;
    return R"({"error":"failed to launch Noqeri compiler process"})";
  }
  std::string output;
  char buffer[4096];
  DWORD nRead = 0;
  while (ReadFile(hRead, buffer, sizeof(buffer), &nRead, nullptr) && nRead > 0) {
    if (output.size() < max_file) {
      const size_t take = std::min<size_t>(static_cast<size_t>(nRead), max_file - output.size());
      output.append(buffer, take);
    }
  }
  CloseHandle(hRead);
  DWORD waitRes = WaitForSingleObject(pi.hProcess, 6000);
  int code = 124;
  if (waitRes == WAIT_TIMEOUT) {
    TerminateProcess(pi.hProcess, 124);
    WaitForSingleObject(pi.hProcess, 1000);
  } else {
    DWORD exitCode = 1;
    if (GetExitCodeProcess(pi.hProcess, &exitCode)) code = static_cast<int>(exitCode);
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (out_code) *out_code = code;
  return "{\"exit_code\":" + std::to_string(code) + ",\"output\":" + json_string(output) + "}";
}
std::string run_compiler(const std::string &relative, const char *command) {
  auto source = safe_path(relative, false);
  if (!source || source->extension() != ".noqeri") return R"({"error":"source must be a safe existing .noqeri file"})";
  return run_compiler_args({command, source->string()});
}
#endif

std::string call_tool(std::string_view request) {
  const auto name = field(request, "name"); if (!name) return R"({"error":"missing tool name"})";
  if (*name == "noqeri.capabilities") return capabilities();
  if (*name == "noqeri.syntax_reference") return syntax_reference();
  if (*name == "noqeri.libraries_list") return libraries();
  if (*name == "noqeri.docs_search") return docs_search(field(request, "query").value_or(""));
  if (*name == "noqeri.project_scaffold") return scaffold(field(request, "path").value_or(""), field(request, "kind").value_or("app"));
  if (*name == "noqeri.file_write") return write_file(field(request, "path").value_or(""), field(request, "content").value_or(""), request.find("\"overwrite\":true") != std::string_view::npos);
  if (*name == "noqeri.compiler_check") return run_compiler(field(request, "path").value_or(""), "check");
  if (*name == "noqeri.compiler_build") return run_compiler(field(request, "path").value_or(""), "build");

  if (*name == "noqeri.rev_record") {
    auto src = safe_path(field(request, "path").value_or(""), false);
    if (!src || src->extension() != ".noqeri") return R"({"error":"path must be a safe existing .noqeri file"})";
    auto out = safe_path(field(request, "out").value_or("run.nqrev"), true);
    if (!out) return R"({"error":"unsafe out path"})";
    std::error_code ec; fs::create_directories(out->parent_path(), ec);
    std::vector<std::string> args = {"rev", "record", src->string(), "--out", out->string()};
    if (auto j = field(request, "json"); j && !j->empty()) {
      auto jp = safe_path(*j, true); if (!jp) return R"({"error":"unsafe json path"})";
      args.push_back("--json"); args.push_back(jp->string());
    }
    if (auto l = field(request, "lock"); l && !l->empty()) {
      auto lp = safe_path(*l, true); if (!lp) return R"({"error":"unsafe lock path"})";
      args.push_back("--lock"); args.push_back(lp->string());
    }
    return run_compiler_args(args);
  }
  if (*name == "noqeri.rev_replay") {
    auto trace = safe_path(field(request, "trace").value_or(""), false);
    if (!trace) return R"({"error":"trace must be a safe existing .nqrev file"})";
    std::vector<std::string> args = {"rev", "replay", trace->string()};
    if (auto p = field(request, "program"); p && !p->empty()) {
      auto pp = safe_path(*p, false); if (!pp) return R"({"error":"unsafe or missing program path"})";
      args.push_back("--program"); args.push_back(pp->string());
    }
    return run_compiler_args(args);
  }
  if (*name == "noqeri.rev_verify") {
    auto trace = safe_path(field(request, "trace").value_or(""), false);
    if (!trace) return R"({"error":"trace must be a safe existing .nqrev file"})";
    std::vector<std::string> args = {"rev", "verify", trace->string()};
    if (auto p = field(request, "program"); p && !p->empty()) {
      auto pp = safe_path(*p, false); if (!pp) return R"({"error":"unsafe or missing program path"})";
      args.push_back("--program"); args.push_back(pp->string());
    }
    if (auto pr = field(request, "proof"); pr && !pr->empty()) {
      auto prp = safe_path(*pr, true); if (!prp) return R"({"error":"unsafe proof path"})";
      args.push_back("--proof"); args.push_back(prp->string());
    }
    if (auto lk = field(request, "lock"); lk && !lk->empty()) {
      auto lkp = safe_path(*lk, false); if (!lkp) return R"({"error":"unsafe or missing lock path"})";
      args.push_back("--lock"); args.push_back(lkp->string());
    }
    return run_compiler_args(args);
  }
  if (*name == "noqeri.rev_inspect") {
    auto trace = safe_path(field(request, "trace").value_or(""), false);
    if (!trace) return R"({"error":"trace must be a safe existing .nqrev file"})";
    std::vector<std::string> args = {"rev", "inspect", trace->string()};
    if (request.find("\"json\":true") != std::string_view::npos) args.push_back("--json");
    return run_compiler_args(args);
  }
  if (*name == "noqeri.rev_diff") {
    auto ta = safe_path(field(request, "trace_a").value_or(""), false);
    auto tb = safe_path(field(request, "trace_b").value_or(""), false);
    if (!ta || !tb) return R"({"error":"trace_a and trace_b must be safe existing .nqrev files"})";
    return run_compiler_args({"rev", "diff", ta->string(), tb->string()});
  }
  if (*name == "noqeri.rev_fork") {
    auto trace = safe_path(field(request, "trace").value_or(""), false);
    auto out = safe_path(field(request, "out").value_or("forked.nqrev"), true);
    const auto ev = field(request, "event").value_or("1");
    if (!trace || !out) return R"({"error":"unsafe trace or out path"})";
    return run_compiler_args({"rev", "fork", trace->string(), "--event", ev, "--out", out->string()});
  }
  if (*name == "noqeri.rev_effect_schema") {
    auto src = safe_path(field(request, "path").value_or(""), false);
    auto out = safe_path(field(request, "out").value_or("effects.nqeffect"), true);
    if (!src || !out) return R"({"error":"unsafe path or out"})";
    return run_compiler_args({"rev", "effect-schema", src->string(), "--out", out->string()});
  }
  if (*name == "noqeri.rev_explain_divergence") {
    auto trace = safe_path(field(request, "trace").value_or(""), false);
    auto prog = safe_path(field(request, "program").value_or(""), false);
    if (!trace || !prog) return R"({"error":"trace and program must be safe existing files"})";
    int code = 0;
    const std::string res = run_compiler_args({"rev", "replay", trace->string(), "--program", prog->string()}, &code);
    const bool diverged = (code != 0);
    return "{\"diverged\":" + std::string(diverged ? "true" : "false") +
           ",\"replay\":" + res +
           ",\"remediation\":" + json_string(diverged
               ? "Replay diverged from recorded trace. Inspect the mismatched sequence and parent event, then either fix the program logic or fork the trace from the parent event via noqeri.rev_fork."
               : "No divergence detected; replay matched the recorded trace.") + "}";
  }
  return R"({"error":"unknown tool"})";
}

void respond(const std::string &id, const std::string &result, bool error = false) {
  const std::string body = "{\"jsonrpc\":\"2.0\",\"id\":" + id + (error ? ",\"error\":{\"code\":-32602,\"message\":" + json_string(result) + "}}" : ",\"result\":" + result + "}");
  std::cout << "Content-Length: " << body.size() << "\r\n\r\n" << body << std::flush;
}

bool read_message(std::string &payload) {
  std::string headers; char c; while (headers.size() < 8192 && std::cin.get(c)) { headers += c; if (headers.size() >= 4 && headers.substr(headers.size() - 4) == "\r\n\r\n") break; }
  if (headers.empty()) return false;
  const auto marker = headers.find("Content-Length:"); if (marker == std::string::npos) return false;
  const auto start = headers.find_first_of("0123456789", marker); if (start == std::string::npos) return false;
  const auto length = std::stoul(headers.substr(start)); if (length == 0 || length > max_message) return false;
  payload.resize(length); std::cin.read(payload.data(), static_cast<std::streamsize>(length)); return std::cin.good();
}
}

int main() {
#if defined(_WIN32)
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  std::string request;
  while (read_message(request)) {
    const auto method = field(request, "method"); const auto id = id_value(request);
    if (!method) { respond(id, "invalid request", true); continue; }
    if (*method == "initialize") respond(id, R"({"protocolVersion":"2025-06-18","capabilities":{"tools":{},"resources":{}},"serverInfo":{"name":"noqeri-mcp","version":"0.1.6.1"}})");
    else if (*method == "notifications/initialized") {}
    else if (*method == "ping") respond(id, "{}");
    else if (*method == "tools/list") respond(id, "{\"tools\":" + tool_list() + "}");
    else if (*method == "resources/list") respond(id, R"({"resources":[{"uri":"noqeri://syntax/reference","name":"Noqeri syntax reference","mimeType":"application/json"},{"uri":"noqeri://libraries/standard","name":"Noqeri standard libraries","mimeType":"application/json"},{"uri":"noqeri://capabilities","name":"Noqeri capability matrix","mimeType":"application/json"}]})");
    else if (*method == "resources/read") { const auto uri = field(request, "uri").value_or(""); if (uri == "noqeri://syntax/reference") respond(id, "{\"contents\":[{\"uri\":\"noqeri://syntax/reference\",\"mimeType\":\"application/json\",\"text\":" + json_string(syntax_reference()) + "}]}"); else if (uri == "noqeri://libraries/standard") respond(id, "{\"contents\":[{\"uri\":\"noqeri://libraries/standard\",\"mimeType\":\"application/json\",\"text\":" + json_string(libraries()) + "}]}"); else if (uri == "noqeri://capabilities") respond(id, "{\"contents\":[{\"uri\":\"noqeri://capabilities\",\"mimeType\":\"application/json\",\"text\":" + json_string(capabilities()) + "}]}"); else respond(id, "unknown resource", true); }
    else if (*method == "tools/call") respond(id, "{\"content\":[{\"type\":\"text\",\"text\":" + json_string(call_tool(request)) + "}]}");
    else respond(id, "method not found", true);
  }
  return 0;
}
