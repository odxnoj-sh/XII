#!/usr/bin/env python3
"""cpkg on x86_64: parallel downloads over kept connections and redirects, and what a bad one leaves behind."""
import http.server
from pathlib import Path
import re
import ssl
import subprocess
import sys
import tempfile
import threading
import zlib
from guest import Guest

ROOT = Path(__file__).resolve().parent.parent
NAMES = [f"pack{letter}" for letter in "abcdefghijklmnop"]
files, faults, connections = {}, {}, []
held, release = threading.Event(), threading.Event()


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        super().setup()
        connections.append(self.server)

    def log_message(self, *_):
        pass

    def do_GET(self):
        name = self.path.rpartition("/")[2]
        fault = faults.get(name)
        if self.server.assets:
            self.send_response(302)
            self.send_header("Location", f"{'http' if fault == 'plain' else 'https'}://assets.test:{self.server.assets}/{name}")
            self.send_header("Content-Length", "5")
            self.end_headers()
            self.wfile.write(b"moved")
            return
        data = files[name]
        if fault == "hold":
            held.set()
            release.wait(20)
        if fault == "damaged":
            data = data[:-1] + bytes((data[-1] ^ 1,))
        if fault == "long":
            data += b"x"
        self.send_response(404 if fault == "missing" else 200)
        self.send_header("Content-Length", str(len(data) + (fault == "short")))
        self.end_headers()
        self.wfile.write(data)
        self.close_connection = fault == "short"


def run(*command):
    return subprocess.run([str(word) for word in command], check=True, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout


def main():
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        run("openssl", "genrsa", "-out", d / "key", "2048")
        run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", d / "tls", "-out", d / "cert", "-subj", "/CN=repo.test",
            "-days", "2", "-addext", "subjectAltName=DNS:repo.test,DNS:assets.test")
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(d / "cert", d / "tls")

        def serve(assets, secure=True):
            server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
            server.assets, server.handle_error = assets, lambda *_: None
            if secure:
                server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
            threading.Thread(target=server.serve_forever, daemon=True).start()
            return server.server_port

        url = f"https://repo.test:{serve(serve(0))}"
        plain = serve(0, False)

        def build(name, version, deps="-"):
            return run(sys.executable, ROOT / "tools/cpkg.py", "build", "--name", name, "--version", version, "--license", "MIT", "--description",
                       "Test", "--deps", deps, "--url", url, "--notice", ROOT / "LICENSE", "--binary", ROOT / "build/amd64/echo.elf", "--output", d).decode()

        def publish(records, sequence):
            (d / "records").write_text("".join(records))
            run(sys.executable, ROOT / "tools/cpkg.py", "sign", "test", sequence, d / "records", d / "key", d / "index")
            files.update({path.name: path.read_bytes() for path in (d / "index", *d.glob("*.cpkg"))})

        first = [build(name, "1.0.0", "packa>=1.0.0" if name == "packb" else "-") for name in NAMES]
        asset = {name: record.strip().rpartition("/")[2] for name, record in zip(NAMES, first)}
        publish(first + [f"big|1.0.0|1|any|0|-|MIT|Test|268435455|{'0' * 64}|{'0' * 64}|{url}/big.cpkg\n"], 1)
        files["ca.der"] = run("openssl", "x509", "-in", d / "cert", "-outform", "DER")
        files["key"] = bytes.fromhex(run("openssl", "rsa", "-in", d / "key", "-modulus", "-noout").decode().strip().split("=")[1])
        files["zeros"] = zlib.compress(bytes(40 << 20))
        files["repos.conf"] = f"on|test|{url}/index|test|10.0.2.2\n".encode()
        with Guest("-cdrom", ROOT / "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-nic", "user,model=e1000") as guest:
            guest.wait("ifconfig ether0", "lease bound")
            for name, path in (("ca.der", "/etc/ca.der"), ("key", "/etc/cpkg/keys/test"), ("repos.conf", "/etc/cpkg/repos.conf")):
                guest.cmd(f"httpget -o {path} http://10.0.2.2:{plain}/{name}; chmod 644 {path}")

            def cpkg(command, status=0):
                out = guest.cmd(f"cpkg {command}; echo status $?")
                assert f"status {status}\n" in out, out
                return out

            def installed():
                return re.findall(r"^(pack\w) (\S+) ([MA])$", cpkg("installed"), re.M)

            assert guest.cmd(f"httpget -o /tmp/zeros http://10.0.2.2:{plain}/zeros; mz d /tmp/zeros - | wc -c").split()[0] == str(40 << 20)
            assert "17 packages" in cpkg("update")
            for fault, message in (("damaged", "asset hash or size mismatch"), ("long", "download failed"), ("short", "asset hash or size mismatch|download failed"),
                                   ("missing", "HTTP status 404"), ("plain", "insecure redirect")):
                faults[asset["packf"]] = fault
                assert re.search(message, cpkg("install " + " ".join(NAMES), 1)), fault
                assert not installed() and "pack" not in guest.cmd("ls /usr/local/bin"), fault
                assert asset["packf"][:32] not in guest.cmd("ls -A /var/cache/cpkg"), fault
                cpkg("clean")
            faults[asset["packf"]] = "hold"
            guest.proc.stdin.write(f"cpkg install {' '.join(NAMES)}\n".encode())
            guest.proc.stdin.flush()
            assert held.wait(20)
            guest.proc.stdin.write(b"\x03")
            guest.proc.stdin.flush()
            guest.until(b"# ")
            release.set()
            faults.clear()
            assert not installed()

            cpkg("clean")
            assert guest.cmd("ls -A /var/cache/cpkg") == "# "
            connections.clear()
            out = cpkg("install packb " + " ".join(NAMES[2:]))
            assert "16 packages 100%" in out and len(connections) <= 12, (out, len(connections))
            assert sorted(installed()) == [(name, "1.0.0-1", "A" if name == "packa" else "M") for name in NAMES]
            assert guest.cmd("packp works") == "works\n# "
            cpkg("verify")

            assert "package is required" in cpkg("remove packc packa", 1) and len(installed()) == 16
            assert "not installed" in cpkg("remove packc nothing", 1) and len(installed()) == 16
            cpkg("remove packa packb packc")
            assert len(installed()) == 13

            publish(first + [build(name, "1.1.0") for name in NAMES[4:]], 2)
            cpkg("update")
            faults[next(line for line in (d / "records").read_text().splitlines() if line.startswith("packg|1.1.0")).rpartition("/")[2]] = "damaged"
            cpkg("upgrade", 1)
            assert {version for _, version, _ in installed()} == {"1.0.0-1"}
            faults.clear()
            cpkg("upgrade")
            assert sorted(installed()) == [("packd", "1.0.0-1", "M"), *((name, "1.1.0-1", "M") for name in NAMES[4:])]
            cpkg("rollback packe")
            assert ("packe", "1.0.0-1", "M") in installed()
            cpkg("verify")
            cpkg("remove " + " ".join(NAMES[3:]))
            assert not installed() and guest.cmd("ls /usr/local/bin") == "# "
    print("cpkg downloads in parallel, follows redirects and keeps bad packages out: PASS")


main()
