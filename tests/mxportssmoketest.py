#!/usr/bin/env python3
"""Native QEMU smoke test for non-default sbase commands.

Build the test image with `make SBASE_SMOKE=1 iso`; the aliases are staged as
/bin/sbase-<name> by the Makefile.  This is a smoke test, not a conformance
certificate.
"""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import argparse, hashlib, json, os, re, select, shutil, subprocess, time
from mxports import SBASE_ALL, SBASE_DEFAULT
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.parse_args()
    iso = ROOT / 'dist/minixel.iso'
    if not iso.is_file():
        raise SystemExit('Build dist/minixel.iso with SBASE_SMOKE=1 first')
    if not shutil.which('qemu-system-i386'):
        raise SystemExit('QEMU missing: native smoke test NOT RUN')
    p = subprocess.Popen(['qemu-system-i386', '-accel', 'tcg', '-cpu', 'pentium3',
                          '-m', '128M', '-rtc', 'base=2024-03-01T00:00:00,clock=vm',
                          '-cdrom', str(iso), '-boot', 'd',
                          '-display', 'none', '-monitor', 'none', '-serial', 'stdio',
                          '-no-reboot', '-nic', 'none'],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def prompt():
        b = b''
        deadline = time.monotonic() + 180
        while not b.endswith(b'# '):
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([p.stdout], [], [], left)[0]:
                raise RuntimeError('guest timeout ' + repr(b[-600:]))
            x = os.read(p.stdout.fileno(), 8192)
            if not x:
                raise RuntimeError('guest stopped ' + repr(b[-600:]))
            b += x
            if len(b) > 1024 * 1024:
                raise RuntimeError('excessive output')
        return b[:-2].replace(b'\r', b'').decode('ascii', 'replace')

    def cmd(s):
        p.stdin.write((s + '\n').encode())
        p.stdin.flush()
        out = prompt()
        assert out.startswith(s + '\n'), (s, out)
        return out[len(s) + 1:]

    passed = set()
    def record(s):
        passed.update(n for n in re.findall(r'sbase-([a-z0-9-]+)',s) if n in SBASE_ALL)

    def expect(s, w):
        got = cmd(s)
        assert got == w, (s, got, w)
        record(s)

    def contains(s, *parts):
        got = cmd(s)
        for part in parts:
            assert part in got, (s, part, got)
        record(s)
        return got

    try:
        prompt()
        expect('echo one > /tmp/sm', '')
        expect('echo two >> /tmp/sm', '')
        expect('mkdir /tmp/sd', '')
        expect('echo inside > /tmp/sd/f', '')
        expect('echo a:b:c > /tmp/sc', '')

        contains('sbase-cal 3 2024; echo $?', 'March 2024', '31', '0\n')
        expect('sbase-chmod 640 /tmp/sm; echo $?', '0\n')
        contains('sbase-ls -l /tmp/sm', '-rw-r-----')
        expect('sbase-cp /tmp/sm /tmp/sm2; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/sm2; echo $?', '0\n')
        expect('sbase-find /tmp/sd; echo $?', '/tmp/sd\n/tmp/sd/f\n0\n')
        expect('sbase-ls -1 /tmp/sd; echo $?', 'f\n0\n')
        expect('sbase-sed -n 2p /tmp/sm; echo $?', 'two\n0\n')
        expect('sbase-sort -r /tmp/sm; echo $?', 'two\none\n0\n')
        expect('sbase-tar -cf /tmp/t.tar /tmp/sm; echo $?', '0\n')
        contains('sbase-tar -tf /tmp/t.tar; echo $?', '/tmp/sm', '0\n')
        expect('echo a b | sbase-xargs echo; echo $?', 'a b\n0\n')
        expect('sbase-od -An -tx1 /tmp/sm; echo $?',
               '   6f  6e  65  0a  74  77  6f  0a\n \n0\n')
        expect('sbase-cut -d: -f2 /tmp/sc; echo $?', 'b\n0\n')
        expect('cat /tmp/sm | sbase-tr a-z A-Z; echo $?', 'ONE\nTWO\n0\n')
        expect('sbase-date -u -d 0 +%Y-%m-%d; echo $?', '1970-01-01\n0\n')
        expect('sbase-uname -s; echo $?', 'MINIXEL\n0\n')
        expect('echo 2 3 + p | sbase-dc; echo $?', '5\n0\n')
        expect("sbase-printf '%s %d\\n' hello 42; echo $?", 'hello 42\n0\n')
        expect('sbase-test -f /tmp/sm; echo $?', '0\n')
        expect('export PATH=/bin; sbase-which sbase-ls; echo $?', '/bin/sbase-ls\n0\n')
        contains('sbase-dd if=/tmp/sm of=/tmp/dd bs=4 count=2; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/dd; echo $?', '0\n')
        expect('cd /tmp; sbase-uuencode -m /tmp/sm name > /tmp/uu; echo $?', '0\n')
        expect('sbase-uudecode /tmp/uu; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/name; echo $?', '0\n')
        expect('sbase-mkdir /tmp/newdir; echo $?', '0\n')
        expect('sbase-mv /tmp/sm2 /tmp/newdir/m; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/newdir/m; echo $?', '0\n')
        expect('sbase-ln -s /tmp/sm /tmp/sl; echo $?', '0\n')
        expect('sbase-readlink /tmp/sl; echo $?', '/tmp/sm\n0\n')
        for name in ('md5', 'sha1', 'sha224', 'sha256', 'sha384', 'sha512', 'sha512-224', 'sha512-256'):
            digest = hashlib.new(name.replace('-', '_'), b'one\ntwo\n').hexdigest()
            expect(f'sbase-{name}sum /tmp/sm; echo $?', f'{digest}  /tmp/sm\n0\n')
        expect('sbase-getconf ARG_MAX; echo $?', '1536\n0\n')
        expect('sbase-rev /tmp/sm; echo $?', 'eno\nowt\n0\n')
        contains('sbase-chmod 640 /tmp/missing; echo $?',
                 'stat /tmp/missing', 'No such file', '1\n')
        expect('echo preserved > /tmp/stamp', '')
        expect('sbase-chmod 751 /tmp/stamp; echo $?', '0\n')
        expect('sbase-touch -T 123456789 /tmp/stamp; echo $?', '0\n')
        expect('sbase-cp -p /tmp/stamp /tmp/stamp2; echo $?', '0\n')
        contains('sbase-ls -l /tmp/stamp2; echo $?', '-rwxr-x--x', '0\n')
        expect('sbase-cmp /tmp/stamp /tmp/stamp2; echo $?', '0\n')
        expect('sbase-mkfifo /tmp/fifo; echo $?', '0\n')
        expect('sbase-mknod /tmp/fifo2 p; echo $?', '0\n')
        expect('sbase-test -p /tmp/fifo; echo $?', '0\n')
        expect('sbase-test -p /tmp/fifo2; echo $?', '0\n')
        expect('sbase-hostname mx-smoke; echo $?', '0\n')
        expect('sbase-hostname; echo $?', 'mx-smoke\n0\n')
        expect('sbase-uname -n; echo $?', 'mx-smoke\n0\n')
        expect('sbase-hostname minixel; echo $?', '0\n')
        expect('mkdir /tmp/jail; echo $?', '0\n')
        expect('sbase-cp /bin/true /tmp/jail/true; echo $?', '0\n')
        expect('sbase-chroot /tmp/jail /true; echo $?', '0\n')
        # Check the real priority utilities and shell redirection, not only APIs.
        contains('sbase-nice -n 10 cat /proc/self/stat; echo $?',
                 'nice_encoded 30\n', '0\n')
        contains('sbase-nice -n -1 cat /proc/self/stat; echo $?',
                 'nice_encoded 19\n', '0\n')
        # PID 1 is stable in this disposable test guest. Restore its priority.
        contains('cat /proc/1/stat', 'nice_encoded 20\n')
        expect('sbase-renice -n 10 -p 1; echo $?', '0\n')
        contains('cat /proc/1/stat', 'nice_encoded 30\n')
        expect('sbase-renice -n -10 -p 1; echo $?', '0\n')
        contains('cat /proc/1/stat', 'nice_encoded 20\n')
        for program, rc in (('true',0),('false',1)):
            got=cmd(f'sbase-time {program}; echo $?')
            assert re.fullmatch(r'real [0-9]+\.[0-9]+\nuser [0-9]+\.[0-9]+\nsys [0-9]+\.[0-9]+\n'+str(rc)+r'\n',got),got
        passed.add('time')
        error='sbase-chmod: stat /tmp/missing: No such file\n'
        expect('sbase-chmod 640 /tmp/missing 2>/tmp/err; echo $?', '1\n')
        expect('cat /tmp/err', error)
        expect('sbase-chmod 640 /tmp/missing >/tmp/out 2>&1; echo $?', '1\n')
        expect('cat /tmp/out', error)
        expect('sbase-chmod 640 /tmp/missing 2>&1 >/tmp/out; echo $?', error+'1\n')
        expect('cat /tmp/out', '')
        # Fresh fixtures for the remaining non-default utilities. No host disk.
        expect('cd /tmp; echo abc > /tmp/abc', '')
        expect('sbase-printf abc > /tmp/raw; echo $?', '0\n')
        expect('sbase-cksum /tmp/raw; echo $?', '1219131554 3 /tmp/raw\n0\n')
        expect('sbase-chgrp 7 /tmp/raw; echo $?', '0\n')
        assert re.search(r'\s0\s+7\s+', contains('sbase-ls -n /tmp/raw; echo $?', '0\n'))
        expect('sbase-chown 3:4 /tmp/raw; echo $?', '0\n')
        assert re.search(r'\s3\s+4\s+', contains('sbase-ls -n /tmp/raw; echo $?', '0\n'))
        expect('sbase-chown 0:0 /tmp/raw; echo $?', '0\n')
        expect('sbase-cols -c 1 /tmp/sm; echo $?', 'one\ntwo\n0\n')
        expect('sbase-du -s /tmp/raw; echo $?', '1\t/tmp/raw\n0\n')
        expect("sbase-printf 'a\\nhello\\n.\\nw /tmp/ed-out\\nq\\n' > /tmp/ed-in; echo $?", '0\n')
        expect('sbase-ed -s < /tmp/ed-in; echo $?', '0\n')
        expect('cat /tmp/ed-out', 'hello\n')
        expect("sbase-printf '\\tx\\n' > /tmp/tabs; echo $?", '0\n')
        expect('sbase-expand -t 4 /tmp/tabs; echo $?', '    x\n0\n')
        expect('sbase-expr 1 + 2; echo $?', '3\n0\n')
        expect('sbase-flock /tmp/lock /bin/true; echo $?', '0\n')
        expect('sbase-flock /tmp/lock /bin/false; echo $?', '1\n')
        expect('echo abcdef | sbase-fold -w 4; echo $?', 'abcd\nef\n0\n')
        expect('echo 1 a > /tmp/j1; echo 1 b > /tmp/j2', '')
        expect('sbase-join /tmp/j1 /tmp/j2; echo $?', '1 a b\n0\n')
        expect('sbase-kill -l 15; echo $?', 'TERM\n0\n')
        expect('sbase-kill -0 1; echo $?', '0\n')
        expect('sbase-logger -s -t mx-smoke hello; echo $?', '<13>notice mx-smoke: hello\n0\n')
        expect('cat /var/log/messages', '<13>notice mx-smoke: hello\n')
        expect('export USER=root; sbase-logname; echo $?', 'root\n0\n')
        expect("sh -ec 'echo shell-ok'; echo $?", 'shell-ok\n0\n')
        expect("sh -ec 'false; echo unexpected'; echo $?", '1\n')
        expect("sh -c 'false; echo continued'; echo $?", 'continued\n0\n')
        expect("sh -ec 'false || echo recovered'; echo $?", 'recovered\n0\n')
        expect("sbase-printf 'all:\\n\\techo make-ok > /tmp/made\\n' > /tmp/makefile; echo $?", '0\n')
        expect('sbase-make -s -f /tmp/makefile; echo $?', '0\n')
        expect('cat /tmp/made', 'make-ok\n')
        expect("sbase-printf 'all:\\n\\tfalse; echo wrong > /tmp/make-failed\\n' > /tmp/make-bad; echo $?", '0\n')
        got=cmd('sbase-make -s -f /tmp/make-bad; echo $?')
        assert 'target all: error' in got and got.endswith('1\n'),got
        expect('sbase-test -e /tmp/make-failed; echo $?', '1\n')
        expect("sbase-printf 'all:\\n\\t-false; echo ignored > /tmp/make-ignored\\n' > /tmp/make-ignore; echo $?", '0\n')
        expect('sbase-make -s -f /tmp/make-ignore; echo $?', '0\n')
        expect('cat /tmp/make-ignored', 'ignored\n')
        got=cmd('sbase-mktemp /tmp/mt.XXXXXX; echo $?')
        assert re.fullmatch(r'/tmp/mt\.[A-Za-z0-9]{6}\n0\n',got),got
        temp=got.splitlines()[0]
        expect(f'sbase-test -f {temp}; echo $?', '0\n');passed.add('mktemp')
        expect('sbase-nl -ba /tmp/sm; echo $?', '     1\tone\n     2\ttwo\n0\n')
        expect('sbase-nohup /bin/echo hello >/tmp/nohup 2>&1; echo $?', '0\n')
        expect('cat /tmp/nohup', 'hello\n')
        expect('sbase-paste /tmp/sm /tmp/sm; echo $?', 'one\tone\ntwo\ttwo\n0\n')
        expect('sbase-pathchk -p /tmp/good; echo $?', '0\n')
        expect('sbase-rm /tmp/abc; echo $?', '0\n')
        expect('sbase-test -e /tmp/abc; echo $?', '1\n')
        expect("sbase-setsid /bin/sh -c 'echo session-ok > /tmp/session' >/dev/null 2>&1; echo $?", '0\n')
        for _ in range(10):
            if cmd('cat /tmp/session; echo $?')=='session-ok\n0\n':break
            expect('sleep 1', '')
        expect('cat /tmp/session', 'session-ok\n')
        expect('echo hello | sbase-strings; echo $?', 'hello\n0\n')
        expect('sbase-sync; echo $?', '0\n')
        expect('sbase-tail -n 1 /tmp/sm; echo $?', 'two\n0\n')
        expect('echo a b > /tmp/graph; echo b c >> /tmp/graph', '')
        expect('sbase-tsort /tmp/graph; echo $?', 'a\nb\nc\n0\n')
        expect("echo '        x' | sbase-unexpand -a; echo $?", '\tx\n0\n')
        expect('sbase-whoami; echo $?', 'root\n0\n')
        expect('sbase-xinstall -m 640 /tmp/raw /tmp/installed; echo $?', '0\n')
        expect('sbase-cmp /tmp/raw /tmp/installed; echo $?', '0\n')
        contains('sbase-ls -l /tmp/installed; echo $?', '-rw-r-----', '0\n')
        got=cmd('sbase-cron -Z; echo $?')
        assert 'usage:' in got and got.endswith('1\n'),got
        # A real minute boundary in a disposable guest, fixed March RTC.
        expect("echo '* * * 3 * echo cron-ok > /tmp/cron.marker' > /tmp/crontab", '')
        expect("echo '1,,2 * * * * true' > /tmp/cron.bad", '')
        got=cmd('sbase-cron -n -f /tmp/cron.bad; echo $?')
        assert 'failed to parse' in got and got.endswith('1\n'),got
        cron_source=[
            '#include <unistd.h>', '#include <sys/wait.h>', '#include <signal.h>',
            '#include <fcntl.h>', '#include <string.h>', 'int main(void){',
            'int p=fork(),st=0,f,n;char b[20];if(p<0)return 1;',
            'if(!p){execl("/bin/sbase-cron","cron","-n","-f","/tmp/crontab",(char*)0);_exit(127);}',
            'int ok=0;for(int i=0;i<75;i++){',
            'if(waitpid(p,&st,WNOHANG)==p)return 2;',
            'f=open("/tmp/cron.marker",O_RDONLY);',
            'if(f>=0){n=read(f,b,sizeof(b));close(f);if(n==8&&!memcmp(b,"cron-ok\\n",8)){ok=1;break;}}',
            'sleep(1);}', 'if(kill(p,SIGTERM)||waitpid(p,&st,0)!=p)return 3;',
            'return ok&&st==0?42:4;}']
        for i,line in enumerate(cron_source):
            expect("echo '"+line+"' "+('>' if not i else '>>')+' /tmp/cron-test.c','')
        expect('mcc -I /usr/include -c /tmp/cron-test.c -o /tmp/cron-test.o; echo $?','0\n')
        expect('mcc --link /tmp/cron-test.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/cron-test; echo $?','0\n')
        got=cmd('/tmp/cron-test >/tmp/cron.log 2>&1; echo $?')
        assert got=='42\n',(got,cmd('cat /tmp/cron.log'))
        expect('cat /tmp/cron.marker','cron-ok\n')
        passed.add('cron')
        missing=set(SBASE_ALL)-set(SBASE_DEFAULT)-passed
        assert not missing,('native coverage missing',sorted(missing))
        report={'smoke_iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),
                'commands':{n:'representative scenario PASS' for n in sorted(passed)},
                'limitations':['cron foreground scheduling tested; daemon reload not covered','sync smoke has no persistent disk; snapshot tests are separate','not utility conformance']}
        (ROOT/'dist/sbase-smoke-results.json').write_text(json.dumps(report,indent=2)+'\n')
        print(f'Native non-default sbase inventory: {len(set(SBASE_ALL)-set(SBASE_DEFAULT))} commands exercised',flush=True)
        print('Native non-default sbase smoke: filesystem, text, archive, '
              'process and error scenarios PASS', flush=True)
    finally:
        p.terminate()
        try:
            p.wait(timeout=3)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()


if __name__ == '__main__':
    main()
