#!/usr/bin/env python3
"""Prove the native static and SSR toolchain runs with no Node executable on PATH."""
import http.client
import gzip
import hashlib
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

compiler=Path(sys.argv[1]).resolve()
native=Path(sys.argv[2]).resolve()
static=Path(sys.argv[3]).resolve()
actions=Path(sys.argv[4]).resolve()
environment=dict(os.environ)
environment["PATH"]="/noqeri-no-node-or-external-tools"
environment["NOQERI_WEB_BIN"]=str(native)
with tempfile.TemporaryDirectory(prefix="noqeri-node-free-") as folder:
    root=Path(folder)
    result=subprocess.run([str(compiler),"web","build",str(static),str(root/"site")],
      capture_output=True,text=True,env=environment,timeout=30)
    assert result.returncode==0,(result.stdout,result.stderr)
    assert (root/"site"/"index.html").is_file()
    assert not list((root/"site").rglob("*.js"))
    assert not list((root/"site").rglob("*.mjs"))
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    # Exercise the actual static server, including negotiated gzip and validation.
    site=root/"site"
    raw=b"body { color: red; }\n"*200
    (site/"cache-test.css").write_bytes(raw)
    (site/"cache-test.css.gz").write_bytes(gzip.compress(raw))
    (site/"module.wasm").write_bytes(b"\x00asm\x01\x00\x00\x00")
    immutable=site/"__noqeri"/"immutable"
    immutable.mkdir(parents=True,exist_ok=True)
    digest=hashlib.sha256(raw).hexdigest()
    (immutable/(digest+".css")).write_bytes(raw)
    (immutable/("0"*64+".css")).write_bytes(raw)
    preview=subprocess.Popen([str(native),"serve",str(site),str(port)],env=environment,
      stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    def get(path,headers=None,method="GET"):
        conn=http.client.HTTPConnection("127.0.0.1",port,timeout=2)
        try:
            conn.request(method,path,headers=headers or {})
            response=conn.getresponse()
            return response.status,dict((k.lower(),v) for k,v in response.getheaders()),response.read()
        finally:
            conn.close()
    try:
        for _ in range(80):
            if preview.poll() is not None:
                raise AssertionError(preview.stderr.read().decode())
            try:
                status,headers,body=get("/cache-test.css",{"Accept-Encoding":"gzip"})
                break
            except OSError:
                time.sleep(.05)
        else:
            raise AssertionError("static preview did not start")
        assert status==200 and headers["content-encoding"]=="gzip"
        assert gzip.decompress(body)==raw and headers["vary"]=="Accept-Encoding"
        assert headers["cache-control"]=="public, no-cache"
        tag=headers["etag"]
        status,headers,body=get("/cache-test.css",{"Accept-Encoding":"gzip","If-None-Match":tag})
        assert status==304 and not body and headers["etag"]==tag
        status,headers,body=get("/cache-test.css",{"Accept-Encoding":"gzip;q=0"})
        assert status==200 and "content-encoding" not in headers and body==raw
        assert headers["etag"]!=tag
        status,headers,body=get("/__noqeri/immutable/"+digest+".css")
        assert status==200 and headers["cache-control"]=="public, max-age=31536000, immutable" and body==raw
        status,headers,body=get("/__noqeri/immutable/"+"0"*64+".css")
        assert status==200 and headers["cache-control"]=="public, no-cache"
        status,headers,body=get("/module.wasm")
        assert status==200 and headers["content-type"]=="application/wasm" and body.startswith(b"\x00asm")
        status,headers,body=get("/cache-test.css",method="HEAD")
        assert status==200 and not body and int(headers["content-length"])==len(raw)
        conn=http.client.HTTPConnection("127.0.0.1",port,timeout=2)
        try:
            conn.request("GET","/cache-test.css")
            res=conn.getresponse();assert res.status==200 and res.getheader("Connection")=="keep-alive"
            assert res.read()==raw
            first=conn.sock
            conn.request("GET","/module.wasm",headers={"Connection":"close"})
            res=conn.getresponse();assert res.status==200 and res.read().startswith(b"\x00asm")
            assert res.getheader("Connection")=="close" and first is not None
        finally:conn.close()
        with socket.create_connection(("127.0.0.1",port),timeout=2) as rawsock:
            rawsock.sendall(b"GET /cache-test.css HTTP/1.1\r\nHost: localhost\r\nContent-Length: 1\r\n\r\nx")
            assert b"400 Bad Request" in rawsock.recv(4096)
    finally:
        preview.terminate()
        try:
            preview.communicate(timeout=4)
        except subprocess.TimeoutExpired:
            preview.kill()
            preview.communicate()
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    environment["NOQERI_WEB_REACTIVE"]="1"
    server=subprocess.Popen([str(compiler),"web","serve-app",str(actions),str(port),
      str(root/"state.nqkv")],env=environment,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    try:
        for _ in range(80):
            if server.poll() is not None:
                raise AssertionError(server.stderr.read().decode())
            try:
                connection=http.client.HTTPConnection("127.0.0.1",port,timeout=2)
                connection.request("GET","/")
                response=connection.getresponse()
                data=response.read()
                connection.close()
                if response.status==200:
                    assert b"Noqeri native interactive web" in data
                    break
            except OSError:
                time.sleep(.05)
        else:
            raise AssertionError("native web server did not start")
    finally:
        server.terminate()
        try:
            server.communicate(timeout=4)
        except subprocess.TimeoutExpired:
            server.kill()
            server.communicate()
print("PASS: Noqeri static build and interactive SSR start with Node.js absent from PATH")
