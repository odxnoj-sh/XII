import json,os,select,socket,struct,subprocess,time,zlib
from pathlib import Path
class AMD64Guest:
    def __init__(self,temp,ram=16,disk=None,network=False,cpu='qemu64',timeout=20,lanfd=None,diskboot=False):
        self.qpath=Path(temp)/'qmp'
        self.first_prompt=True
        self.timeout=timeout
        self.p=subprocess.Popen(['qemu-system-x86_64','-accel','tcg','-cpu','qemu64','-m','256','-display','none','-monitor','none','-serial','stdio','-no-reboot','-object','memory-backend-ram,id=ram,size=256M,reserve=off','-machine','memory-backend=ram','-cdrom',str(Path('dist/kinix-amd64-dev.iso').resolve()),'-boot','d','-qmp',f'unix:{self.qpath},server=on,wait=off']+(['-nic','none'] if not network else ['-netdev','user,id=lan','-device','rtl8139,netdev=lan,id=ether0']),stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
        self.sock=socket.socket(socket.AF_UNIX)
        for _ in range(100):
            try:self.sock.connect(str(self.qpath));break
            except (FileNotFoundError,ConnectionRefusedError):time.sleep(.02)
        self.q=self.sock.makefile('rwb',buffering=0)
        self.q.readline()
        self.qmp('qmp_capabilities')
    def qmp(self,cmd,args=None):
        req={'execute':cmd}
        if args:req['arguments']=args
        self.q.write(json.dumps(req).encode()+b'\n')
        while True:
            msg=json.loads(self.q.readline())
            if 'error' in msg:raise RuntimeError(msg)
            if 'return' in msg:return msg['return']
    def prompt(self):
        out=b'';limit=time.monotonic()+self.timeout
        while not out.endswith(b'# '):
            remain=limit-time.monotonic()
            if remain<=0 or not select.select([self.p.stdout],[],[],remain)[0]:raise RuntimeError('prompt timeout '+repr(out[-300:]))
            data=os.read(self.p.stdout.fileno(),8192)
            if not data:raise RuntimeError('guest stopped '+repr(out[-300:]))
            out+=data
        text=out[:-2].replace(b'\r',b'').decode('utf-8','surrogateescape')
        if self.first_prompt:
            self.first_prompt=False
            if b'Kinix 0.1' not in out:
                raise AssertionError(f'boot greeting missing: {text!r}')
            return ''
        return text
    def cmd(self,line):
        self.p.stdin.write(line.encode()+b'\n');self.p.stdin.flush()
        out=self.prompt()
        if not out.startswith(line+'\n'):raise AssertionError(repr(out[:200]))
        return out[len(line)+1:]
    def __enter__(self):return self
    def __exit__(self,*exc):
        self.p.terminate()
        try:self.p.wait(timeout=2)
        except subprocess.TimeoutExpired:self.p.kill();self.p.wait()
        self.q.close();self.sock.close()

def reconstruct_virtual(img):
    W,H=640,480
    out=bytearray(W*H*3)
    for y in range(H):
        py=min(599,(y*600+479)//480)
        for x in range(W):
            px=min(799,(x*800+639)//640)
            at=(py*800+px)*3
            out[(y*W+x)*3:(y*W+x+1)*3]=img[at:at+3]
    return bytes(out)

def graphical(Guest,tmp,ram,save=None):
    with Guest(tmp,ram) as vm:
        vm.prompt()
        def resources():
            return vm.cmd('mem'), vm.cmd('df'), len(vm.cmd('ls /proc').splitlines())
        before=resources()
        vm.p.stdin.write(b'wm --defaults -r 640x480 -s 1\n');vm.p.stdin.flush();time.sleep(1.5)
        def shot(name):
            p=Path(tmp).resolve()/'display.ppm'
            vm.qmp('screendump',{'filename':str(p)})
            magic,dims,depth,img=p.read_bytes().split(b'\n',3)
            assert magic==b'P6' and depth==b'255' and dims==b'800 600',dims
            if not save:return
            data=reconstruct_virtual(img)
            def chunk(tag,body):
                return struct.pack('>I',len(body))+tag+body+struct.pack('>I',zlib.crc32(tag+body))
            rows=b''.join(b'\0'+data[i:i+1920] for i in range(0,len(data),1920))
            Path(save).mkdir(parents=True,exist_ok=True)
            (Path(save)/(name+'.png')).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>2I5B',640,480,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b''))
        def key(code):
            vm.qmp('human-monitor-command',{'command-line':'sendkey '+code+' 10'});time.sleep(.08)
        key('meta_l-ret');time.sleep(1.0)
        key('meta_l-q');time.sleep(.6)
        key('meta_l-ret');time.sleep(1.0)
        shot('wm-amd64-new')
        key('meta_l-shift-q');time.sleep(1.2)
        vm.prompt()
        after=resources()
        assert after==before,(before,after)
        assert 'xsh' not in vm.cmd('ps') and 'wm' not in vm.cmd('ps')
        print('AMD64 WM: keyboard window lifecycle, framebuffer output, quit and cleanup PASS')
if __name__=='__main__':
    import tempfile
    with tempfile.TemporaryDirectory() as td:
        graphical(AMD64Guest, Path(td).resolve(), 32, 'dist/screenshots')
