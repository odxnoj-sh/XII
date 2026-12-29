#!/usr/bin/env python3
"""The persistent mode of httpsget against a local server: reuse, requests in a row, gzip, chunks, idle closes, damage and TLS with an early request."""
import gzip
import http.server
import os
from pathlib import Path
import socket
import ssl
import struct
import subprocess
import tempfile
import threading

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build/amd64"
TEXT = b"".join(b"line %d of a page\n" % i for i in range(20000))
connections = []


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        super().setup()
        connections.append(self.client_address)

    def log_message(self, *_):
        pass

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        reply = b"%s|%s|%s" % (self.headers["Cookie"].encode(), self.headers["Content-Type"].encode(), body)
        self.send_response(200)
        self.send_header("Content-Length", str(len(reply)))
        self.end_headers()
        self.wfile.write(reply)

    def do_GET(self):
        path, body = self.path, TEXT
        packed = path.startswith("/gzip")
        if packed:
            assert self.headers["Accept-Encoding"] == "gzip"
            plain = gzip.compress(TEXT, 9)
            body = b"\x1f\x8b\x08\x1e" + plain[4:10] + b"\x03\x00abc" + b"name\0" + b"note\0" + b"\x12\x34" + plain[10:]
            if path == "/gzip/cut":
                body = body[:5000]
            if path == "/gzip/bad":
                body = body[:3000] + b"\xff" * 3000 + body[6000:]
        self.send_response(404 if path == "/missing" else 204 if path == "/empty" else 200)
        if packed:
            self.send_header("Content-Encoding", "gzip")
        if path in ("/chunked", "/gzip/chunked"):
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for i in range(0, len(body), 777):
                part = body[i:i + 777]
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n")
            return
        if path == "/last":
            self.send_header("Connection", "close")
        if path == "/unbounded":
            self.close_connection = True
        elif path != "/empty":
            self.send_header("Content-Length", str(len(body) + (10 if path == "/short" else 0)))
        self.end_headers()
        if path != "/empty":
            self.wfile.write(body)
        if path in ("/short", "/idle"):
            self.close_connection = True
        if path == "/last":
            self.wfile.flush()
            self.connection.shutdown(socket.SHUT_WR)
            while self.connection.recv(4096):
                pass


class Fetcher:
    def __init__(self, exe, ca=ROOT / "root/etc/ca.der", *options):
        self.proc = subprocess.Popen([exe, "-C", ca, *options, "-k"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def get(self, url, *lines, body=b""):
        self.ask(url, *lines, body=body)
        return self.answer()

    def ask(self, url, *lines, body=b""):
        self.proc.stdin.write("\n".join((url, *lines, "", "")).encode() + body)
        self.proc.stdin.flush()

    def answer(self):
        data = b""
        while True:
            size, = struct.unpack("<i", self.proc.stdout.read(4))
            if size <= 0:
                break
            data += self.proc.stdout.read(size)
        if size:
            return self.proc.stdout.read(-size).decode()
        head, body = data.split(b"\r\n\r\n", 1)
        return int(head.split()[1]), body


class Relay:
    """Passes TLS records on, notes the types the client sends before the server is ready, and may refuse an early request."""

    def __init__(self, port):
        self.port, self.refuse, self.early = port, False, []
        self.listener = socket.create_server(("127.0.0.1", 0))
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            client, _ = self.listener.accept()
            server = socket.create_connection(("127.0.0.1", self.port))
            state = {"ready": False}
            for a, b, mine in ((client, server, True), (server, client, False)):
                threading.Thread(target=self.carry, args=(a, b, mine, state), daemon=True).start()

    def carry(self, a, b, mine, state):
        source = a.makefile("rb")
        try:
            while len(head := source.read(5)) == 5:
                if mine and not state["ready"]:
                    self.early.append(head[0])
                    if head[0] == 23 and self.refuse:
                        break
                state["ready"] |= not mine and head[0] == 20
                b.sendall(head + source.read(int.from_bytes(head[3:])))
        except OSError:
            pass
        for end in (a, b):
            try:
                end.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass


def tls(exe, tmp):
    for name, host in (("good", "repo.test"), ("other", "other.test")):
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", tmp / f"{name}.key", "-out", tmp / f"{name}.pem", "-subj", f"/CN={host}",
                        "-days", "2", "-addext", f"subjectAltName=DNS:{host}"], check=True, capture_output=True)
        subprocess.run(["openssl", "x509", "-in", tmp / f"{name}.pem", "-outform", "DER", "-out", tmp / f"{name}.der"], check=True)
    relays = {}
    for name in ("good", "other"):
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        server.daemon_threads, server.handle_error = True, lambda *_: None
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.maximum_version = ssl.TLSVersion.TLSv1_2
        context.load_cert_chain(tmp / f"{name}.pem", tmp / f"{name}.key")
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        relays[name] = Relay(server.server_port)
    good = relays["good"]
    site = f"https://repo.test:{good.listener.getsockname()[1]}"
    web = Fetcher(exe, tmp / "good.der", "-a", "127.0.0.1")
    before = len(connections)
    assert web.get(site + "/plain") == (200, TEXT)
    assert good.early == [22, 22, 20, 22, 23], good.early
    for _ in range(6):
        web.ask(site + "/gzip")
    assert all(web.answer() == (200, TEXT) for _ in range(6)) and len(connections) == before + 1
    good.early.clear()
    assert web.get(site + "/form", "Cookie: a=b", "Content-Type: text/plain", "Content-Length: 3", body=b"abc") == (200, b"a=b|text/plain|abc")
    assert 23 not in good.early
    good.refuse = True
    web = Fetcher(exe, tmp / "good.der", "-a", "127.0.0.1")
    good.early.clear()
    assert web.get(site + "/plain") == (200, TEXT)
    assert good.early.count(23) == 1, good.early
    assert web.get(site + "/idle") == web.get(site + "/gzip") == (200, TEXT)
    assert good.early.count(23) == 1, good.early
    good.refuse = False
    good.early.clear()
    assert "not trusted" in Fetcher(exe, tmp / "other.der", "-a", "127.0.0.1").get(site + "/plain")
    assert 23 not in good.early, good.early
    other = relays["other"]
    wrong = Fetcher(exe, tmp / "other.der", "-a", "127.0.0.1").get(f"https://repo.test:{other.listener.getsockname()[1]}/plain")
    assert "hostname mismatch" in wrong and 23 not in other.early, (wrong, other.early)


