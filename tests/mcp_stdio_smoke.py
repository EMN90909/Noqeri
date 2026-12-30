#!/usr/bin/env python3
"""Protocol and safety smoke test for the native Noqeri MCP server."""

import json
import os
import pathlib
import subprocess
import sys
import tempfile


def send(proc, request):
    payload = json.dumps(request, separators=(",", ":")).encode()
    proc.stdin.write(f"Content-Length: {len(payload)}\r\n\r\n".encode() + payload)
    proc.stdin.flush()
    headers = b""
    while not headers.endswith(b"\r\n\r\n"):
        byte = proc.stdout.read(1)
        if not byte:
            raise RuntimeError("MCP server closed stdout")
        headers += byte
        if len(headers) > 8192:
            raise RuntimeError("MCP response headers too large")
    length = int(next(line.split(b":", 1)[1] for line in headers.splitlines() if line.lower().startswith(b"content-length:")))
    response = json.loads(proc.stdout.read(length))
    if response.get("jsonrpc") != "2.0":
        raise AssertionError(f"MCP response has wrong JSON-RPC version: {response}")
    if "result" not in response and "error" not in response:
        raise AssertionError(f"MCP response has neither result nor error: {response}")
    if "result" in response and "error" in response:
        raise AssertionError(f"MCP response contains both result and error: {response}")
    return response


