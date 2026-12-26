import zlib
import contextlib
import functools
import http.server
import os
from pathlib import Path
import runpy
import socketserver
import ssl
import struct
import subprocess
import sys
import tempfile
import threading

ROOT=Path.cwd()
sys.path.insert(0,str(ROOT/'tools'))
from cpkg import digest

def command(*args,**kwargs):
    return subprocess.run(args,check=True,capture_output=True,**kwargs).stdout

def run(Guest,expect,includes):
    with tempfile.TemporaryDirectory() as td,contextlib.ExitStack() as stack:
        d=Path(td);pub=d/'public';pub.mkdir()
        waiting=threading.Event();resume=threading.Event();pause=set()
        class Handler(http.server.SimpleHTTPRequestHandler):
            def do_GET(self):
                if self.path in pause:
                    waiting.set();resume.wait(12)
                super().do_GET()
            def log_message(self,*args):pass
        srv=stack.enter_context(socketserver.ThreadingTCPServer(('127.0.0.1',0),functools.partial(Handler,directory=pub)))
        url=f'https://repo.test:{srv.server_address[1]}'
        key=d/'sign.key';tls=d/'tls.key';cert=d/'cert.pem'
        command('openssl','genrsa','-out',key,'2048')
        command('openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',tls,'-out',cert,'-subj','/CN=repo.test','-days','2','-addext','subjectAltName=DNS:repo.test','-addext','basicConstraints=critical,CA:TRUE')
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.load_cert_chain(cert,tls)
        srv.socket=ctx.wrap_socket(srv.socket,server_side=True)
        threading.Thread(target=srv.serve_forever,daemon=True).start();stack.callback(srv.shutdown)
        sdk=os.environ['SDK_BUILD']
        tsort=Path(os.environ.get('SBASE_BUILD','build/sbase-all'))/'tsort'
        rows=command('sh','ports/cpkg/recipes/build.sh',pub,env=dict(os.environ,SDK_BUILD=sdk,REPO_URL=url))

        payload=d/'blob';payload.write_bytes(os.urandom(2500000)+bytes(500000))
        def data(version):return command('python3','tools/cpkg.py','build','--data','--name','blob','--version',version,'--license','ISC','--description','Data fixture','--url',url,'--notice','ports/cpkg/recipes/LICENSE','--binary',payload,'--output',pub)
        blobs=data('1.0.0')
        third=command('python3','tools/cpkg.py','build','--name','fixture','--version','1.2.0','--license','MIT','--description','Dependency fixture','--deps','calweek>=1.0.0','--url',url,'--notice','ports/sbase/LICENSE','--binary',tsort,'--output',pub)
        testing=d/'testing';testing.write_bytes(third+blobs)
        command('python3','tools/cpkg.py','sign','testing','1',testing,key,pub/'testing')
        records=d/'records';records.write_bytes(rows)
        def sign(seq):command('python3','tools/cpkg.py','sign','test',str(seq),records,key,pub/'index')
        sign(1)

        build=d/'build';build.mkdir()
        for name in ('kernel.bin','diskboot.bin','mbr.bin'):(build/name).symlink_to(ROOT/'build'/name)
        modulus=bytes.fromhex(command('openssl','rsa','-in',key,'-modulus','-noout').decode().strip().split('=')[1])
        additions={'/etc/ca.der':command('openssl','x509','-in',cert,'-outform','DER'),'/etc/cpkg/keys/test':modulus,
                   '/etc/cpkg/repos.conf':f'on|test|{url}/index|test|10.0.2.2\non|testing|{url}/testing|test|10.0.2.2\noff|disabled|https://disabled.invalid/index|unknown\n'.encode()}
        original=rows.decode().splitlines()
        row=next(x for x in original if x.startswith('tsort|')).split('|')
        local=(pub/(row[9]+'.cpkg')).read_bytes()
        additions['/home/local.cpkg']=local
        additions['/home/corrupt.cpkg']=local[:-1]+bytes([local[-1]^255])

        raw=bytearray(zlib.decompress(local));pos=0
        while raw[pos:pos+6]!=b'usr/lo':
            size=int(raw[pos+124:pos+136].strip(b'\0 '),8)
            pos+=512+((size+511)//512)*512
        invalid=[]
        for case in ('path','symlink','duplicate'):
            blob=bytearray(raw)
            if case=='path':blob[pos:pos+2]=b'..'
            if case=='symlink':blob[pos+156]=ord('2')
            if case=='duplicate':
                size=int(raw[pos+124:pos+136].strip(b'\0 '),8)
                end=pos+512+((size+511)//512)*512
                blob[end:end]=raw[pos:end]
            blob[pos+148:pos+156]=b' '*8
            blob[pos+148:pos+156]=b'%06o\0 '%sum(blob[pos:pos+512])
            bad=zlib.compress(blob);badrow=row.copy()
            badrow[8:10]=[str(len(bad)),digest(bad)]
            badrow[11]=url+'/'+digest(bad)+'.cpkg'
            additions['/home/'+case+'.cpkg']=bad;invalid.append('|'.join(badrow))
        (d/'fill.c').write_text(r'''#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
static char b[8192];
int main(int argc,char **argv){
 if(argc!=2)return 1;
 if(!strcmp(argv[1],"lock")){int f=open("/var/db/cpkg/.lock",O_RDWR);if(f<0||flock(f,LOCK_EX))return 7;execl("/bin/cpkg","cpkg","clean",(char*)0);return 8;}
 if(!strcmp(argv[1],"blocks")){
 int f=open("/home/fill",O_CREAT|O_EXCL|O_WRONLY,0600);if(f<0)return 2;
 while(write(f,b,8192)==8192);while(write(f,b,1024)==1024);
 if(errno!=ENOSPC)return 3;return close(f);}
 for(int i=0;i<1024;i++){char path[40];sprintf(path,"/home/i%d",i);
 if(!strcmp(argv[1],"clear")){if(unlink(path))return errno==ENOENT?0:4;}
 else {int f=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
 if(f<0)return errno==ENOSPC?0:5;close(f);}}
 return 6;}
''')
        command(sdk+'/kcc','-I','libc/include','-c',d/'fill.c','-o',d/'fill.o')
        command(sdk+'/kcc','--link',d/'fill.o',sdk+'/start.o',sdk+'/libc.mxa','-o',d/'fill')
        additions['/bin/testfill']=(d/'fill').read_bytes()
        for name in ('cpkg','httpsget'):additions['/bin/'+name]=(Path(sdk)/name).read_bytes()
        additions['/home/test-reserved']=bytes(6*1024*1024)
        for i in range(430):additions[f'/home/reserved/i{i}']=b''
        pack=(ROOT/'build/root').read_bytes();at=0
        with (build/'root').open('wb') as out:
            while at<len(pack):
                n,k=struct.unpack_from('<I64s',pack,at);end=at+68+n
                if k.rstrip(b'\0').decode() not in additions:out.write(pack[at:end])
                at=end
            for k,v in additions.items():out.write(struct.pack('<I64s',len(v),k.encode())+v)
        installer=runpy.run_path('tools/install.py');disk=d/'disk.img'
        installer['main'].__globals__['ROOT']=d
        sys.argv=['install',str(disk),'--fs-mib','20'];installer['main']()
        def boot():return Guest(d,int(os.environ.get("CPKG_RAM","32")),disk=disk,network=True,cpu='max',timeout=120,diskboot=True)
        def ok(vm,s):expect(vm.cmd(s+'; echo $?').splitlines()[-1],'0')
        with boot() as vm:
            vm.prompt();includes(vm.cmd('cat /kern/storage'),'minix-v3-readwrite')
            vm.cmd('dhclient ether0')
            includes(vm.cmd('cpkg help'),'install NAME')

            includes(vm.cmd('cpkg install make; echo $?'),'no such package','1\n')
            ok(vm,'cpkg update')
            includes(vm.cmd('cpkg install absent; echo $?'),'no such package','1\n')
            includes(vm.cmd('cpkg search | tr -s " "'),'tsort 1.0.0')
            includes(vm.cmd('cpkg list | cat'),'tsort\n');includes(vm.cmd('cpkg list'),' packages, * is installed\n')
            includes(vm.cmd('cpkg search nosuchthing; echo $?'),'no package matches','1\n')
            includes(vm.cmd('cpkg info make'),'Name          make','Version       1.0.0','Installed     no')
            for name in ('make','sed','paste','sha256sum'):ok(vm,'cpkg install '+name)
            expect(vm.cmd("printf 'all:\n\techo built\n' > /tmp/M; make -s -f /tmp/M".replace('\n','\\n').replace('\t','\\t')),'built\n')
            expect(vm.cmd("echo cat | sed s/cat/dog/ > /tmp/result; paste /tmp/result"),'dog\n')
            includes(vm.cmd('sha256sum /tmp/result'),digest(b'dog\n'))
            for name in ('make','sed','paste','sha256sum'):ok(vm,'cpkg remove '+name)
            for name, invocation, result in (
                ('dc', "echo '6 7 * p' | dc", '42\n'),
                ('expr', 'expr 12 + 30', '42\n'),
                ('tar', 'cd /tmp; echo archived > tfile; tar -cf sample.tar tfile; rm tfile; tar -xf sample.tar; cat tfile', 'archived\n'),
            ):
                ok(vm,'cpkg install '+name)
                expect(vm.cmd(invocation),result)
                ok(vm,'cpkg verify');ok(vm,'cpkg remove '+name)
            cal=next(r.split('|')[9] for r in original if r.startswith('cal|'))
            ok(vm,'echo damaged > /var/cache/cpkg/'+cal[:32])
            ok(vm,'cpkg install fixture')
            listing=vm.cmd('cpkg installed');includes(listing,'fixture 1.2.0-1 M','calweek 1.0.0-1 A','cal 1.0.0-1 A')
            ok(vm,'cpkg remove fixture');ok(vm,'cpkg install calweek')
            ok(vm,'testfill blocks');includes(vm.cmd('cpkg install blob; echo $?'),'not enough disk space','1\n');ok(vm,'rm /home/fill')
            includes(vm.cmd('cpkg install blob; echo $?'),'blob 1.0.0-1 100%','installed blob 1.0.0-1','0\n')
            includes(vm.cmd('sha256sum /usr/local/share/blob || cpkg install sha256sum && sha256sum /usr/local/share/blob'),digest(payload.read_bytes()))
            expect(vm.cmd('ls /usr/local/bin/blob; echo $?').splitlines()[-1],'1');ok(vm,'cpkg verify')
            ok(vm,'cpkg remove blob');ok(vm,'cpkg remove sha256sum');expect(vm.cmd('ls /usr/local/share'),'');ok(vm,'cpkg clean')
            includes(vm.cmd('cpkg installed'),'cal 1.0.0-1 A','calweek 1.0.0-1 M')
            ok(vm,'calweek > /tmp/output')
            ok(vm,'cpkg verify')
            includes(vm.cmd('cpkg remove cal; echo $?'),'package is required','1\n')
            saved=(pub/'index').read_bytes();(pub/'index').write_bytes(bytes([saved[0]^1])+saved[1:])
            includes(vm.cmd('cpkg update; echo $?'),'invalid index signature','1\n')
            sign(0);includes(vm.cmd('cpkg update; echo $?'),'rollback','1\n')
            records.write_text('\n'.join(original+invalid)+'\n')
            sign(2);ok(vm,'cpkg update')
            includes(vm.cmd('cpkg install /home/path.cpkg; echo $?'),'unexpected tar member','1\n')
            for case in ('symlink','duplicate'):
                includes(vm.cmd(f'cpkg install /home/{case}.cpkg; echo $?'),'cpkg:', '1\n')
            includes(vm.cmd('cpkg install /home/corrupt.cpkg; echo $?'),'trusted catalog','1\n')
            cycle=row.copy();cycle[5]='tsort>=1.0.0'
            records.write_text('|'.join(cycle)+'\n');sign(3);ok(vm,'cpkg update')
            includes(vm.cmd('cpkg install tsort; echo $?'),'dependency cycle','1\n')
            cycle[4]='85';records.write_text('|'.join(cycle)+'\n');sign(4)
            includes(vm.cmd('cpkg update; echo $?'),'incompatible package','1\n')
            records.write_bytes(rows);sign(5);ok(vm,'cpkg update')
            ok(vm,'touch /usr/local/bin/tsort')
            includes(vm.cmd('cpkg install /home/local.cpkg; echo $?'),'unmanaged file','1\n')
            ok(vm,'rm /usr/local/bin/tsort')
            ok(vm,'ln -s /bin/ls /usr/local/bin/tsort')
            includes(vm.cmd('cpkg install /home/local.cpkg; echo $?'),'unmanaged file','1\n')
            ok(vm,'rm /usr/local/bin/tsort')
            includes(vm.cmd('testfill lock; echo $?'),'database busy','1\n')
            ok(vm,'cpkg clean')
            ok(vm,'testfill blocks')
            includes(vm.cmd('cpkg install /home/local.cpkg; echo $?'),'1\n')
            ok(vm,'rm /home/fill')
            ok(vm,'testfill inodes')
            includes(vm.cmd('cpkg install /home/local.cpkg; echo $?'),'1\n')
            ok(vm,'testfill clear')
            ok(vm,'cpkg clean')
            pause.add('/'+row[9]+'.cpkg')
            vm.p.stdin.write(b'cpkg install tsort\n');vm.p.stdin.flush()
            assert waiting.wait(20),'did not reach payload transfer'
            vm.p.stdin.write(b'\x03');vm.p.stdin.flush();resume.set()
            vm.prompt()
            assert vm.cmd('echo $?')!='0\n','interrupted install succeeded'
            expect(set(vm.cmd('ls /usr/local/bin').splitlines()),{'cal','calweek'})
            ok(vm,'cpkg clean')
            ok(vm,'cpkg install /home/local.cpkg')
            ok(vm,'cpkg verify')
            extra=command('python3','tools/cpkg.py','build','--name','tsort','--version','1.10.0','--license','MIT','--description','Topological sort','--url',url,'--notice','ports/sbase/LICENSE','--binary',tsort,'--output',pub)
            records.write_bytes(rows+extra);sign(6);ok(vm,'cpkg update');ok(vm,'cpkg upgrade')
            includes(vm.cmd('cpkg installed'),'tsort 1.10.0-1 M')
            ok(vm,'cpkg rollback tsort');includes(vm.cmd('cpkg installed'),'tsort 1.0.0-1 M');ok(vm,'cpkg verify')
            includes(vm.cmd('cpkg info tsort'),'Version       1.10.0','Installed     1.0.0-1')
            ok(vm,'cpkg upgrade');includes(vm.cmd('cpkg installed'),'tsort 1.10.0-1 M')
            includes(vm.cmd('cpkg rollback cal; echo $?'),'no previous version','1\n')
            ok(vm,'mv /etc/cpkg/keys/test /home/saved-key')
            includes(vm.cmd('cpkg update; echo $?'),'keys/test','1\n')
            ok(vm,'mv /home/saved-key /etc/cpkg/keys/test')
            ok(vm,'touch /var/db/cpkg/.journal')
            includes(vm.cmd('cpkg clean; echo $?'),'cpkg:', '1\n')
            ok(vm,'rm /var/db/cpkg/.journal')

            ok(vm,"printf %s -tsort > /var/db/cpkg/.journal")
            ok(vm,'rm /usr/local/bin/tsort')
            vm.cmd('sync')
        with boot() as vm:
            vm.prompt();includes(vm.cmd('cpkg verify; echo $?'),'pending transaction','1\n')
            ok(vm,'cpkg clean');ok(vm,'cpkg verify');ok(vm,'calweek > /tmp/output')
            ok(vm,'cpkg remove calweek');ok(vm,'cpkg remove cal');ok(vm,'cpkg clean')
            expect(vm.cmd('cpkg installed'),'')
        print('Native persistent cpkg signed repository, dependencies and reboot PASS')
