#!/usr/bin/env python3
"""Work the files behind the 12 system calls by hand from the shell."""
from pathlib import Path
import http.server
import threading

from guest import Guest


class Page(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.end_headers()
        self.wfile.write(b"by hand\n")

    def log_message(self, *_):
        pass


def program(g):
    g.cmd("cat > /tmp/calls.c <<'EOF'", b"\n> ")
    for line in Path(__file__).with_name("calls.c").read_text().splitlines():
        g.cmd(line.replace("\t", " "), b"\n> ")
    g.cmd("EOF")
    assert g.cmd("cd /tmp; kcc calls.c -o calls && cp calls plain && chmod 4755 calls && ./plain") == "calls passed\n# "
    g.cmd("cd /")
    g.cmd(r"cp /bin/true /tmp/old; printf '\001' | dd of=/tmp/old bs=1 seek=8 conv=notrunc 2>/dev/null")
    assert "Exec format error" in g.cmd("nice /tmp/old"), "a program for the old calls was started"


def files(g):
    store = "echo {} > /dev/storectl; "
    assert g.cmd(store.format("mkdir 0750 /tmp/d") + "ls -ld /tmp/d").startswith("drwxr-x---")
    g.cmd(store.format("chmod 0701 /tmp/d") + store.format("chown 5 6 /tmp/d") + store.format("times 86400 0 86400 0 /tmp/d"))
    out = g.cmd("stat /tmp/d")
    assert "mtime 86400\n" in out and "uid 5\n" in out and "gid 6\n" in out, out
    assert "rwx-----x" in g.cmd("ls -ld /tmp/d")
    g.cmd(r"echo x > /tmp/a; printf 'rename /tmp/a\0/tmp/b' > /dev/storectl; printf 'symlink b\0/tmp/c' > /dev/storectl")
    assert g.cmd("readlink /tmp/c; cat /tmp/c") == "b\nx\n# "
    assert g.cmd(store.format("chmod 9 /tmp/b") + "echo $?") == "1\n# "
    assert g.cmd("chown 7:8 /tmp/b; ls -ln /tmp/b | tr -s ' ' | cut -d ' ' -f 3,4") == "7 8\n# "
    assert g.cmd("find / >/dev/null; cmp /kern/memory /kern/files >/dev/null; echo $?") == "1\n# "


def programs(g):
    g.cmd("sleep 100 &")
    text = g.cmd("cat /proc/$!/ctl")
    pid, parent, group, session = text.split("\n")[0].split()[1:]
    assert text.startswith("pid ") and "\nuid 0 0 0\n" in text and "\ncd /\n" in text, text
    assert "-rw-------" in g.cmd("ls -l /proc/$!/ctl")
    g.cmd("echo nice 7 > /proc/$!/ctl")
    assert "nice 7\n" in g.cmd("cat /proc/$!/ctl")
    assert g.cmd("echo cd /tmp > /proc/$!/ctl; echo $?").endswith("1\n# "), "one program moved another"
    g.cmd("echo kill 15 > /proc/$!/ctl; wait $!")
    assert g.cmd(f"cat /proc/{pid}/ctl; echo $?").endswith("1\n# ")
    assert "27\n" in g.cmd("echo umask 027 > /proc/$$/ctl; umask; echo umask 022 > /proc/$$/ctl")


def terminal(g):
    out = g.cmd("cat /dev/fd/0ctl")
    assert "name /dev/cons\n" in out and "\nterm " in out and "\nsize " in out, out
    assert g.cmd("echo old > /kern/hostname; hostname; echo xii > /kern/hostname; hostname") == "old\nxii\n# "
    assert g.cmd("exec 3</dev/null; echo cloexec 1 > /dev/fd/3ctl; exec 3<&-; echo $?") == "0\n# "


def network(g, port):
    g.cmd("exec 3<>/dev/dns; echo 10.0.2.2 >&3; read ip <&3; exec 3<&-")
    assert g.cmd("echo $ip") == "10.0.2.2\n# "
    g.cmd(f"exec 3<>/dev/tcp; echo connect $ip {port} > /dev/fd/3ctl")
    out = g.cmd("cat /dev/fd/3ctl 3<&3")
    assert f"\npeer 10.0.2.2 {port}\n" in out and "\nlocal 10.0.2.15 " in out, out
    g.cmd(r"printf 'GET / HTTP/1.0\r\n\r\n' >&3")
    assert "by hand\n" in g.cmd("cat <&3")
    g.cmd("exec 3<&-")


def main():
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Page)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with Guest("-cdrom", "dist/xii-amd64-dev.iso", "-boot", "d", "-monitor", "none", "-nic", "user,model=e1000") as g:
        files(g)
        programs(g)
        terminal(g)
        program(g)
        g.wait("ifconfig", "10.0.2.15")
        network(g, server.server_port)
    print("calls tests passed")


main()