def main():
    binary = pathlib.Path(sys.argv[1]).resolve()
    source_root = pathlib.Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="noqeri-mcp-") as temp:
        env = os.environ.copy()
        env["NOQERI_MCP_WORKSPACE"] = temp
        if "NOQERI_COMPILER" not in env:
            for name in (("noqeri.exe", "noqeri-cpp-oracle.exe") if os.name == "nt" else ("noqeri", "noqeri-cpp-oracle")):
                candidate = binary.parent / name
                if candidate.exists():
                    env["NOQERI_COMPILER"] = str(candidate)
                    break
        proc = subprocess.Popen([str(binary), *sys.argv[3:]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        try:
            initialize = send(proc, {"jsonrpc": "2.0", "id": 1, "method": "initialize"})["result"]
            assert initialize["serverInfo"]["name"] == "noqeri-mcp"
            assert initialize["serverInfo"]["version"] == "0.1.6.1"
            tools = send(proc, {"jsonrpc": "2.0", "id": 2, "method": "tools/list"})["result"]["tools"]
            tool_names = {tool["name"] for tool in tools}
            assert {
                "noqeri.project_scaffold", "noqeri.file_write", "noqeri.compiler_check",
                "noqeri.libraries_list", "noqeri.syntax_reference",
                "noqeri.rev_record", "noqeri.rev_replay", "noqeri.rev_verify",
                "noqeri.rev_inspect", "noqeri.rev_diff", "noqeri.rev_fork",
                "noqeri.rev_effect_schema", "noqeri.rev_explain_divergence"
            } <= tool_names
            resources = send(proc, {"jsonrpc": "2.0", "id": 3, "method": "resources/list"})["result"]["resources"]
            assert any(item["uri"] == "noqeri://libraries/standard" for item in resources)
            capabilities = send(proc, {"jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": {"name": "noqeri.capabilities", "arguments": {}}})
            assert "workspace-confined file operations" in json.loads(capabilities["result"]["content"][0]["text"])["working"]
            scaffold = send(proc, {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {"name": "noqeri.project_scaffold", "arguments": {"path": "demo", "kind": "web"}}})
            assert json.loads(scaffold["result"]["content"][0]["text"])["kind"] == "web"
            write = send(proc, {"jsonrpc": "2.0", "id": 6, "method": "tools/call", "params": {"name": "noqeri.file_write", "arguments": {"path": "demo/README.md", "content": "# Demo\n"}}})
            assert json.loads(write["result"]["content"][0]["text"])["bytes"] == 7
            assert (pathlib.Path(temp) / "demo" / "main.noqeri").exists()
            assert (pathlib.Path(temp) / "demo" / "project.nqon").exists()
            outside = send(proc, {"jsonrpc": "2.0", "id": 7, "method": "tools/call", "params": {"name": "noqeri.file_write", "arguments": {"path": "../escape", "content": "no"}}})
            assert "unsafe workspace path" in outside["result"]["content"][0]["text"]
            docs = send(proc, {"jsonrpc": "2.0", "id": 8, "method": "tools/call", "params": {"name": "noqeri.docs_search", "arguments": {"query": "Noqeri"}}})
            assert isinstance(json.loads(docs["result"]["content"][0]["text"]), list)

            # Full REV + MCP agent workflow
            agent_src = (
                "effect AI { complete(model: string, prompt: string) -> string }\n"
                "effect MCP { callTool(server: string, tool: string, arguments: string) -> string }\n"
                "function run_agent() -> string uses AI, MCP {\n"
                "  let c = mcpCall(\"noqeri-mcp\", \"noqeri.compiler_check\", \"agent.noqeri\")\n"
                "  return aiComplete(\"local\", c)\n"
                "}\n"
                "print(run_agent())\n"
            )
            w2 = send(proc, {"jsonrpc": "2.0", "id": 9, "method": "tools/call", "params": {"name": "noqeri.file_write", "arguments": {"path": "demo/agent.noqeri", "content": agent_src, "overwrite": True}}})
            assert json.loads(w2["result"]["content"][0]["text"])["written"] == "demo/agent.noqeri"

            chk = json.loads(send(proc, {"jsonrpc": "2.0", "id": 10, "method": "tools/call", "params": {"name": "noqeri.compiler_check", "arguments": {"path": "demo/agent.noqeri"}}})["result"]["content"][0]["text"])
            assert chk["exit_code"] == 0

            rec = json.loads(send(proc, {"jsonrpc": "2.0", "id": 11, "method": "tools/call", "params": {"name": "noqeri.rev_record", "arguments": {"path": "demo/agent.noqeri", "out": "demo/agent.nqrev", "json": "demo/agent.nqrev.json", "lock": "demo/agent.nqrev.lock"}}})["result"]["content"][0]["text"])
            assert rec["exit_code"] == 0

            rep = json.loads(send(proc, {"jsonrpc": "2.0", "id": 12, "method": "tools/call", "params": {"name": "noqeri.rev_replay", "arguments": {"trace": "demo/agent.nqrev", "program": "demo/agent.noqeri"}}})["result"]["content"][0]["text"])
            assert rep["exit_code"] == 0

            ver = json.loads(send(proc, {"jsonrpc": "2.0", "id": 13, "method": "tools/call", "params": {"name": "noqeri.rev_verify", "arguments": {"trace": "demo/agent.nqrev", "program": "demo/agent.noqeri", "proof": "demo/agent.nqproof", "lock": "demo/agent.nqrev.lock"}}})["result"]["content"][0]["text"])
            assert ver["exit_code"] == 0
            assert (pathlib.Path(temp) / "demo" / "agent.nqproof").exists()

            insp = json.loads(send(proc, {"jsonrpc": "2.0", "id": 14, "method": "tools/call", "params": {"name": "noqeri.rev_inspect", "arguments": {"trace": "demo/agent.nqrev", "json": True}}})["result"]["content"][0]["text"])
            assert insp["exit_code"] == 0
            assert json.loads(insp["output"])["event_count"] == 2

            frk = json.loads(send(proc, {"jsonrpc": "2.0", "id": 15, "method": "tools/call", "params": {"name": "noqeri.rev_fork", "arguments": {"trace": "demo/agent.nqrev", "event": "1", "out": "demo/fork.nqrev"}}})["result"]["content"][0]["text"])
            assert frk["exit_code"] == 0

            dff = json.loads(send(proc, {"jsonrpc": "2.0", "id": 16, "method": "tools/call", "params": {"name": "noqeri.rev_diff", "arguments": {"trace_a": "demo/agent.nqrev", "trace_b": "demo/fork.nqrev"}}})["result"]["content"][0]["text"])
            assert dff["exit_code"] == 1

            sch = json.loads(send(proc, {"jsonrpc": "2.0", "id": 17, "method": "tools/call", "params": {"name": "noqeri.rev_effect_schema", "arguments": {"path": "demo/agent.noqeri", "out": "demo/agent.nqeffect"}}})["result"]["content"][0]["text"])
            assert sch["exit_code"] == 0
            assert (pathlib.Path(temp) / "demo" / "agent.nqeffect").exists()

            mut_src = agent_src.replace("return aiComplete(\"local\", c)", "return aiComplete(\"local\", \"mutated\")")
            send(proc, {"jsonrpc": "2.0", "id": 18, "method": "tools/call", "params": {"name": "noqeri.file_write", "arguments": {"path": "demo/agent_bad.noqeri", "content": mut_src, "overwrite": True}}})
            exp = json.loads(send(proc, {"jsonrpc": "2.0", "id": 19, "method": "tools/call", "params": {"name": "noqeri.rev_explain_divergence", "arguments": {"trace": "demo/agent.nqrev", "program": "demo/agent_bad.noqeri"}}})["result"]["content"][0]["text"])
            assert exp["diverged"] is True
            assert "remediation" in exp
            assert source_root.exists()
        finally:
            proc.stdin.close()
            proc.wait(timeout=3)


if __name__ == "__main__":
    main()
