#!/usr/bin/env python3
"""Local-only protocol fixture for ecosystem provider integration tests."""
import http.server
import pathlib
import socketserver
import ssl
import sys
import threading

class TCP(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

class UDP(socketserver.ThreadingUDPServer):
    allow_reuse_address = True
    daemon_threads = True

class Echo(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(10)
        while True:
            try:
                data = self.request.recv(8192)
                if not data:
                    return
                self.request.sendall(data)
            except (OSError, ssl.SSLError):
                return

class Datagram(socketserver.BaseRequestHandler):
    def handle(self):
        data, sock = self.request
        sock.sendto(data, self.client_address)

class HTTP(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def respond(self, body):
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
    def do_GET(self):
        self.respond(b"hello")
    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        if n < 0 or n > 65536:
            self.send_error(413)
            return
        self.respond(self.rfile.read(n))
    def log_message(self, *args):
        pass

ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(sys.argv[1], sys.argv[2])
servers = [
    TCP(("127.0.0.1",18081),Echo),
    UDP(("127.0.0.1",18082),Datagram),
    TCP(("127.0.0.1",18083),Echo),
    http.server.ThreadingHTTPServer(("127.0.0.1",18084),HTTP),
    http.server.ThreadingHTTPServer(("127.0.0.1",18085),HTTP),
]
for i in (2,4):
    servers[i].socket = ctx.wrap_socket(servers[i].socket, server_side=True)
for server in servers:
    threading.Thread(target=server.serve_forever,daemon=True).start()
pathlib.Path(sys.argv[3]).touch()
threading.Event().wait()
