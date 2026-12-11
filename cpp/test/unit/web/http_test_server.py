"""CTest 本地 HTTP/HTTPS fixture；随机端口、临时证书，结束后回收线程及文件。"""
import http.server
import os
import pathlib
import ssl
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    attempts = {}

    def log_message(self, *_):
        pass

    def handle_request(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        path = urllib.parse.urlsplit(self.path).path
        status = 200
        if path == "/slow":
            time.sleep(0.12)
        if path == "/retry":
            count = self.attempts.get(self.path, 0)
            self.attempts[self.path] = count + 1
            status = 503 if count == 0 else 200
        elif path == "/missing":
            status = 404
        elif path == "/redirect":
            status = 302
        response = body if body else (self.command + " " + self.path).encode()
        if path == "/broken":
            self.wfile.write(b"invalid HTTP response\r\n\r\n")
            self.close_connection = True
            return
        self.send_response(status)
        self.send_header("Content-Length", str(len(response)))
        self.send_header("Connection", "close")
        self.send_header("Set-Cookie", "a=1; Path=/")
        self.send_header("Set-Cookie", "b=2; Path=/")
        self.send_header("x-content-type", self.headers.get("Content-Type", ""))
        self.send_header("x-test", self.headers.get("X-Test", ""))
        if status == 302:
            self.send_header("Location", "/devices")
        self.end_headers()
        if self.command != "HEAD":
            try:
                self.wfile.write(response)
            except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                pass

    do_GET = do_POST = do_PUT = do_PATCH = do_DELETE = do_HEAD = do_OPTIONS = handle_request


class Ipv6Server(http.server.ThreadingHTTPServer):
    address_family = socket.AF_INET6

    def server_bind(self):
        self.socket.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 1)
        super().server_bind()


def main():
    with tempfile.TemporaryDirectory(prefix="m1104-http-") as directory:
        root = pathlib.Path(directory)
        cert, key = root / "cert.pem", root / "key.pem"
        subprocess.run([sys.argv[1], "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-keyout", str(key), "-out", str(cert), "-days", "2",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost"],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        servers = [http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler),
                   Ipv6Server(("::1", 0), Handler)]
        servers.append(http.server.ThreadingHTTPServer(("127.0.0.1", servers[1].server_port), Handler))
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(str(cert), str(key))
        for server in servers[1:]:
            server.socket = context.wrap_socket(server.socket, server_side=True)
        bad_cert, bad_key = root / "bad-cert.pem", root / "bad-key.pem"
        subprocess.run([sys.argv[1], "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-keyout", str(bad_key), "-out", str(bad_cert), "-days", "2",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:wrong-host.invalid"],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        bad_context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        bad_context.load_cert_chain(str(bad_cert), str(bad_key))
        servers.append(Ipv6Server(("::1", 0), Handler))
        servers.append(http.server.ThreadingHTTPServer(("127.0.0.1", servers[3].server_port), Handler))
        for server in servers[3:]:
            server.socket = bad_context.wrap_socket(server.socket, server_side=True)
        threads = [threading.Thread(target=s.serve_forever, daemon=True) for s in servers]
        for thread in threads:
            thread.start()
        env = dict(os.environ, M1104_HTTP_ORIGIN=f"http://127.0.0.1:{servers[0].server_port}",
                   M1104_HTTPS_ORIGIN=f"https://localhost:{servers[1].server_port}",
                   M1104_HTTPS_WRONG_HOST=f"https://127.0.0.1:{servers[1].server_port}",
                   M1104_HTTP_CA=str(cert),
                   M1104_HTTPS_BAD_SAN=f"https://localhost:{servers[3].server_port}",
                   M1104_HTTP_BAD_SAN_CA=str(bad_cert))
        try:
            result = subprocess.run(sys.argv[2:], env=env, timeout=45)
        finally:
            for server in servers:
                server.shutdown()
                server.server_close()
            for thread in threads:
                thread.join()
        return result.returncode


if __name__ == "__main__":
    sys.exit(main())
