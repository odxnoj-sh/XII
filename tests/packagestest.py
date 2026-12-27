#!/usr/bin/env python3
"""Install, run and remove every x86_64 package in build/packages through cpkg."""
import functools
import http.server
import json
import os
from pathlib import Path
import re
import select
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import tomllib

ROOT=Path(__file__).resolve().parent.parent
WORK=ROOT/'build/packages'
KEYS={'up':'\x1b[A','down':'\x1b[B','right':'\x1b[C','left':'\x1b[D'}

class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self,*_):pass

class Guest:
    def __init__(self,number,folder,plain,shots):
        self.shots,self.path=shots,Path(folder)/f'qmp{number}'
        self.p=subprocess.Popen(['qemu-system-x86_64','-accel','kvm','-cpu','host','-m','384M','-display','none',
            '-monitor','none','-serial','stdio','-no-reboot','-cdrom',str(ROOT/'dist/xii-amd64-dev.iso'),'-boot','d','-nic','user,model=e1000',
            '-audiodev','none,id=a','-device','intel-hda','-device','hda-output,audiodev=a','-qmp',f'unix:{self.path},server=on,wait=off'],
            stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
        self.until()
        while 'lease bound' not in self.command('ifconfig ether0'):time.sleep(.2)
        for name,target in (('ca.der','/etc/ca.der'),('key','/etc/cpkg/keys/test'),('repos.conf','/etc/cpkg/repos.conf')):
            text=self.command(f'httpget -o {target} http://10.0.2.2:{plain}/{name} && chmod 644 {target} && echo fetched')
            assert '\nfetched\n' in text,text
        self.command('mkdir /home/test && cd /home/test')
    def until(self,timeout=60,ending=rb'# $'):
        out=b''
        end=time.monotonic()+timeout
        while not re.search(ending,out):
            left=end-time.monotonic()
            if left<=0 or not select.select([self.p.stdout],[],[],left)[0]:
                raise TimeoutError(out)
            data=os.read(self.p.stdout.fileno(),65536)
            if not data:
                raise RuntimeError('guest stopped')
            out+=data
        return out
    def quiet(self,limit):
        out=b''
        end=time.monotonic()+limit
        while time.monotonic()<end and select.select([self.p.stdout],[],[],.25 if out else limit)[0]:
            data=os.read(self.p.stdout.fileno(),65536)
            if not data:
                raise RuntimeError('guest stopped')
            out+=data
        return out
    def write(self,data):
        self.p.stdin.write(data.encode() if isinstance(data,str) else data)
        self.p.stdin.flush()
    def command(self,line,timeout=60):
        self.write(line+'\n')
        return self.until(timeout).decode('utf-8','replace').replace('\r','')
    def qmp(self,command,**arguments):
        with socket.socket(socket.AF_UNIX) as s:
            s.connect(str(self.path))
            f=s.makefile('rwb',buffering=0)
            f.readline()
            for request in ({'execute':'qmp_capabilities'},{'execute':command,'arguments':arguments}):
                f.write(json.dumps(request).encode()+b'\n')
                while b'return' not in (reply:=f.readline()):
                    if b'error' in reply:raise RuntimeError(reply)
    def close(self):
        self.p.kill()
        self.p.wait()

def plain_text(data):
    text=re.sub(r'\x1b\[[0-9;?]*[A-Za-z@]|\x1b[()][0B]|\x1b[78=>MD]','',data.decode('utf-8','replace'))
    return text.replace('\r','')

def check(guest,name,entry):
    text=guest.command(f'cpkg install {name}',90)
    if not re.search(rf'^{re.escape(name)} ',guest.command('cpkg installed'),re.M):
        return 'install failed: '+text[-300:]
    if 'test' in entry:
        line,*inputs,expected=entry['test']
        guest.write(line+'; echo exit-$?\n')
        seen=b''
        for step in inputs:
            seen+=guest.quiet(1.5)
            if step=='!':
                if guest.shots:guest.qmp('screendump',filename=f'{guest.shots}/{name}.ppm')
            elif step.startswith('key '):
                guest.qmp('send-key',keys=[{'type':'qcode','data':step[4:]}],**{'hold-time':100})
            else:
                guest.write(bytes([ord(step[1])&31]) if re.fullmatch(r'\^.',step) else KEYS.get(step,step))
        try:
            if not re.search(rb'exit-\d+\r?\n',seen):
                seen+=guest.until(45,rb'(?s)(exit-\d+\r?\n|\^C).*# $')
        except TimeoutError as error:
            return 'did not exit: '+plain_text(seen+error.args[0])[-600:]
        text=plain_text(seen)
        if not re.search(expected,text.partition('\n')[2],re.S):
            return f'expected {expected!r}: '+text[-600:]
    text=guest.command(f'cpkg remove {name}')
    if re.search(rf'^{re.escape(name)} ',guest.command('cpkg installed'),re.M):
        return 'remove failed: '+text[-300:]
    left=re.findall(r'^(\S+) \S+ [MA]$',guest.command('cpkg installed'),re.M)
    if left:guest.command('cpkg remove '+' '.join(left))
    guest.command('cpkg clean; cd /; rm -rf /home/test; mkdir /home/test; cd /home/test')

def main():
    shots=os.environ.get('SHOTS')
    with (ROOT/'ports/packages/packages.toml').open('rb') as f:
        packages=tomllib.load(f)['package']
    names=sys.argv[1:] or [x for x in packages if 'test' in packages[x]]
    with tempfile.TemporaryDirectory(prefix='xii-packages-') as folder:
        d=Path(folder)
        site=d/'site'
        site.mkdir()
        run=functools.partial(subprocess.run,check=True,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
        key,cert,tls=d/'key.pem',d/'cert.pem',d/'tls.pem'
        run(['openssl','genrsa','-out',key,'2048'])
        run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',tls,'-out',cert,'-subj','/CN=repo.test','-days','2',
            '-addext','subjectAltName=DNS:repo.test'])
        secure=http.server.ThreadingHTTPServer(('127.0.0.1',0),functools.partial(Quiet,directory=site))
        context=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert,tls)
        secure.socket=context.wrap_socket(secure.socket,server_side=True)
        plain=http.server.ThreadingHTTPServer(('127.0.0.1',0),functools.partial(Quiet,directory=site))
        for server in (secure,plain):
            threading.Thread(target=server.serve_forever,daemon=True).start()
        url=f'https://repo.test:{secure.server_address[1]}'
        (d/'records').write_text(''.join(line.rpartition('|')[0]+'|'+url+'/'+line.rstrip('\n').rpartition('/')[2]+'\n'
            for line in (WORK/'records').read_text().splitlines(True)))
        for asset in (WORK/'assets').iterdir():
            (site/asset.name).symlink_to(asset)
        run([sys.executable,ROOT/'tools/cpkg.py','sign','test','1',d/'records',key,site/'index'])
        (site/'ca.der').write_bytes(run(['openssl','x509','-in',cert,'-outform','DER']).stdout)
        (site/'key').write_bytes(bytes.fromhex(run(['openssl','rsa','-in',key,'-modulus','-noout']).stdout.decode().strip().split('=')[1]))
        (site/'repos.conf').write_text(f'on|test|{url}/index|test|10.0.2.2\n')
        queue=sorted(names,key=lambda x:sum(map(len,packages[x].get('test',()))))
        failed=[]
        lock=threading.Lock()
        def work(number):
            guest=None
            try:
                while True:
                    with lock:
                        if not queue:return
                        name=queue.pop()
                    if not guest:
                        guest=Guest(f'{number}-{name}',folder,plain.server_address[1],shots)
                        text=guest.command('cpkg update')
                        assert ' packages for ' in text,text
                    result=check(guest,name,packages[name])
                    if result:
                        guest.close()
                        guest=None
                    with lock:
                        print(f'{name}: {result or "PASS"}',flush=True)
                        if result:failed.append(name)
            except Exception as error:
                with lock:
                    print(f'guest {number}: {error!r}',flush=True)
                    failed.append(f'guest {number}')
            finally:
                if guest:guest.close()
        workers=[threading.Thread(target=work,args=(i,)) for i in range(int(os.environ.get('GUESTS','5')))]
        for worker in workers:worker.start()
        for worker in workers:worker.join()
    print(f'{len(names)} packages tested, {len(failed)} failed {" ".join(failed)}')
    return bool(failed)

if __name__=='__main__':raise SystemExit(main())