def main():
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    site = f"http://127.0.0.1:{server.server_port}"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "httpsget"
        sources = [str(p) for p in (BUILD / "bearssl/src").rglob("*.c")]
        library = Path(tmp) / "bearssl.o"
        subprocess.run(["xargs", "-P", str(os.cpu_count() - 1), "-n", "8", "gcc", "-O1", "-w", "-c", "-I" + str(BUILD / "bearssl/inc"),
                        "-I" + str(BUILD / "bearssl/src"), "-DBR_USE_UNIX_TIME=1"], input="\n".join(sources), text=True, cwd=tmp, check=True)
        subprocess.run(["ld", "-r", "-o", library, *Path(tmp).glob("*.o")], check=True)
        subprocess.run(["gcc", "-g", "-O1", "-w", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-D_GNU_SOURCE",
                        "-DMINIZ_NO_ARCHIVE_APIS", "-DMINIZ_NO_STDIO", "-DMINIZ_NO_TIME", "-I" + str(BUILD / "bearssl/inc"), "-I" + str(BUILD / "miniz"),
                        *(BUILD / "miniz").glob("miniz*.c"), ROOT / "ports/bearssl/httpsget.c", library, "-o", exe], check=True)
        web = Fetcher(exe)
        for path in ("/plain", "/gzip", "/chunked", "/gzip/chunked", "/plain"):
            assert web.get(site + path) == (200, TEXT), path
        assert web.get(site + "/missing") == (404, TEXT)
        assert web.get(site + "/empty") == (204, b"")
        assert web.get(site + "/idle") == (200, TEXT)
        assert len(connections) == 1, connections
        assert web.get(site + "/plain") == (200, TEXT)
        assert len(connections) == 2, connections
        assert web.get(site + "/unbounded") == (200, TEXT)
        for path in ("/short", "/gzip/cut", "/gzip/bad"):
            assert isinstance(web.get(site + path), str), path
            assert web.get(site + "/gzip") == (200, TEXT)
        for url in ("http://127.0.0.1:1/", "https://127.0.0.1/", "ftp://x/", "http://", "http://a b/"):
            assert isinstance(web.get(url), str), url
        assert web.get(site + "/plain") == (200, TEXT)
        for size in (0, 5, 300000):
            sent, before = b"x" * size, len(connections)
            assert web.get(site + "/form", "Cookie: a=b; c=d", "Content-Type: text/plain", f"Content-Length: {size}", body=sent) == (
                200, b"a=b; c=d|text/plain|" + sent)
            assert len(connections) == before + 1
        assert web.get(site + "/plain") == (200, TEXT)
        before = len(connections)
        paths = ("/plain", "/gzip", "/missing", "/empty", "/chunked", "/gzip/chunked", "/plain", "/gzip") * 3
        for path in paths:
            web.ask(site + path)
        for path in paths:
            assert web.answer() == ((404, TEXT) if path == "/missing" else (204, b"") if path == "/empty" else (200, TEXT)), path
        assert len(connections) == before, connections
        for path in ("/last", "/plain", "/gzip/bad", "/gzip", "/plain", "/plain"):
            web.ask(site + path)
        web.ask(site + "/form", "Cookie: a=b", "Content-Type: text/plain", "Content-Length: 3", body=b"abc")
        web.ask(site + "/plain")
        web.ask("http://127.0.0.1:1/")
        web.ask(site + "/gzip")
        got = [web.answer() for _ in range(10)]
        assert isinstance(got[2], str) and isinstance(got[8], str)
        assert got[6] == (200, b"a=b|text/plain|abc")
        assert all(got[i] == (200, TEXT) for i in (0, 1, 3, 4, 5, 7, 9))
        tls(exe, Path(tmp))
        web.proc.stdin.close()
        assert web.proc.wait(10) == 0
        once = subprocess.run([exe, "-C", ROOT / "root/etc/ca.der", site + "/plain"], capture_output=True)
        assert once.returncode == 2 and not once.stdout
    print("httpsget keeps connections, unpacks gzip and reports damage: PASS")


main()
