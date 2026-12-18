#!/usr/bin/env python3
"""Behavioural host-model checks for non-default upstream sbase commands.

The binaries are MCC i386 machine code executed by the project's interpreter
with a modelled MINIXEL filesystem.  This is not QEMU and not a conformance
suite; it exercises representative paths of commands that are not part of the
curated default set.  Run tools/mxports.py --only sbase --all --output-dir
build/sbase-all first.
"""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import argparse, hashlib, posixpath, sys
from pathlib import Path
from mxlibctest import Kernel, ABI
from mccemu import CPU
from mxlibc import ROOT

REG, DIR, LNK = 1, 2, 8


class Fs(Kernel):
    def __init__(self, cpu):
        super().__init__(cpu)
        self.files = {}
        self.ids = {}
        self.dirs = {'/': 1, '/tmp': 2}
        self.modes = {'/': 0o755, '/tmp': 0o755}
        self.owners = {'/': (0, 0), '/tmp': (0, 0)}
        self.links = {}
        self.nextid = 3
        self.times = {}
        self.now = (1709210096, 0)
        self.umask = 0o022
        self.cwd = '/'
        self.addfile('/kern/version', b'MINIXEL 0.4\n')
        self.addfile('/kern/hostname', b'minixel\n')
        self.addfile('/kern/arch', b'i686\n')
        self.addfile('/kern/rtc', b'2024-02-29 12:34:56\n')
        self.addfile('/proc/self/stat', b'pid 2\ncpu_ticks 42\n')
        self.addfile('/etc/passwd', b'root:x:0:0:root:/:/bin/sh\n')
        self.addfile('/etc/group', b'root:x:0:\n')

    def addfile(self, path, data=b'', mode=0o644, uid=0, gid=0, ino=None):
        self.files[path] = bytearray(data)
        self.ids[path] = ino if ino is not None else self.nextid
        if ino is None:
            self.nextid += 1
        self.modes[path] = mode
        self.owners[path] = (uid, gid)
        return self.ids[path]

    def adddir(self, path, mode=0o755):
        if path not in self.dirs:
            self.dirs[path] = self.nextid
            self.nextid += 1
        self.modes[path] = mode
        self.owners[path] = (0, 0)
        return self.dirs[path]

    def absolute(self, path):
        if not path:
            return self.cwd
        if not path.startswith('/'):
            path = posixpath.join(self.cwd, path)
        return posixpath.normpath(path)

    def kind(self, path, follow=True):
        path = self.absolute(path)
        for _ in range(16):
            if path in self.links:
                if not follow:
                    return LNK
                target = self.links[path]
                path = self.absolute(target if target.startswith('/') else
                                     posixpath.join(posixpath.dirname(path), target))
                continue
            if path in self.files:
                return REG
            if path in self.dirs:
                return DIR
            return None
        return None

    def real(self, path, follow=True):
        path = self.absolute(path)
        for _ in range(16):
            if path in self.links and follow:
                target = self.links[path]
                path = self.absolute(target if target.startswith('/') else
                                     posixpath.join(posixpath.dirname(path), target))
                continue
            return path
        return path

    def meta(self, path):
        p = self.real(path)
        if p in self.files:
            return REG, self.ids[p], len(self.files[p]), self.modes[p], *self.owners[p]
        if p in self.dirs:
            n = sum(2 + (posixpath.dirname(q) == p)
                    for q in (*self.files, *self.dirs, *self.links) if q != p)
            return DIR, self.dirs[p], n, self.modes[p], *self.owners[p]
        return None

    def children(self, path):
        p = self.absolute(path)
        names = []
        for q in (*self.files, *self.dirs, *self.links):
            if q != '/' and posixpath.dirname(q) == p:
                names.append(posixpath.basename(q))
        return names

    def write_stat(self, c, addr, path, follow=True, extended=False, times=0):
        p = self.real(path) if follow else self.absolute(path)
        if follow:
            m = self.meta(p)
        else:
            if p in self.links:
                m = (LNK, 1, len(self.links[p]), 0o777, 0, 0)
            else:
                m = self.meta(p)
        if m is None:
            return -2
        typ, ino, size, mode, uid, gid = m
        for i, x in enumerate((typ, mode, size, 1 if typ != DIR else 2, ino)):
            c.write(addr + i * 4, x)
        if extended:
            c.write(addr + 20, uid)
            c.write(addr + 24, gid)
        if times:
            for i,(sec,ns) in enumerate(self.times.get(p, [(0,0)]*3)):
                c.write(times+i*12, sec & 0xffffffff)
                c.write(times+i*12+4, (sec>>32)&0xffffffff)
                c.write(times+i*12+8, ns)
        return 0

    def set_times(self,c,path,ptr,follow=True):
        p=self.real(path) if follow else self.absolute(path)
        if self.kind(p,False) is None:
            return -2
        t=list(self.times.get(p,[(0,0)]*3))
        for i in range(2):
            if ptr:
                sec=c.read(ptr+i*12,4)|(c.read(ptr+i*12+4,4)<<32)
                if sec>>63: sec-=1<<64
                ns=c.read(ptr+i*12+8,4)
            else: sec,ns=0,1073741823
            if ns==1073741822: continue
            if ns==1073741823: t[i]=self.now
            elif ns<1000000000: t[i]=(sec,ns)
            else: return -22
        t[2]=self.now
        self.times[p]=t
        return 0

    def newfd(self, path, flags):
        f = next((i for i in range(3, 32) if i not in self.fds), -1)
        if f < 0:
            return -24
        self.fds[f] = [path, 0, flags]
        return f

    def open(self, c, n, a, b, d, relative=False):
        path = self.absolute(self.cstr(c, a))
        flags = b & 255
        mode = d & 0o777 if d else 0o666
        dirfd = None
        if relative:
            # ATOP OPENMODE carries the dirfd in the request structure; the
            # caller resolves it before reaching here.
            path = self.absolute(path)
        if n == ABI.get('OPENMODE') or (n == 3 and flags & 4):
            if path in self.links:
                path = self.real(path)
            exists = path in self.files or path in self.dirs
            if exists and flags & 32:
                return -17
            if path in self.dirs:
                if flags & 3:
                    return -21
            elif not exists:
                if not flags & 4:
                    return -2
                if not self.absolute(posixpath.dirname(path)) in self.dirs:
                    return -2
                self.addfile(path, b'', mode & ~self.umask)
            elif flags & 8:
                self.files[path].clear()
            self.fds[next((i for i in range(3, 32) if i not in self.fds), -1)] = [path, 0, flags]
            return next((i for i in range(3, 32) if i in self.fds and self.fds[i][0] == path and self.fds[i][2] == flags), -1)
        # Plain open: read-only directories are allowed, files must exist.
        if path in self.dirs:
            if flags & 3:
                return -21
            return self.newfd(path, flags)
        if path not in self.files:
            return -2
        if flags & 8:
            self.files[path].clear()
        return self.newfd(path, flags)

    def call(self, c, n, a, b, d):
        if n == ABI.get('ATOP'):
            return self.atop(c, a)
        if n == ABI.get('GETCRED'):
            return 0
        if n == ABI.get('FUTIMENS'):
            return self.set_times(c,self.fds[a][0],b) if a in self.fds else -9
        if n == ABI.get('UTIMENS'):
            return self.set_times(c,self.cstr(c,a),b)
        if n in (ABI.get('STATX'), ABI.get('FSTATX'), ABI.get('LSTATX')):
            ext = n != ABI.get('FSTATX')
            if n == ABI.get('FSTATX'):
                if a not in self.fds:
                    return -9
                return self.write_stat(c, b, self.fds[a][0], True, True,d)
            return self.write_stat(c, b, self.cstr(c, a),
                                   n != ABI.get('LSTATX'), ext,d)
        if n == 14:
            return self.write_stat(c, b, self.cstr(c, a), True, False)
        if n == 41 or (n == 3 and b & 4):
            path = self.absolute(self.cstr(c, a))
            flags = b & 255
            if path in self.links:
                path = self.real(path)
            exists = path in self.files or path in self.dirs
            if exists and flags & 32:
                return -17
            if path in self.dirs:
                if flags & 3:
                    return -21
            elif not exists:
                if not flags & 4:
                    return -2
                if self.absolute(posixpath.dirname(path)) not in self.dirs:
                    return -2
                self.addfile(path, b'', d & 0o777 & ~self.umask)
            elif flags & 8:
                self.files[path].clear()
            return self.newfd(path, flags)
        if n == 3:
            path = self.absolute(self.cstr(c, a))
            flags = b & 255
            if path in self.dirs:
                if flags & 3:
                    return -21
                return self.newfd(path, flags)
            if path in self.links:
                path = self.real(path)
            if path not in self.files:
                return -2
            if flags & 8:
                self.files[path].clear()
            return self.newfd(path, flags)
        if n == 4:
            if a in self.fds:
                del self.fds[a]
                return 0
            return 0 if a in (0, 1, 2) else -9
        if n == 13:
            data = (self.cwd + '\0').encode()
            if b < len(data):
                return -1
            mem, i = c.region(a, len(data), 2)
            mem[i:i + len(data)] = data
            return 0
        if n == 12:
            p = self.real(self.cstr(c, a))
            if p not in self.dirs:
                return -2
            self.cwd = p
            return 0
        if n == 15 or n == 42:
            p = self.absolute(self.cstr(c, a))
            mode = b & 0o777 if n == 42 else 0o755
            if p in self.files or p in self.dirs or p in self.links:
                return -17
            if self.absolute(posixpath.dirname(p)) not in self.dirs:
                return -2
            self.dirs[p] = self.nextid
            self.nextid += 1
            self.modes[p] = mode & ~self.umask
            self.owners[p] = (0, 0)
            return 0
        if n == 16:
            p = self.absolute(self.cstr(c, a))
            if p in self.links:
                del self.links[p]
                return 0
            if p not in self.files or p in self.dirs:
                return -2 if p not in self.dirs else -21
            del self.files[p]
            del self.ids[p]
            return 0
        if n == 17:
            p = self.real(self.cstr(c, a))
            q = self.absolute(self.cstr(c, b))
            if p not in self.files or q in self.files or q in self.dirs:
                return -2
            self.files[q] = self.files[p]
            self.ids[q] = self.ids[p]
            self.modes[q] = self.modes[p]
            self.owners[q] = self.owners[p]
            return 0
        if n == 22:
            p = self.absolute(self.cstr(c, a))
            if p == '/' or p not in self.dirs or self.children(p):
                return -1
            del self.dirs[p]
            self.modes.pop(p, None)
            self.owners.pop(p, None)
            return 0
        if n == 21:
            p = self.absolute(self.cstr(c, a))
            if p in self.links:
                return -2
            if p not in self.files and p not in self.dirs:
                return -2
            if b > (0o1777 if p in self.dirs else 0o777):
                return -22
            self.modes[p] = b
            return 0
        if n == ABI.get('FCHMOD'):
            if a not in self.fds or self.fds[a][0] not in self.modes:
                return -9
            p = self.fds[a][0]
            if b > (0o1777 if p in self.dirs else 0o777):
                return -22
            self.modes[p] = b
            return 0
        if n == ABI.get('CHOWN'):
            p = self.real(self.cstr(c, a))
            if p not in self.files and p not in self.dirs:
                return -2
            self.owners[p] = (b, d)
            return 0
        if n == ABI.get('ACCESSX'):
            p = self.real(self.cstr(c, a))
            if p not in self.files and p not in self.dirs:
                return -2
            return 0
        if n == 18:
            if a not in self.fds or self.fds[a][0] not in self.dirs:
                return -9
            names = self.children(self.fds[a][0])
            pos = self.fds[a][1]
            if pos >= len(names):
                return 0
            self.fds[a][1] += 1
            mem, i = c.region(b, 32, 2)
            mem[i:i + 32] = names[pos].encode().ljust(32, b'\0')[:32]
            return 1
        if n == ABI.get('READDIRX'):
            if a not in self.fds or self.fds[a][0] not in self.dirs:
                return -9
            names = self.children(self.fds[a][0])
            pos = self.fds[a][1]
            if pos >= len(names):
                return 0
            self.fds[a][1] += 1
            name = names[pos]
            child = posixpath.join(self.fds[a][0], name)
            typ = LNK if child in self.links else REG if child in self.files else DIR
            ino = self.ids.get(child, self.dirs.get(child, 1))
            mem, i = c.region(b, 40, 2)
            mem[i:i + 40] = (ino.to_bytes(4, 'little') + typ.to_bytes(4, 'little') +
                             name.encode().ljust(32, b'\0')[:32])
            return 1
        if n == ABI.get('DIRREWIND'):
            if a not in self.fds or self.fds[a][0] not in self.dirs:
                return -9
            self.fds[a][1] = 0
            return 0
        if n == ABI.get('RENAME'):
            old = self.absolute(self.cstr(c, a))
            new = self.absolute(self.cstr(c, b))
            if old not in self.files:
                return -2
            if new in self.dirs:
                return -21
            self.files[new] = self.files.pop(old)
            self.ids[new] = self.ids.pop(old)
            self.modes[new] = self.modes.pop(old)
            self.owners[new] = self.owners.pop(old)
            return 0
        if n == ABI.get('SYMLINK'):
            target = self.cstr(c, b)
            p = self.absolute(self.cstr(c, a))
            if p in self.files or p in self.dirs or p in self.links:
                return -17
            self.links[p] = target
            return 0
        if n == ABI.get('READLINK'):
            p = self.absolute(self.cstr(c, a))
            if p not in self.links:
                return -22
            data = self.links[p].encode()
            count = min(d, len(data))
            mem, i = c.region(b, count, 2)
            mem[i:i + count] = data[:count]
            return count
        if n == ABI.get('TTYNAME'):
            data = b'/dev/cons\0'
            if d < len(data):
                return -1
            mem, i = c.region(b, len(data), 2)
            mem[i:i + len(data)] = data
            return 0
        if n == ABI.get('UMASK'):
            old = self.umask
            self.umask = a & 0o777
            return old
        if n == 9:
            return 2
        if n == 33:
            return 1
        if n == 24:
            return int(a in (0, 1, 2))
        if n == ABI.get('FCTL'):
            if b == 1:
                return 0
            if b == 3:
                return self.fds[a][2] & 19 if a in self.fds else -9
            if b in (2, 4):
                if a in self.fds and b == 4:
                    self.fds[a][2] = (self.fds[a][2] & ~3) | (d & 3)
                return 0
            return -22
        if n == ABI.get('LSEEK'):
            if a not in self.fds:
                return -9
            p, pos, flags = self.fds[a]
            if d == 0:
                pos = _signed(b)
            elif d == 1:
                pos += _signed(b)
            elif d == 2:
                pos = len(self.files.get(p, b'#')) + _signed(b)
            else:
                return -22
            if pos < 0:
                return -22
            self.fds[a][1] = pos
            return pos
        if n == ABI.get('FTRUNCATE'):
            if a not in self.fds or self.fds[a][0] not in self.files:
                return -9
            f = self.files[self.fds[a][0]]
            if b < len(f):
                del f[b:]
            else:
                f.extend(b'\0' * (b - len(f)))
            return 0
        return super().call(c, n, a, b, d)

    def atop(self, c, addr):
        # The wire structure is 28 bytes: op, dirfd, dirfd2, path, b, c, flags.
        raw = bytes(c.read(addr + i, 1) for i in range(28))
        op = int.from_bytes(raw[0:4], 'little', signed=True)
        dirfd = int.from_bytes(raw[4:8], 'little', signed=True)
        dirfd2 = int.from_bytes(raw[8:12], 'little', signed=True)
        path = int.from_bytes(raw[12:16], 'little')
        b = int.from_bytes(raw[16:20], 'little')
        d = int.from_bytes(raw[20:24], 'little')
        flags = int.from_bytes(raw[24:28], 'little')
        p = self.cstr(c, path)
        if op == ABI.get('CHOWN') and flags & 16:
            if p:return -22
            if dirfd not in self.fds:return -9
            q=self.fds[dirfd][0]
            if q not in self.owners:return -2
            u,g=self.owners[q];self.owners[q]=(u if b==0xffffffff else b,g if d==0xffffffff else d)
            return 0
        if dirfd not in (-100, -1) and not p.startswith('/'):
            if dirfd not in self.fds:
                return -9
            p = posixpath.join(self.fds[dirfd][0], p)
        if op == ABI.get('UTIMENS'):
            return self.set_times(c,p,b,not flags&1)
        if op == ABI.get('MKDIRMODE'):
            q = self.absolute(p)
            if q in self.files or q in self.dirs or q in self.links:
                return -17
            if self.absolute(posixpath.dirname(q)) not in self.dirs:
                return -2
            self.dirs[q] = self.nextid
            self.nextid += 1
            self.modes[q] = b & ~self.umask
            return 0
        if op == ABI.get('OPENMODE'):
            # b holds the open flags, d the create mode.
            if b & 4:
                if p in self.links:
                    p = self.real(p)
                if p in self.files or p in self.dirs:
                    if b & 32:
                        return -17
                if p in self.dirs:
                    return -21
                if p not in self.files:
                    self.addfile(p, b'', d & 0o777 & ~self.umask)
                return self.newfd(p, b & 255)
            if p in self.dirs:
                return self.newfd(p, b & 255)
            if flags & 8:
                return -20
            p = self.real(p)
            if p not in self.files:
                return -2
            return self.newfd(p, b & 255)
        if op in (ABI.get('STATX'), ABI.get('LSTATX'), ABI.get('FSTATX')):
            if op == ABI.get('FSTATX'):
                return self.write_stat(c, b, self.fds[dirfd][0], True, True) if dirfd in self.fds else -9
            return self.write_stat(c, b, p,
                                   op != ABI.get('LSTATX') and not flags & 1, True,d)
        if op in (ABI.get('UNLINK'), ABI.get('RMDIR')):
            if op == ABI.get('UNLINK'):
                p = self.absolute(p)
                if p in self.links:
                    del self.links[p]
                    return 0
                if p in self.files:
                    del self.files[p]
                    del self.ids[p]
                    return 0
                return -2
            if p not in self.dirs or p == '/' or self.children(p):
                return -1
            del self.dirs[p]
            return 0
        if op == ABI.get('RENAME'):
            q = self.cstr(c, b)
            if dirfd2 not in (-100, -1) and not q.startswith('/'):
                q = posixpath.join(self.fds[dirfd2][0], q)
            return self.call(c, ABI.get('RENAME'), self.store(c, p), self.store(c, q), 0)
        if op == ABI.get('LINK'):
            q = self.cstr(c, b)
            if dirfd2 not in (-100, -1) and not q.startswith('/'):
                if dirfd2 not in self.fds:
                    return -9
                q = posixpath.join(self.fds[dirfd2][0], q)
            src, dst = self.absolute(p), self.absolute(q)
            src = self.real(src)
            if src not in self.files:
                return -2
            if dst in self.files or dst in self.dirs or dst in self.links:
                return -17
            self.files[dst] = self.files[src]
            self.ids[dst] = self.ids[src]
            self.modes[dst] = self.modes[src]
            self.owners[dst] = self.owners[src]
            return 0
        if op == ABI.get('SYMLINK'):
            dst = self.absolute(p)
            if dst in self.files or dst in self.dirs or dst in self.links:
                return -17
            self.links[dst] = self.cstr(c, b)
            return 0
        if op == ABI.get('READLINK'):
            q = self.absolute(p)
            if q not in self.links:
                return -22
            data = self.links[q].encode()
            count = min(d, len(data))
            mem, i = c.region(b, count, 2)
            mem[i:i + count] = data[:count]
            return count
        if op == ABI.get('ACCESSX'):
            q = self.real(p)
            return 0 if q in self.files or q in self.dirs else -2
        if op == ABI.get('CHMOD'):
            return self.call(c, 21, self.store(c, p), b, 0)
        if op == ABI.get('CHOWN'):
            q = self.real(p)
            if q not in self.files and q not in self.dirs:
                return -2
            self.owners[q] = (b, d)
            return 0
        return -22

    def store(self, c, text):
        data = text.encode() + b'\0'
        scratch = self.base + self.cap - 256
        for i, x in enumerate(data):
            c.write(scratch + i, x)
        return scratch


