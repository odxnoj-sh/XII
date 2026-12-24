#!/usr/bin/env python3
"""The persistent mode of httpsget against a local server: reuse, gzip, chunks, idle closes and damage."""
import gzip
import http.server
import os
from pathlib import Path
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
        if path == "/unbounded":
            self.close_connection = True
        elif path != "/empty":
            self.send_header("Content-Length", str(len(body) + (10 if path == "/short" else 0)))
        self.end_headers()
        if path != "/empty":
            self.wfile.write(body)
        if path in ("/short", "/idle"):
            self.close_connection = True


class Fetcher:
    def __init__(self, exe):
        self.proc = subprocess.Popen([exe, "-C", ROOT / "root/etc/ca.der", "-k"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def get(self, url, *lines, body=b""):
        self.proc.stdin.write("\n".join((url, *lines, "", "")).encode() + body)
        self.proc.stdin.flush()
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
        web.proc.stdin.close()
        assert web.proc.wait(10) == 0
        once = subprocess.run([exe, "-C", ROOT / "root/etc/ca.der", site + "/plain"], capture_output=True)
        assert once.returncode == 2 and not once.stdout
    print("httpsget keeps connections, unpacks gzip and reports damage: PASS")


main()
