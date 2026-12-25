#!/usr/bin/env python3
"""Verify ABI 29 -> 84 migration and the SDK actually staged in the root image."""
from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import re
from pathlib import Path
from mxlibc import verify_abi
R=Path(__file__).resolve().parent.parent
OLD='READ WRITE OPEN CLOSE FORK EXEC WAIT EXIT GETPID PIPE DUP CHDIR GETCWD STAT MKDIR UNLINK LINK READDIR SLEEP KILL CHMOD RMDIR SBRK ISATTY READY RENAME JOBCTL LSEEK MONOTICKS'.split()
BASE74='READ WRITE OPEN CLOSE FORK EXEC WAIT EXIT GETPID PIPE DUP CHDIR GETCWD STAT MKDIR UNLINK LINK READDIR SLEEP KILL CHMOD RMDIR SBRK ISATTY READY RENAME JOBCTL LSEEK MONOTICKS FSTAT READDIRX DIRREWIND GETPPID WAITX GETPGID GETSID SETPGID SETSID SIGSEND UMASK OPENMODE MKDIRMODE GETFL FLOCK SIGACTION SIGMASK SIGPENDING SIGRETURN ALARM POLL GETCRED SETCRED STATX FSTATX CHOWN ACCESSX TTYGET TTYSET TTYGETPGRP TTYSETPGRP SIGACTIONX GETGROUPS SETGROUPS SETEID FCTL FTRUNCATE FCHMOD PTYOPEN TTYNAME PTYWIN SYMLINK READLINK LSTATX ATOP'.split()
def main():
    verify_abi()
    names=['READ']+[n.strip() for n in re.search(r'enum\s*\{\s*READ\s*=\s*1,(.*?)NSYS\s*\}',(R/'abi.h').read_text(),re.S)[1].split(',') if n.strip()]
    assert names[:29]==OLD and names[:74]==BASE74 and len(names)==85 and len(set(names))==85
    assert names[29:32]==['FSTAT','READDIRX','DIRREWIND'] and names[73:]==['ATOP','GETPRIO','SETPRIO','CPUTIME','UTIMENS','FUTIMENS','CHROOT','MKFIFO','HOSTNAME','SOCKETCALL','GETENTROPY','INSTALL']
    table=re.search(r'const char \*sysnames\[NCALLS\] = \{.*?#else(.*?)#endif',(R/'kernel/trace.c').read_text(),re.S)[1]
    assert re.findall(r'"([^"]*)"',table)==['']+[n.lower() for n in names]
    sdk=R/'libc/include'
    for p in sdk.rglob('*.h'):
        assert p.read_bytes()==(R/'root/usr/include'/p.relative_to(sdk)).read_bytes(),p
    for x in ('crt0.o','libc.mxa'):
        assert (R/'root/usr/lib'/x).is_file(),x
    print('ABI 84: all 82 baseline IDs, 2 appended IDs, trace table and staged headers PASS')
if __name__=='__main__':main()