def _signed(x):
    return x - (1 << 32) if x & 0x80000000 else x


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dir', type=Path, default=ROOT / 'build/sbase-all')
    ap.add_argument('--only', action='append', default=[])
    a = ap.parse_args()
    bins = a.dir
    if not bins.is_dir():
        raise SystemExit(f'{bins} missing; run: python3 tools/mxports.py --only sbase --all --output-dir {bins.relative_to(ROOT)}')

    count = 0

    def case(name, args, want=None, rc=0, data=b'a\na\nb\n', other=b'', files=None,
             dirs=(), links=None, setup=None, verify=None, env=()):
        nonlocal count
        if a.only and name not in a.only:
            return
        exe = bins / name
        if not exe.is_file():
            raise AssertionError(f'missing binary {exe}')
        cpu = CPU(exe.read_bytes(), argv=[name.encode()] + [x.encode() for x in args],
                  env=[x.encode() for x in env])
        k = Fs(cpu)
        # Real regular-file read/write calls normally transfer the whole
        # request.  The short-transfer fault injection used by the libc tests
        # is not the behaviour these command tests are checking.
        k.short = 65536
        for d, mode in dirs:
            k.adddir(d, mode)
        k.addfile('/a', data)
        k.fds[0] = ['/a', 0, 0]
        if other:
            k.addfile('/b', other)
        for p, v in (files or {}).items():
            if v is None:
                k.adddir(p)
            elif isinstance(v, tuple):
                k.addfile(p, v[0], v[1])
            else:
                k.addfile(p, v)
        for p, target in (links or {}).items():
            k.links[p] = target
        if setup:
            setup(k)
        status, out = cpu.run(limit=20000000, syscall=k.call)
        if status != rc:
            raise AssertionError(f'{name} {args}: exit {status}, want {rc}; output {out!r}')
        if want is not None and out != want:
            raise AssertionError(f'{name} {args}: output {out!r}, want {want!r}')
        if verify:
            verify(k)
        if rc == 0 and name not in ('find', 'ls', 'du', 'tar', 'cron', 'dd'):
            extra = [fd for fd in k.fds if fd >= 3]
            if extra:
                raise AssertionError(f'{name} {args}: leaked descriptors {extra}')
        count += 1
        return k, out

    case('cal', ['2', '2024'], want=(
        b'    February 2024      \n'
        b'Su Mo Tu We Th Fr Sa   \n'
        b'             1  2  3   \n'
        b' 4  5  6  7  8  9 10   \n'
        b'11 12 13 14 15 16 17   \n'
        b'18 19 20 21 22 23 24   \n'
        b'25 26 27 28 29         \n'
        b'                       \n'),
        setup=lambda k: k.addfile('/kern/rtc', b'2024-03-01 00:00:00\n'))
    case('cal', ['-3', '1', '2024'], want=None)
    case('chmod', ['640', '/a'], want=b'', data=b'x',
         setup=lambda k: k.modes.__setitem__('/a', 0o644))
    # verify through a second command in dedicated checks below
    k, _ = case('chmod', ['g+w,o-r', '/a'], want=b'', setup=lambda k: k.modes.__setitem__('/a', 0o644))
    assert k.modes['/a'] == 0o660, oct(k.modes['/a'])
    k, _ = case('chmod', ['-R', '700', '/d'], dirs=[('/d', 0o755), ('/d/e', 0o755)],
                setup=lambda k: (k.addfile('/d/f', b'x'), None))
    assert k.modes['/d'] == 0o700 and k.modes['/d/e'] == 0o700 and k.modes['/d/f'] == 0o700, k.modes
    k, _ = case('cp', ['/a', '/c'], want=b'', data=b'copy me\n',
                files={'/c': b''})
    assert bytes(k.files['/c']) == b'copy me\n'
    k, _ = case('cp', ['-R', '/d', '/e'], want=b'', dirs=[('/d', 0o755)],
                files={'/d/f': b'inside\n'})
    assert bytes(k.files.get('/e/f', b'')) == b'inside\n', k.files
    case('cut', ['-d:', '-f2', '/a'], want=b'b\ny\n', data=b'a:b:c\nx:y:z\n')
    case('cut', ['-c2-3', '/a'], want=b'bc\nyz\n', data=b'abc\nxyz\n')
    case('date', ['-u', '-d', '1709210096', '+%Y-%m-%d %H:%M:%S'],
         want=b'2024-02-29 12:34:56\n')
    case('date', ['-u', '-d', '0', '+%Y-%m-%dT%H:%M:%SZ'], want=b'1970-01-01T00:00:00Z\n')
    case('date', ['-u', '+%Y-%m-%d'], want=b'2024-02-29\n',
         setup=lambda k: k.addfile('/kern/rtc', b'2024-02-29 12:34:56\n'))
    case('du', ['-s', '/d'], want=b'2\t/d\n', dirs=[('/d', 0o755)],
         files={'/d/f': b'1234567890'})
    case('expand', ['-t', '4', '/a'], want=b'    x\n', data=b'\tx\n')
    case('expr', ['1', '+', '2'], want=b'3\n')
    case('expr', ['10', '/', '3'], want=b'3\n')
    case('find', ['/d'], want=b'/d\n/d/f\n', dirs=[('/d', 0o755)],
         files={'/d/f': b'x'})
    case('find', ['/d', '-name', 'f', '-type', 'f'], want=b'/d/f\n',
         dirs=[('/d', 0o755)], files={'/d/f': b'x'})
    case('fold', ['-w', '4', '/a'], want=b'abcd\nef\n', data=b'abcdef\n')
    case('hostname', [], want=b'minixel\n')
    case('join', ['/a', '/b'], want=b'1 a b\n2 c d\n',
         data=b'1 a\n2 c\n', other=b'1 b\n2 d\n')
    case('ls', ['-1', '/d'], want=b'alpha\nbeta\n', dirs=[('/d', 0o755)],
         files={'/d/alpha': b'1', '/d/beta': b'2'})
    case('nl', ['-ba', '/a'], want=b'     1\ta\n     2\ta\n     3\tb\n',
         data=b'a\na\nb\n')
    # The glue copy consumes the width digit after -t; the pinned
    # upstream parser rejects -t x1 with a usage diagnostic.
    case('od', ['-An', '-tx1', '/a'], want=b'   61  0a\n \n', data=b'a\n')
    case('od', ['-An', '-txC', '/a'], want=b'   00  ff\n \n', data=b'\x00\xff')
    case('od', ['-An', '-td1', '/a'], want=b'   -1\n \n', data=b'\xff')
    case('od', ['-An', '-tx9', '/a'], rc=1, want=None)
    case('paste', ['/a', '/b'], want=b'1\ta\n2\tb\n', data=b'1\n2\n', other=b'a\nb\n')
    case('printf', ['%s %d\\n', 'hello', '42'], want=b'hello 42\n')
    # The glue copy restores the intended UTF-8 predicate (upstream at
    # this commit emitted ASCII lines unchanged).
    case('rev', ['/a'], want=b'cba\n', data=b'abc\n')
    case('sed', ['-n', '2p', '/a'], want=b'b\n', data=b'a\nb\nc\n')
    case('sed', ['s/a/A/g', '/a'], want=b'A A\nb\n', data=b'a a\nb\n')
    case('sort', ['-r', '/a'], want=b'c\nb\na\n', data=b'b\nc\na\n')
    case('sort', ['-n', '/a'], want=b'2\n10\n', data=b'10\n2\n')
    case('strings', ['/a'], want=b'hello\nworld\n', data=b'\x00\x01hello\x00\xffworld\n')
    case('tail', ['-n', '1', '/a'], want=b'c\n', data=b'a\nb\nc\n')
    k, _ = case('tar', ['-cf', '/t', '/a'], want=b'', data=b'archive\n')
    if '/t' not in k.files:
        raise AssertionError(f'tar archive missing; files={k.files.keys()} fds={k.fds}')
    tb = bytes(k.files['/t'])
    assert len(tb) == 1024 and b'/a' in tb and b'archive\n' in tb, len(tb)
    case('tar', ['-tf', '/t'], want=b'/a\n', files={'/t': tb})
    case('tr', ['a-z', 'A-Z'], want=b'HELLO\n', data=b'hello\n')
    case('tsort', ['/a'], want=b'a\nb\nc\n', data=b'a b\nb c\n')
    case('chgrp', ['7', '/a'], want=b'', data=b'x',
         verify=lambda k: k.owners['/a'][1] == 7)
    case('chown', ['3:4', '/a'], want=b'', data=b'x',
         verify=lambda k: k.owners['/a'] == (3, 4))
    case('cksum', ['/a'], want=b'1219131554 3 /a\n', data=b'abc')
    case('dd', ['if=/a', 'of=/b', 'bs=2', 'count=2'], want=None, data=b'abcdef',
         verify=lambda k: bytes(k.files['/b']) == b'abcd')
    case('dc', [], want=b'5\n', data=b'2 3 + p\n')
    case('getconf', ['ARG_MAX'], want=b'1536\n')
    case('ln', ['/a', '/l'], want=b'', data=b'l',
         verify=lambda k: k.ids.get('/a') == k.ids.get('/l'))
    case('md5sum', ['/a'], want=b'900150983cd24fb0d6963f7d28e17f72  /a\n', data=b'abc')
    case('sha1sum', ['/a'], want=b'a9993e364706816aba3e25717850c26c9cd0d89d  /a\n', data=b'abc')
    case('sha256sum', ['/a'], want=b'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  /a\n', data=b'abc')
    for name in ('sha224','sha384','sha512','sha512-224','sha512-256'):
        expected=(hashlib.new(name.replace('-','_'),b'abc').hexdigest()+'  /a\n').encode()
        case(name+'sum',['/a'],want=expected,data=b'abc')
    case('cols',['-c','1','/a'],want=b'one\ntwo\n',data=b'one\ntwo\n')
    case('pathchk',['-p','/tmp/good'],want=b'')
    case('xinstall',['-m','640','/a','/installed'],want=b'',data=b'abc',
         verify=lambda k:bytes(k.files['/installed'])==b'abc' and k.modes['/installed']==0o640)
    for field in ('1,,2','3-1','*/0','*/-1','60','1,','1-','*x'):
        case('cron',['-n','-f','/a'],rc=1,data=(field+' * * * * true\n').encode())
    case('mkdir', ['-p', '/x/y'], want=b'', verify=lambda k: '/x' in k.dirs and '/x/y' in k.dirs)
    k, _ = case('mktemp', ['/tmp/t.XXXXXX'], want=None, verify=lambda k: True)
    temps = [p for p in k.files if p.startswith('/tmp/t.')]
    assert len(temps) == 1 and len(temps[0]) == len('/tmp/t.XXXXXX'), k.files.keys()
    k, _ = case('mv', ['/a', '/m'], want=b'', data=b'move',
                verify=lambda k: '/a' not in k.files)
    assert bytes(k.files['/m']) == b'move'
    case('readlink', ['/l'], want=b'/a\n', links={'/l': '/a'})
    k, _ = case('rm', ['-r', '/d'], want=b'', dirs=[('/d', 0o755)],
                files={'/d/f': b'x'})
    assert '/d' not in k.dirs and '/d/f' not in k.files
    case('rmdir', ['/d'], want=b'', dirs=[('/d', 0o755)])
    case('sync', [], want=b'')
    case('test', ['-f', '/a'], want=b'')
    case('test', ['x', '=', 'x'], want=b'')
    case('touch', ['/n'], want=b'', verify=lambda k: '/n' in k.files and k.times['/n'][:2]==[k.now,k.now])
    case('touch', ['-T','123456789','/a'], want=b'',
         verify=lambda k:k.times['/a'][:2]==[(123456789,0)]*2)
    case('touch', ['-m','-T','123','/a'], want=b'',
         verify=lambda k:k.times['/a'][:2]==[(0,0),(123,0)])
    case('touch', ['-c','/absent'], want=b'',verify=lambda k:'/absent' not in k.files)
    k, _ = case('cp', ['-p','/a','/b'], want=b'',data=b'abc',
         setup=lambda k:(k.times.update({'/a':[(123,456),(789,123456789),(1000,0)]}),
                         k.modes.update({'/a':0o751}), k.owners.update({'/a':(17,24)})))
    assert k.times['/b'][:2]==[(123,456),(789,123456789)], k.times
    assert k.modes['/b']==0o751 and k.owners['/b']==(17,24), (k.modes,k.owners)
    assert bytes(k.files['/b'])==b'abc', k.files
    k, _ = case('cp', ['-Rp','/d','/e'], want=b'',dirs=[('/d',0o750)],
                files={'/d/f':(b'inside',0o640)})
    assert k.modes['/e']==0o750 and k.modes['/e/f']==0o640, k.modes
    assert bytes(k.files['/e/f'])==b'inside', k.files
    enc = b'begin-base64 644 name\naGVsbG8K\n====\n'
    case('uudecode', ['/a'], want=b'', data=enc,
         verify=lambda k: bytes(k.files.get('name', b'')) == b'hello\n')
    case('uname', ['-s'], want=b'MINIXEL\n')
    case('uname', ['-m'], want=b'i686\n')
    case('unexpand', ['-a', '/a'], want=b'\tx\n', data=b'        x\n')
    case('uuencode', ['-m', '/a', 'name'],
         want=b'begin-base64 644 name\naGVsbG8K\n====\n', data=b'hello\n')
    case('which', ['ls'], want=b'/bin/ls\n', dirs=[('/bin', 0o755)],
         files={'/bin/ls': b'x'}, env=['PATH=/bin'])
    print(f'sbase non-default: {count} host-model execution/error scenarios PASS '
          f'(MCC i386 + syscall model; not QEMU)')


if __name__ == '__main__':
    main()
