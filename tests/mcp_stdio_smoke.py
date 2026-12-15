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
    return json.loads(proc.stdout.read(length))


def main():
    binary = pathlib.Path(sys.argv[1]).resolve()
    source_root = pathlib.Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="noqeri-mcp-") as temp:
        env = os.environ.copy()
        env["NOQERI_MCP_WORKSPACE"] = temp
        proc = subprocess.Popen([str(binary), *sys.argv[3:]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        try:
            assert send(proc, {"jsonrpc": "2.0", "id": 1, "method": "initialize"})["result"]["serverInfo"]["name"] == "noqeri-mcp"
            tools = send(proc, {"jsonrpc": "2.0", "id": 2, "method": "tools/list"})["result"]["tools"]
            tool_names = {tool["name"] for tool in tools}
            assert {"noqeri.project_scaffold", "noqeri.file_write", "noqeri.compiler_check", "noqeri.libraries_list", "noqeri.syntax_reference"} <= tool_names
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
            assert source_root.exists()
        finally:
            proc.stdin.close()
            proc.wait(timeout=3)


if __name__ == "__main__":
    main()
