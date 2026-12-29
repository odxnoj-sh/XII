#!/usr/bin/env python3
"""Save running programs with copycat, wake them again and feed the kernel broken saves."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import math
import shutil
import tempfile

from guest import Guest

HERE = Path(__file__).resolve().parent / "copycat"
IMAGE = "dist/xii-amd64-dev.img"


def boot(disk, cpus):
    return Guest("-drive", f"file={disk},format=raw,if=ide", "-monitor", "none", "-nic", "none", cpus=cpus)


def build(g, name):
    g.cmd("mkdir -p /home/t; cd /home/t")
    g.cmd(f"cat > {name}.c <<'EOF'", b"\n> ")
    for line in (HERE / f"{name}.c").read_text().splitlines():
        g.cmd(line, b"\n> ")
    g.cmd("EOF")
    assert g.cmd(f"kcc {name}.c -lm -o {name}; echo $?") == "0\n# "


def pids(g, name):
    return [line.split()[0] for line in g.cmd("ps").splitlines() if line.endswith(name)]


def life(disk):
    with boot(disk, 4) as g:
        build(g, "life")
        g.cmd("seq 1 120 > lines; ./life & sleep 1")
        pid = pids(g, "./life")[0]
        g.cmd(f"kill -USR1 {pid}; sleep 1")
        assert g.cmd(f"copycat {pid} cat; echo $?") == "0\n# "
        assert "rwx------" in g.cmd("ls -l cat")
        assert "busy" in g.cmd("./cat"), "a tree woke up while its process ids were taken"
        g.cmd("wait")
        whole = g.cmd("cat log")
        g.cmd("head -5 log > short; cp short log; sync")
    with boot(disk, 1) as g:
        out = g.cmd("cd /home/t; ./cat; echo $?; cat log").splitlines()
        assert out[0] == "0" and out[-2] == "end waiting 1 7", out[-3:]
        lines = out[6:-2]
        first = int(lines[0].split()[0])
        assert 10 < first < 100 and lines[-1].startswith("120 "), lines
        x = 1.0
        for n in range(1, 121):
            x = math.sqrt(x + n)
            want = f"{n} {n * (n + 1) // 2} {x:.9f} "
            if n >= first:
                assert lines[n - first] == f"{want}1 1 {n}", (want, lines[n - first])
            assert want in whole
        assert g.cmd("ps | grep life | grep -v grep; echo '#'") == "#\n# "


def busy(disk):
    with boot(disk, 8) as g:
        build(g, "busy")
        want = g.cmd("./busy 6000").split("\n")[0]
        g.cmd("./busy 6000 > sum & pid=$!")
        g.cmd("for i in 1 2 3 4 5 6; do copycat $pid s$i; done; wait")
        for i in range(1, 7):
            out = g.cmd(f": > sum; ./s{i}; cat sum")
            assert want in out, out
        g.cmd("rm s*; echo 'alice:x:1000:1000::/home/alice:/bin/sh' >> /etc/passwd; mkdir /home/alice; chown alice /home/alice")
        g.cmd("cp /bin/sleep /tmp/hidden; chmod 711 /tmp/hidden; sleep 300 & root=$!")
        out = g.cmd("su alice -c 'cd /home/alice; sleep 301 & a=$!; /tmp/hidden 302 & b=$!; sleep 1; copycat $a mine; echo $?; copycat $b hidden; "
                    "copycat '$root' root; copycat 1 init; ls; kill $a $b; ./mine & sleep 1; id; kill $!'")
        assert out.count("Permission denied") == 3 and out.startswith("0\n") and "mine\n" in out, out
        g.cmd("cp /bin/sleep setuid; chmod 4755 setuid")
        out = g.cmd("su alice -c './setuid 303 & sleep 1; copycat $! /home/alice/s; kill $!'")
        assert "Permission denied" in out, out
        assert "300" in g.cmd("ps")


def keep(disk):
    want = "locks 1 0 1 0\ngone 20003 links 0 twin 13 ggggggggggend\nfifo in the pipe again\nshell 5: kept terminal\n"
    with boot(disk, 2) as g:
        build(g, "keep")
        g.cmd("./keep > log & sleep 2")
        assert g.cmd(f"copycat {pids(g, './keep')[0]} cat; echo $?") == "0\n# "
        out = g.cmd("touch go; wait; cat log")
        assert want in out, out
        g.cmd("rm go; echo ready > log; sync")
    with boot(disk, 2) as g:
        out = g.cmd("cd /home/t; ls -l gone; touch go; ./cat; tail -n +2 log")
        assert "No such file" in out and want in out, out


def broken(disk, seed):
    with boot(disk, 2) as g:
        build(g, "fuzz")
        shell = g.cmd("echo $$").split()[0]
        g.cmd("(sleep 500 | (sleep 501; :); :) & sleep 1")
        top = next(line.split()[1] for line in g.cmd("for p in /proc/*; do echo $(grep -h -e '^p' -e name $p/status 2>/dev/null); done").splitlines()
                   if f" ppid {shell} " in line and line.endswith("name sh"))
        assert g.cmd(f"copycat {top} good; echo $?") == "0\n# "
        g.cmd(f"kill -9 $(ps | grep -e sleep -e /bin/sh | grep -v -e grep -e '^{shell} ' | cut -d ' ' -f 1); sleep 1")
        before = int(float(g.cmd("free").split("free ")[1].split()[0]))
        out = g.cmd(f"./fuzz good 2500 {seed}")
        assert int(out.split(" of 2500 ran")[0].split()[-1]) > 500, out[-300:]
        g.cmd("./good & sleep 1")
        assert len(pids(g, "sleep 500")) == 1
        after = int(float(g.cmd("free").split("free ")[1].split()[0]))
        assert before - after < 3, (before, after)


def main():
    with tempfile.TemporaryDirectory(dir="build") as temp, ThreadPoolExecutor(4) as pool:
        jobs = {}
        for name, run in (("life", life), ("busy", busy), ("keep", keep), ("broken", lambda disk: broken(disk, 77))):
            disk = f"{temp}/{name}.img"
            shutil.copyfile(IMAGE, disk)
            jobs[name] = pool.submit(run, disk)
        for name, job in jobs.items():
            job.result()
            print(f"copycat {name}: passed")


main()
