#!/usr/bin/env python3
"""Execute actual TLS/Nginx ingress to two private native SQLite workers."""
from concurrent.futures import ThreadPoolExecutor
import http.client
import os
from pathlib import Path
import re
import socket
import ssl
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlencode

binary=Path(sys.argv[1]).resolve()
project=Path(sys.argv[2]).resolve()
nginx=sys.argv[3] if len(sys.argv)>3 else "nginx"
def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1",0));return s.getsockname()[1]
with tempfile.TemporaryDirectory(prefix="nq-nginx-tls-") as td:
    root=Path(td); ports=[free_port(),free_port()]; public_port=free_port()
    authority=f"app.example.test:{public_port}"; origin="https://"+authority
    policy=root/"acl";policy.write_text("BOTH / NQ_TLS_WRITER\nGET / NQ_TLS_VIEWER\n")
    writer="w"*40;viewer="v"*40
    env=dict(os.environ,NOQERI_WEB_SESSION_SQLITE=str(root/"sessions.sqlite"),
             NOQERI_WEB_PUBLIC_ORIGIN=origin,NOQERI_WEB_REQUIRE_ORIGIN="1",
             NOQERI_WEB_AUTHZ_FILE=str(policy),NOQERI_WEB_AUTHZ_DEFAULT_DENY="1",
             NQ_TLS_WRITER=writer,NQ_TLS_VIEWER=viewer)
    cert=root/"cert.pem";key=root/"key.pem"
    subprocess.run(["openssl","req","-x509","-newkey","rsa:2048","-nodes",
                    "-keyout",str(key),"-out",str(cert),"-days","1",
                    "-subj","/CN=app.example.test","-addext","subjectAltName=DNS:app.example.test,IP:127.0.0.1"],
                   check=True,capture_output=True)
    context=ssl.create_default_context(cafile=str(cert))
    context.minimum_version=ssl.TLSVersion.TLSv1_2
    conf=root/"nginx.conf"
    conf.write_text(f"""
daemon off;
master_process off;
pid {root}/nginx.pid;
error_log {root}/nginx-error.log;
events {{ worker_connections 128; }}
http {{
    log_format back '$status $upstream_addr';
    access_log {root}/nginx-access.log back;
    client_body_temp_path {root}/body;
    proxy_temp_path {root}/proxy;
    fastcgi_temp_path {root}/fastcgi;
    uwsgi_temp_path {root}/uwsgi;
    scgi_temp_path {root}/scgi;
    limit_req_zone $binary_remote_addr zone=req:1m rate=100r/s;
    limit_req_zone $binary_remote_addr zone=slow:1m rate=1r/s;
    limit_conn_zone $binary_remote_addr zone=conn:1m;
    upstream noqeri_backend {{ server 127.0.0.1:{ports[0]}; server 127.0.0.1:{ports[1]}; }}
    server {{
        listen 127.0.0.1:{public_port} ssl;
        server_name app.example.test;
        ssl_certificate {cert};
        ssl_certificate_key {key};
        ssl_protocols TLSv1.2 TLSv1.3;
        ssl_session_tickets off;
        client_max_body_size 4k;
        client_header_timeout 5s;
        client_body_timeout 5s;
        limit_req zone=req burst=25 nodelay;
        limit_req_status 429;
        limit_conn conn 8;
        limit_conn_status 429;
        add_header Strict-Transport-Security "max-age=31536000" always;
        location = /throttle {{
            limit_req zone=slow burst=1 nodelay;
            proxy_pass http://noqeri_backend/healthz;
            proxy_set_header Host $http_host;
        }}
        location / {{
            proxy_pass http://noqeri_backend;
            proxy_http_version 1.1;
            proxy_set_header Host $http_host;
            proxy_set_header Connection "close";
            proxy_set_header X-Forwarded-Proto "https";
            proxy_set_header X-Forwarded-For $remote_addr;
            proxy_request_buffering on;
            proxy_buffering on;
            proxy_connect_timeout 2s;
            proxy_read_timeout 10s;
        }}
    }}
}}
""")
    workers=[];proxy=None
    def request(method="GET",path="/",token=writer,cookie=None,body=None,host=authority,request_origin=None,extra=None):
        c=http.client.HTTPSConnection("127.0.0.1",public_port,context=context,timeout=10)
        headers={"Host":host}
        if token:headers["Authorization"]="Bearer "+token
        if cookie:headers["Cookie"]=cookie
        if request_origin is not None:headers["Origin"]=request_origin
        if body is not None:headers["Content-Type"]="application/x-www-form-urlencoded"
        if extra:headers.update(extra)
        try:
            c.request(method,path,body,headers)
            res=c.getresponse()
            return res.status,dict(res.getheaders()),res.read().decode()
        finally:c.close()
    try:
        for port in ports:
            p=subprocess.Popen([str(binary),"serve-app",str(project),str(port),str(root/f"state-{port}.nqkv")],
                               env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
            workers.append(p)
            for _ in range(100):
                if p.poll() is not None:raise AssertionError(p.stderr.read().decode())
                try:
                    with socket.create_connection(("127.0.0.1",port),timeout=0.3):break
                except OSError:time.sleep(.05)
            else:raise AssertionError("native worker failed to start")
        subprocess.run([nginx,"-p",str(root),"-c",str(conf),"-t"],check=True,capture_output=True)
        proxy=subprocess.Popen([nginx,"-p",str(root),"-c",str(conf)],stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
        for _ in range(100):
            if proxy.poll() is not None:raise AssertionError(proxy.stderr.read().decode())
            try:
                if request(path="/healthz",token=None)[0]==200:break
            except OSError:time.sleep(.05)
        else:raise AssertionError("TLS ingress failed")
        assert request(token=None)[0]==403
        assert request(host="evil.example.test")[0]==400
        assert request(path="/healthz",host="evil.example.test",token=None)[0]==400
        assert request("POST",path="/healthz",token=None,body="x=1",request_origin=origin)[0]==405
        status,h,body=request()
        assert status==200 and "Clicks: 0" in body
        assert "Strict-Transport-Security" in h
        assert "Secure" in h["Set-Cookie"] and "HttpOnly" in h["Set-Cookie"] and "SameSite=Strict" in h["Set-Cookie"]
        cookie=h["Set-Cookie"].split(";",1)[0]
        csrf=re.search(r'name="_nq_csrf" value="([^"]+)"',body)[1]
        action=re.search(r'name="_nq_action" value="([^"]+)"',body)[1]
        payload=urlencode({"_nq_csrf":csrf,"_nq_action":action})
        assert request("POST",cookie=cookie,body=payload)[0] in (400,403)
        assert request("POST",cookie=cookie,body=payload,request_origin="https://evil.example.test",
                       extra={"X-Forwarded-Host":authority,"X-Forwarded-Proto":"https"})[0]==403
        assert request("POST",token=viewer,cookie=cookie,body=payload,request_origin=origin)[0]==403
        with ThreadPoolExecutor(max_workers=2) as ex:
            statuses=list(ex.map(lambda _:request("POST",cookie=cookie,body=payload,request_origin=origin)[0],range(2)))
        assert sorted(statuses)==[303,403],statuses
        assert "Clicks: 1" in request(cookie=cookie)[2]
        assert request("POST",cookie=cookie,body="x"*4097,request_origin=origin)[0]==413
        with socket.create_connection(("127.0.0.1",public_port),timeout=5) as raw:
            with context.wrap_socket(raw,server_hostname="app.example.test") as tls:
                tls.settimeout(5)
                tls.sendall(f"POST / HTTP/1.1\r\nHost: {authority}\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n0\r\n\r\n".encode())
                line=tls.recv(4096).split(b"\r\n",1)[0]
                assert b"400" in line,line
        # Exercise actual ingress load shedding, not only policy syntax.
        with ThreadPoolExecutor(max_workers=8) as ex:
            burst=list(ex.map(lambda _:request(path="/throttle",token=None)[0],range(12)))
        assert 200 in burst and 429 in burst and all(x in (200,429) for x in burst),burst
        time.sleep(1.2)
        assert request(path="/throttle",token=None)[0]==200
        # Proxy access logs prove that both native workers actually received traffic.
        for _ in range(5):assert request(cookie=cookie)[0]==200
        log=(root/"nginx-access.log").read_text()
        assert all(f"127.0.0.1:{p}" in log for p in ports),log
        print("PASS actual TLS ingress, Nginx two-worker SQLite replay protection, ACL, Origin, framing, body limits and rate shedding")
    finally:
        for p in ([proxy] if proxy else [])+workers:
            p.terminate()
            try:p.communicate(timeout=6)
            except subprocess.TimeoutExpired:p.kill();p.communicate()
