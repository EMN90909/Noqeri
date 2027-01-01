#!/usr/bin/env python3
"""Real same-host two-worker SQLite storage, bounded sessions and concurrent CSRF."""
from concurrent.futures import ThreadPoolExecutor
import http.client
import os
from pathlib import Path
import re
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlencode

binary=Path(sys.argv[1]).resolve()
project=Path(sys.argv[2]).resolve()
def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1",0));return s.getsockname()[1]
with tempfile.TemporaryDirectory(prefix="nq-sessions-security-") as tmp:
    root=Path(tmp); db=root/"session.sqlite"
    ports=[free_port(),free_port()]
    env=dict(os.environ,NOQERI_WEB_SESSION_SQLITE=str(db),NOQERI_WEB_SESSION_TTL_SECONDS="3",
             NOQERI_WEB_SESSION_MAX="4")
    def request(port,method="GET",cookie=None,payload=None,path="/"):
        c=http.client.HTTPConnection("127.0.0.1",port,timeout=10)
        h={}
        if cookie:h["Cookie"]=cookie
        if payload is not None:h["Content-Type"]="application/x-www-form-urlencoded"
        try:
            c.request(method,path,payload,h)
            r=c.getresponse();return r.status,dict(r.getheaders()),r.read().decode()
        finally:c.close()
    def start(port):
        p=subprocess.Popen([str(binary),"serve-app",str(project),str(port),str(root/"state.nqkv")],
                           env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
        for _ in range(120):
            if p.poll() is not None:raise AssertionError(p.stderr.read().decode())
            try:
                if request(port,path="/healthz")[0]==200:return p
            except OSError:time.sleep(.05)
        p.terminate();raise AssertionError("server startup")
    def new(port):
        status,headers,body=request(port)
        assert status==200,(status,body)
        return headers["Set-Cookie"].split(";",1)[0],body
    def sid(cookie):return cookie.split("=",1)[1]
    def updated(cookie):
        with sqlite3.connect(db) as con:
            return con.execute("select updated_at from nq_web_sessions where sid=?",(sid(cookie),)).fetchone()
    def payload(body):
        return urlencode({"_nq_csrf":re.search(r'name="_nq_csrf" value="([^"]+)"',body)[1],
                          "_nq_action":re.search(r'name="_nq_action" value="([^"]+)"',body)[1]})
    workers=[]
    try:
        workers=[start(p) for p in ports]
        cookie,body=new(ports[0])
        before=updated(cookie)
        time.sleep(2.1)
        assert request(ports[1],cookie=cookie)[0]==200
        after=updated(cookie)
        assert before and after and after[0]-before[0]>=2000,("millisecond idle touch not persisted",before,after)
        time.sleep(2.1)
        status,h,body=request(ports[0],cookie=cookie)
        assert status==200 and "Set-Cookie" not in h,("active session expired",status,h)
        # Near-boundary persisted age must remain valid across workers.
        # A fractional access is persisted, not skipped by a refresh throttle.
        with sqlite3.connect(db) as con:
            con.execute("update nq_web_sessions set updated_at=? where sid=?",(int(time.time()*1000)-2500,sid(cookie)))
        status,h,body=request(ports[1],cookie=cookie)
        assert status==200 and "Set-Cookie" not in h
        first_touch=updated(cookie)[0]
        time.sleep(.15)
        status,h,body=request(ports[0],cookie=cookie)
        assert status==200 and "Set-Cookie" not in h and updated(cookie)[0]>first_touch
        post=payload(body)
        with ThreadPoolExecutor(max_workers=2) as ex:
            results=list(ex.map(lambda p:request(p,"POST",cookie,post)[0],ports))
        assert sorted(results)==[303,403],results
        assert "Clicks: 1" in request(ports[1],cookie=cookie)[2]
        # A burst of new sessions across processes must be bounded and never
        # fail with deferred-transaction SQLITE_BUSY_SNAPSHOT.
        with ThreadPoolExecutor(max_workers=8) as ex:
            fresh=list(ex.map(lambda i:new(ports[i%2]),range(12)))
        assert len({x[0] for x in fresh})==12
        with sqlite3.connect(db) as con:
            count=con.execute("select count(*) from nq_web_sessions").fetchone()[0]
            live={row[0] for row in con.execute("select sid from nq_web_sessions")}
        assert count<=4,("unbounded persistent session count",count)
        # An evicted cookie cannot make an action mutation.
        evicted=next(x for x in fresh if sid(x[0]) not in live)
        assert request(ports[0],"POST",evicted[0],payload(evicted[1]))[0]==403
        stale,stale_body=new(ports[0])
        with sqlite3.connect(db) as con:
            con.execute("update nq_web_sessions set updated_at=? where sid=?",(int(time.time()*1000)-3100,sid(stale)))
        assert request(ports[1],"POST",stale,payload(stale_body))[0]==403
        legacy,_=new(ports[0])
    finally:
        for p in workers:
            p.terminate()
            try:p.communicate(timeout=6)
            except subprocess.TimeoutExpired:p.kill();p.communicate()
    # Previously persisted second-resolution rows are migrated atomically on
    # restart. The replacement preserves remaining idle lifetime.
    with sqlite3.connect(db) as con:
        con.execute("update nq_web_sessions set updated_at=? where sid=?",(int(time.time()),sid(legacy)))
    p=start(ports[0])
    try:
        assert updated(legacy)[0]>1000000000000
        status,h,_=request(ports[0],cookie=legacy)
        assert status==200 and "Set-Cookie" not in h
    finally:
        p.terminate();p.communicate(timeout=6)
    def rejected(path):
        bad=dict(env,NOQERI_WEB_SESSION_SQLITE=str(path))
        p=subprocess.run([str(binary),"serve-app",str(project),str(free_port()),str(root/"rejected.nqkv")],
                         env=bad,capture_output=True,text=True,timeout=4)
        assert p.returncode!=0,p
    bad=root/"public";bad.mkdir(mode=0o755)
    rejected(bad/"db.sqlite")
    badfile=root/"world.sqlite";badfile.write_bytes(b"");badfile.chmod(0o644);rejected(badfile)
    target=root/"owned.sqlite";target.write_bytes(b"");target.chmod(0o600)
    link=root/"hard.sqlite";os.link(target,link);rejected(link);link.unlink()
    link=root/"sym.sqlite";link.symlink_to(target);rejected(link)
    side=root/"side.sqlite";side.write_bytes(b"");side.chmod(0o600)
    (root/"side.sqlite-wal").symlink_to(target);rejected(side)
print("PASS shared SQLite idle refresh, simultaneous CSRF replay, bounded cross-worker sessions and private storage checks")
