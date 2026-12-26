from pathlib import Path as _Path
import sys as _sys
_sys.path.append(str(_Path(__file__).resolve().parent.parent / "tools"))
import hashlib,json,os,re,select,shutil,socket,struct,subprocess,tempfile,time,traceback,unicodedata
from pathlib import Path
from size import measure
if not shutil.which("qemu-system-i386"):
    raise SystemExit("QEMU unavailable: guest acceptance tests NOT RUN")
iso=Path('dist/xii.iso')
results=[]
GREETING="XII 0.2.1\nType help for available commands.\n"
def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
class Guest:
    def __init__(self,temp,ram=16,disk=None,network=False,cpu='pentium3',timeout=20,lanfd=None,diskboot=False):
        self.qpath=Path(temp)/'qmp'
        self.first_prompt=True
        self.timeout=timeout
        self.p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu',cpu,'-m',str(ram)+'M','-cdrom',str(iso),'-boot',('c' if diskboot else 'd'),'-display','none','-monitor','none','-serial','stdio','-no-reboot','-qmp',f'unix:{self.qpath},server=on,wait=off']+(['-netdev',('user,id=lan' if lanfd is None else f'socket,id=lan,fd={lanfd}'),'-device','rtl8139,netdev=lan,id=ether0'] if network else ['-nic','none'])+(['-drive',f'file={disk},format=raw,if=ide,index=0'] if disk else []),stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,pass_fds=(() if lanfd is None else (lanfd,)))
        self.sock=socket.socket(socket.AF_UNIX)
        for i in range(100):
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
            if text!=GREETING:raise AssertionError(f'boot greeting: {text!r}')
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
def test(name,fn):
    try:fn()
    except Exception as e:
        results.append({'test':name,'pass':False,'error':str(e)});raise
    results.append({'test':name,'pass':True})
def expect(actual,wanted):
    if actual!=wanted:raise AssertionError(f'expected {wanted!r}, got {actual!r}')
def includes(actual,*parts):
    for part in parts:
        if part not in actual:raise AssertionError(f'missing {part!r} in {actual!r}')
def cmdtest(name,line,want):
    test(name,lambda:expect(g.cmd(line),want))
def keyboard():
    for c in 'echo vga\n':
        code={' ':'spc','\n':'ret'}.get(c,c)
        g.qmp('human-monitor-command',{'command-line':'sendkey '+code+' 10'})
        time.sleep(.025)
    expect(g.prompt(),'echo vga\nvga\n')
    ppm=Path(tmp)/'vga.ppm'
    g.qmp('screendump',{'filename':str(ppm)})
    magic,dimensions,depth,pixels=ppm.read_bytes().split(b'\n',3)
    expect((magic,dimensions,depth),(b'P6',b'960 550',b'255'))
    glyphs=Path('build/gallant').read_bytes()
    for col,ch in enumerate('echo vga',2):
        for y in range(22):
            row=0
            for x in range(12):
                i=3*((44+y)*960+col*12+x)
                row=(row<<1)|bool(max(pixels[i:i+3]))
            at=((ord(ch)-32)*22+y)*2
            expect(row<<4,int.from_bytes(glyphs[at:at+2],'big'))
def timing(vm):
    start=time.monotonic()
    expect(vm.cmd('sleep 1'),'')
    elapsed=time.monotonic()-start
    assert elapsed>=0.8, f'sleep too short: {elapsed:.3f}s'

def foreground_interrupt():
    for line in ('sleep 30', 'sleep 30 | cat', "sh -c 'sleep 30'"):
        g.p.stdin.write(line.encode()+b'\n');g.p.stdin.flush()
        time.sleep(.3)
        g.p.stdin.write(b'\x03');g.p.stdin.flush()
        out=g.prompt()
        includes(out,line+'\n','^C\n')
        expect(g.cmd('echo $?'),'130\n')
        expect(g.cmd('sleep 1'),'')
        listing=g.cmd('ps');assert 'sleep' not in listing, listing
        expect(g.cmd('echo alive'),'alive\n')

    g.p.stdin.write(b'\x03');g.p.stdin.flush()
    expect(g.prompt(),'^C\n')
    expect(g.cmd('echo $?'),'130\n')

def installed_bin_names():


    args = ['make', '-s', '--no-print-directory']
    config = Path('build/mxbase-config')
    if config.is_file():
        mode = config.read_text().strip()
        if mode not in ('0', '1'):
            raise ValueError('invalid built sbase mode: ' + repr(mode))
        args.append('SBASE_DEFAULT=' + mode)
    args += ['--eval', '.PHONY: mx-test-manifest\nmx-test-manifest:\n\t@printf "%s\\n" $(BINS) $(NETBINS) $(EXTRABINS) $(SBASE_BINS)', 'mx-test-manifest']
    paths = [Path(p) for p in subprocess.check_output(args, text=True).splitlines() if p]
    paths += [p for p in Path('root/bin').glob('*') if p.is_file()]
    names = [p.name for p in paths]
    assert names and len(names) == len(set(names)), ('invalid executable manifest', names)
    return set(names)

def namespace():
    for path,names in [('/',('bin','dev','etc','home','kern','proc','tmp','usr','var')),('/var',('cache','db','log','run')),('/bin',installed_bin_names()),('/dev',('cons','null','zero','kbd','serial','fb','mouse','vga','pts')),('/kern',('arch','boot','cpu','devices','files','frames','hostname','interrupts','memory','scheduler','storage','syscalls','trace','tracectl','uptime','version','power','rtc','heap','identity','limits','network','tracesummary','pci','partitions'))]:
        expect(set(g.cmd('ls '+path).splitlines()),set(names))
    procs=g.cmd('ls /proc').splitlines()
    assert '1' in procs and len(procs)==3 and all(p.isdigit() for p in procs),procs
def inspect():
    for f,keys in {'cpu':['vendor ','signature '],'memory':['reserved ','allocated ','free '],'uptime':['ticks ','hz 100'],'scheduler':['switches '],'interrupts':['irq0 '],'syscalls':['read ','exec '],'files':['open_files '],'devices':['kbd i8042'],'boot':['e820_entries '],'storage':['state absent']}.items():
        includes(g.cmd('cat /kern/'+f),*keys)
    for f,keys in {'status':['pid 1\n','name init\n'],'maps':[' r user',' rw user'],'fd':['0 inode','1 inode','2 inode'],'cmdline':['/bin/init']}.items():includes(g.cmd('cat /proc/1/'+f),*keys)
    vals=dict(line.split() for line in g.cmd('mem').splitlines())
    assert int(vals['free'])+int(vals['allocated'])==int(vals['usable'])
    assert int(vals['usable'])+int(vals['reserved'])==int(vals['total'])
def imgconvert():
    g.cmd('printf "P3\\n2 2\\n255\\n255 0 0  0 255 0  0 0 255  255 255 0\\n" > /tmp/i.ppm')
    expect(g.cmd('img2ppm -a -s 2x2 /tmp/i.ppm /tmp/o.ppm; echo $?; cat /tmp/o.ppm'),
           '0\nP3\n2 2\n255\n255 0 0 0 255 0\n0 0 255 255 255 0\n')
def fetch():
    out=g.cmd('fetch -n');includes(out,'root@xii','os:','kernel:','arch:','cpu:','uptime:','memory:','shell:','procs:')
    assert '/\\__' not in out
    art=Path('root/usr/share/misc/mascot')
    if not art.exists():art=Path('root/usr/share/misc/mascot-default')
    logo=art.read_text(encoding='utf-8');expect(g.cmd('fetch -l'),logo)
    logo_lines=logo.splitlines()
    def cells(s):
        return sum(2 if unicodedata.east_asian_width(c) in 'WF' else 0 if unicodedata.combining(c) else 1 for c in s)
    full=g.cmd('fetch').splitlines()
    width=max(map(cells,logo_lines))
    label_col=1+width+3
    labels=['os:','kernel:','arch:','cpu:','uptime:','memory:','shell:','procs:']
    assert len(full)>8,full
    expect([row[:label_col].rstrip() for row in full[:2]], ["", ""])
    for row_idx,label in enumerate(labels,1):
        row=full[row_idx];start=row.index(label)
        assert cells(row[:start])==label_col,row
        assert row[start+len(label):start+8]==' '*(8-len(label)),row
        assert row[start+8:start+9] not in ('',' '),row
    for row_idx,line in enumerate(logo_lines,2):
        row=full[row_idx];label=labels[row_idx-1]
        assert row.startswith(" "+line),row
        assert row[1+len(line):row.index(label)]==' '*(label_col-1-cells(line)),row
    includes('\n'.join(full),'XII 0.2.1','root@xii','i686','/bin/sh')
    with tempfile.TemporaryDirectory() as t,Guest(t,cpu='qemu64,model-id=AMD Ryzen 7 PRO 3700U w/ Radeon Vega Mobile Gfx') as vm:
        vm.prompt();includes(vm.cmd('fetch -n'),'cpu:    AMD Ryzen 7 PRO 3700U\n')
    vertical=g.cmd('fetch -v').splitlines()
    expect(vertical[:len(logo_lines)],logo_lines)
    includes('\n'.join(vertical[len(logo_lines):]),'root@xii','i686','/bin/sh')

    env_rows=g.cmd('export XII_XSH=1; fetch').splitlines()
    assert len(env_rows)>=2+len(logo_lines)
    for row,line in zip(env_rows[2:],logo_lines):assert row.startswith(" "+line)





    blob=bytes.fromhex(Path('font/unicode.hex').read_text())
    acount=struct.unpack('<I',blob[:4])[0]
    for i in range(acount):
        glyph=blob[4+40*i:44+40*i]
        if glyph[:4] in (b'\x59\xfe\0\0',b'\x5a\xfe\0\0'):assert any(glyph[8::2]) and not any(glyph[9::2])
    gallant=Path('build/gallant').read_bytes()
    shape=lambda n:gallant[n*44:n*44+44]
    pat={bytes(44):' '};leftpat={};rightpat={}
    for c in range(32,127):pat[shape(c-32)]=chr(c)
    for i in range(acount):
        cp,w_=struct.unpack('<IB',blob[4+i*40:4+i*40+5]);left=shape(95+i*2);right=shape(96+i*2)
        if w_==2:leftpat.setdefault(left,[]).append(chr(cp));rightpat.setdefault(right,[]).append(chr(cp))
        else:pat[left]=chr(cp)
    def screenbands():
        ppm=Path(tmp)/'fetch.ppm';g.qmp('screendump',{'filename':str(ppm)})
        magic,dims,depth,pixels=ppm.read_bytes().split(b'\n',3)
        expect((magic,dims,depth),(b'P6',b'960 550',b'255'))
        def cellpat(y0,c):
            rows=bytearray()
            for y in range(22):
                row=0
                for x in range(12):
                    i2=3*((y0+y)*960+c*12+x);row=(row<<1)|bool(max(pixels[i2:i2+3]))
                rows+=(row<<4).to_bytes(2,'big')
            return bytes(rows)
        out=[]
        for r in range(25):
            y0=r*22;dec={};col=0
            while col<80:
                key=cellpat(y0,col);token=None;adv=1
                if key in leftpat and col+1<80:
                    cand=[t for t in rightpat.get(cellpat(y0,col+1),()) if t in leftpat[key]]
                    if cand:token=cand[0];adv=2
                dec[col]=token if token is not None else pat.get(key,'?');col+=adv
            out.append(dec)
        return out
    def findin(screen,want):return [r for r,dec in enumerate(screen) if all(dec.get(c)==t for c,t in want)]
    def wantfor(text,start=0):
        want=[];pos=start
        for t in text:want.append((pos,t));pos+=cells(t)
        return want
    def viafile(data):
        g.p.stdin.write(b'head -n 1 > /tmp/t.txt\n');g.p.stdin.flush();time.sleep(0.7)
        g.p.stdin.write(data+b'\n');g.p.stdin.flush();g.prompt()
        return g.cmd('cat /tmp/t.txt')
    screen=screenbands()
    for line in logo_lines:assert findin(screen,wantfor(' '+line)),line
    assert findin(screen,wantfor(' '+logo_lines[1])+wantfor('arch:',label_col))
    viafile("A／､Z".encode('utf-8'))
    assert findin(screenbands(),[(0,'A'),(1,'／'),(3,'､'),(4,'Z')])
    accented="ÀÉÎÖÜ àèêë áàâä íìîï óòôö úùûü ñç"
    assert viafile(accented.encode('utf-8'))==accented+'\n'
    assert findin(screenbands(),wantfor(accented)),'Latin-1 accented glyphs not rendered on the console'
    viafile(b'X\xffY');viafile(b'X\xe3\x81Y')
    assert len(findin(screenbands(),[(0,'X'),(1,'Y')]))>=2
    viafile(b'x'*79+"／END".encode('utf-8'))
    screen=screenbands();wrapped=findin(screen,wantfor('／END'));xs=findin(screen,wantfor('x'*79))
    assert wrapped and xs and xs[0]+1==wrapped[0],(wrapped,xs)
    g.cmd('seq 1 30');viafile("MARK／".encode('utf-8'))
    screen=screenbands();marker=findin(screen,wantfor('MARK／'));thirties=findin(screen,wantfor('30'))
    assert thirties and marker==[thirties[0]+2,thirties[0]+4],(marker,thirties)
    assert not findin(screen,wantfor(' '+logo_lines[1]))
    g.cmd('echo BEFORECLEAR');g.cmd('clear');g.cmd('echo AFTERCLEAR')
    screen=screenbands()
    assert findin(screen,wantfor('AFTERCLEAR'))==[1],findin(screen,wantfor('AFTERCLEAR'))
    assert not findin(screen,wantfor('BEFORECLEAR'))
    assert not findin(screen,wantfor('[2J[H'))
    expect(g.cmd('export XII_XSH='),'')

def core_stress():
    expect(g.cmd('mkdir /tmp/clean; mkdir /tmp/clean/a; mkdir /tmp/clean/a/b; echo payload >/tmp/clean/a/b/f; cp /tmp/clean/a/b/f /tmp/clean/a; mv /tmp/clean/a/b /tmp/clean/b; cat /tmp/clean/a/f /tmp/clean/b/f'),'payload\npayload\n')
    includes(g.cmd('mv /tmp/clean /tmp/clean/b/c; echo $?; test -d /tmp/clean/b; echo $?'),'1\n0\n')
    expect(g.cmd('rm -rf /tmp/clean; echo $?; test -e /tmp/clean; echo $?; rm -f /tmp/absent; echo $?'),'0\n1\n0\n')
    expect(g.cmd('echo first >/tmp/src; echo second >/tmp/dst; cp /tmp/src /tmp/dst; cat /tmp/dst; rm /tmp/src /tmp/dst'),'first\n')
    includes(g.cmd('rm -rf /; echo $?; test -d /bin; echo $?'),'1\n0\n')
    expect(g.cmd('mkdir /tmp/keep /tmp/links; echo kept >/tmp/keep/f; ln -s /tmp/keep /tmp/links/dir; ln -s nowhere /tmp/links/dead; ls /tmp/links; rm -r /tmp/links; echo $?; cat /tmp/keep/f; rm -r /tmp/keep; test -e /tmp/links; echo $?'),'dir\ndead\n0\nkept\n1\n')

    def pages():
        return int(dict(line.split() for line in g.cmd('cat /kern/files').splitlines())['regular_ram_pages'])
    before=pages()
    expect(g.cmd('mkdir /tmp/stress; echo abc >/tmp/stress/f'),'')
    for i in range(12):
        expect(g.cmd('cp /tmp/stress/f /tmp/stress/g; cat /tmp/stress/g >> /tmp/stress/f; rm /tmp/stress/g'),'')
    expect(g.cmd('cat /tmp/stress/f | wc -c'),'16384\n')
    expect(g.cmd('rm -rf /tmp/stress'),'');expect(pages(),before)

def tracing():
    t=g.cmd('trace -r /bin/ls /');includes(t,'bin\n','syscall_enter readdir','syscall_exit readdir 1 ','syscall_exit readdir 0 ',' exec ',' exit ')
    t=g.cmd('trace -r /bin/ls /missing');includes(t,'syscall_exit stat -2 ')
def text():
    expect(g.cmd("printf 'b\\na\\na\\n' > /tmp/lines; sort /tmp/lines | uniq"),'a\nb\n')
    expect(g.cmd('grep -n a /tmp/lines | tail -n 1'),'3:a\n')
    expect(g.cmd('head -n 2 /tmp/lines | wc -l'),'2\n')
    expect(g.cmd("echo 'a:b' | cut -d: -f2 | tr b z | tee /tmp/output"),'z\n')
    expect(g.cmd("printf 'abc\\nab1\\nzabc\\n' | grep '^ab[a-z]*$' | tr a-z A-Z"),'ABC\n')
    expect(g.cmd("printf 'a\\nthird\\n.\\nw /tmp/edited\\nq\\n' | ed; cat /tmp/edited"),'6\nthird\n')
    expect(g.cmd('cat /tmp/output | od'),'7a 0a \n')
    files=' '.join(f'/tmp/tee-{i}' for i in range(21))
    expect(g.cmd(f"printf 'payload\\n' | tee {files}; echo $?; cat /tmp/tee-0 /tmp/tee-20"),'payload\n0\npayload\npayload\n')




    files=' '.join(f'/tmp/tee2-{i}' for i in range(72))
    out=g.cmd(f"printf 'payload\\n' | tee {files}; echo $?; cat /tmp/tee2-0")
    includes(out,'tee: open /tmp/tee2-61: Too many open files\n',
                'tee: open /tmp/tee2-71: Too many open files\n')
    if 'tee: open /tmp/tee2-0:' in out or 'tee: open /tmp/tee2-60:' in out:
        raise AssertionError(f'early tee descriptor failed: {out!r}')
    if not out.endswith('payload\n1\npayload\n'):
        raise AssertionError(f'missing tee payload/status/content: {out!r}')
def documented():
    out = g.cmd('help')
    lines = out.splitlines()
    assert lines[:4] == [
        'XII commands',
        '* = manual page; use "help NAME" or "man NAME" to read it.',
        'To install XII, run "setup-xii".',
        '',
    ], lines[:4]

    commands = []
    builtins = []
    for line in lines[4:]:
        if line.startswith('Shell builtins: '):
            builtins.extend(line[len('Shell builtins: '):].split())
        elif line:
            commands.extend(line.split())

    installed = installed_bin_names()
    manuals = {p.name for p in Path('root/usr/share/man').iterdir()}

    expected = {
        name + ('*' if name in manuals else '')
        for name in installed
    }
    expected_builtins = {
        name + ('*' if name in manuals else '')
        for name in ('cd', 'exit', 'export')
    }
    assert set(commands) == expected
    assert len(commands) == len(expected)
    assert set(builtins) == expected_builtins
    assert len(builtins) == len(expected_builtins)

    includes(g.cmd('help cat; help fetch; man cd; man exit; man export'),
             'cat [file ...]', 'fetch [-l | -n | -v]',
             'cd [directory]', 'exit [status]', 'export NAME=value')
def extras():
    includes(g.cmd('help'),'XII commands','* = manual page; use \"help NAME\" or \"man NAME\" to read it.','To install XII, run \"setup-xii\".','setup-xii*','help*','Shell builtins: cd*  exit*  export*')
    includes(g.cmd('help ls'),'ls [-al] [path ...]')
    expect(g.cmd('test -e /bin/welcome; echo $?; sh -c true; echo $?'),'1\n0\n')
    expect(g.cmd("printf 'abc\\ndef\\n' | rev"),'cba\nfed\n')
    expect(g.cmd("printf 'abc\\ndef\\n' | tac"),'def\nabc\n')
    expect(g.cmd("printf 'a\\tb\\n' | expand"),'a       b\n')
    expect(g.cmd("printf '        x\\n' | unexpand"),'\tx\n')
    expect(g.cmd("printf 'abcdefghij\\n' | fold -w 4"),'abcd\nefgh\nij\n')
    expect(g.cmd("printf 'a\\n\\nb\\n' | nl"),'     1\ta\n\n     2\tb\n')
    expect(g.cmd('seq 3'),'1\n2\n3\n')
    expect(g.cmd('seq 1 2 9'),'1\n3\n5\n7\n9\n')
    expect(g.cmd('seq 0.1 0.1 0.3'),'0.1\n0.2\n0.3\n')
    expect(g.cmd('seq -w 8 10'),'08\n09\n10\n')
    expect(g.cmd("printf 'abc' | cksum"),'1219131554 3\n')
    expect(g.cmd('which ls'),'/bin/ls\n')
    expect(g.cmd('which missing; echo $?'),'1\n')
def basic():
    expect(g.cmd('echo hello > /tmp/test; cat /tmp/test; cat /tmp/test | wc -c; echo hello > /dev/null'),'hello\n6\n')
    expect(g.cmd('mkdir /tmp/d; cd /tmp/d; pwd; echo text >a; ln a b; echo more >>b; cp a c; cmp b c && mv c d; cat d; rm a b d; cd /; rmdir /tmp/d; test -d /tmp/d || echo removed'),'/tmp/d\ntext\nmore\nremoved\n')
    expect(g.cmd('touch /tmp/ro; chmod 400 /tmp/ro; echo no >/tmp/ro; echo $?'),'redirection failed\n1\n')
    expect(g.cmd('cat /bin/sh | wc -c'),str(Path('build/bin/sh').stat().st_size)+'\n')
    expect(g.cmd('cat /dev/null | wc -c'),'0\n')
    expect(g.cmd('echo serial >/dev/serial'),'serial\n')
    t=g.cmd('ps; mem; uptime; uname; uname -m');includes(t,'1 /bin/init','allocated ','seconds ','XII\ni686\n')
def shell():
    expect(g.cmd("echo 'café猫'"),'café猫\n')
    expect(g.cmd('export MINIX=works; echo "$MINIX"\'!\'; false && echo bad; false || true; echo $?'),'works!\n0\n')
    expect(g.cmd("echo 'echo \"$MINIX\"' >/tmp/script; sh /tmp/script"),'works\n')
    expect(g.cmd('export PATH=/tmp; echo hidden; /bin/echo $?'),'echo: cannot execute\n127\n');expect(g.cmd('export PATH=/bin'),'')
    expect(g.cmd('missing-command 2>/tmp/err; echo $?; cat /tmp/err'), '127\nmissing-command: cannot execute\n')
    expect(g.cmd('missing-command 2>&1 | cat'), 'missing-command: cannot execute\n')
    expect(g.cmd('missing-command >/tmp/both 2>&1; cat /tmp/both'), 'missing-command: cannot execute\n')
    expect(g.cmd('missing-command 2>&1 >/tmp/onlyout; cat /tmp/onlyout'), 'missing-command: cannot execute\n')
    expect(g.cmd('echo hi >/tmp/first >/tmp/second; wc -c /tmp/first; cat /tmp/second'), '0 /tmp/first\nhi\n')
    expect(g.cmd('echo 2 >/tmp/arg; cat /tmp/arg'), '2\n')
    expect(g.cmd('echo "2">/tmp/quoted; cat /tmp/quoted'), '2\n')
    expect(g.cmd('echo hi 9>/tmp/unsupported; echo $?'), '')
    expect(g.cmd('echo $?'), '2\n')
def persist():
    disk=Path(tmp)/'home.img';shutil.copyfile('dist/xii.img',disk)
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('mkdir /home/d; echo first >/home/d/a; ln /home/d/a /home/b; sync; echo second >/home/d/a; sync; echo uncommitted >/home/d/a; cat /kern/storage'),'state ready\nsubtree /home\ngeneration 2\ncapacity_bytes 1048576\n')
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'');expect(vm.cmd('cat /home/b; echo linked >>/home/b; cat /home/d/a'),'second\nsecond\nlinked\n')
    with disk.open('r+b') as f:f.seek(2051*512);f.write(b'bad')
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'');includes(vm.cmd('cat /home/b; cat /kern/storage'),'first\n','generation 1\n')
    with disk.open('r+b') as f:f.write(b'unknown')
    before=sha(disk)
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'');includes(vm.cmd('cat /kern/storage; sync; echo $?'),'state unrecognized\n1\n')
    expect(sha(disk),before)
def missing_home():
    disk=Path(tmp)/'missing.img';shutil.copyfile('dist/xii.img',disk)
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('mkdir /home/d; echo kept >/home/d/f; sync; echo $?; cat /kern/storage'),'0\nstate ready\nsubtree /home\ngeneration 1\ncapacity_bytes 1048576\n')
        expect(vm.cmd('rm /home/d/f; rmdir /home/d; rmdir /home; echo $?; sync; echo $?; cat /kern/storage'),'0\n1\nstate ready\nsubtree /home\ngeneration 1\ncapacity_bytes 1048576\n')
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('cat /home/d/f; cat /kern/storage'),'kept\nstate ready\nsubtree /home\ngeneration 1\ncapacity_bytes 1048576\n')
def accounts():
    disk=Path(tmp)/'accounts.img'
    with disk.open('wb') as f:f.truncate(16*1024*1024)
    with Guest(tmp,32,disk,timeout=60) as vm:
        expect(vm.prompt(),'')
        includes(vm.cmd("printf '\\ntestbox\\nrootpw\\nrootpw\\ny\\nalice\\nsecret\\nsecret\\ny\\ny\\nn\\nn\\n4\\n\\ny\\n' | setup-xii --wizard"),
                 'XII installed to disk 1.\nTake out the CD or USB stick and reboot to start it.\n')
    with Guest(tmp,32,disk,diskboot=True,timeout=60) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('cat /etc/hostname'),'testbox\n')
        expect(vm.cmd('cat /kern/hostname'),'testbox\n')
        includes(vm.cmd('cat /etc/passwd'),'alice:x:1000:1000:alice:/home/alice:/bin/sh\n')
        includes(vm.cmd('cat /etc/group'),'alice:x:1000:\n')
        includes(vm.cmd('cat /etc/may.conf'),'permit alice\n')
        includes(vm.cmd('cat /etc/wm.conf'),'autostart = no\nlogin = no\nresolution = 1280x720\nwallpaper = weave\n')
        includes(vm.cmd("su alice -c 'id; whoami'"),'uid 1000\n','user alice\n','alice\n')
        includes(vm.cmd("su alice -c 'printf \"wrong\\n\" | may id; echo st $?'"),'may: incorrect password\n','st 1\n')
        includes(vm.cmd("su alice -c 'printf \"secret\\n\" | may id; echo st $?'"),'euid 0\n','egid 0\n','st 0\n')
        includes(vm.cmd("su alice -c 'printf \"wrong\\n\" | su root -c id; echo st $?'"),'su: incorrect password\n','st 1\n')
        includes(vm.cmd("su alice -c 'printf \"rootpw\\n\" | su root -c id; echo st $?'"),'uid 0\n','st 0\n')
        includes(vm.cmd("su alice -c 'printf \"secret\\nbrandnew\\nbrandnew\\n\" | passwd; echo st $?'"),'password updated\n','st 0\n')
        includes(vm.cmd("su alice -c 'printf \"brandnew\\n\" | may whoami; echo st $?'"),'alice\n','st 0\n')
def live_install():
    disk=Path(tmp)/'live-install.img'
    with disk.open('wb') as f:f.truncate(16*1024*1024)
    with Guest(tmp,32,disk,timeout=60) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('test -e /bin/setup-xii; echo $?'),'0\n')
        includes(vm.cmd("printf '\\n\\n\\nn\\nn\\n\\n\\ny\\n' | setup-xii --wizard"),
                 'XII installed to disk 1.\nTake out the CD or USB stick and reboot to start it.\n')
        expect(vm.cmd('test -e /bin/setup-xii; echo $?'),'1\n')
    with disk.open('rb') as f:
        header=f.read(512)
        assert header[432:440]==b'MXDISK1\0' and header[510:512]==b'\x55\xaa'
        kernel=Path('build/kernel.bin').read_bytes()
        f.seek(5*512);assert f.read(len(kernel))==kernel,'installed kernel differs from the built one'
    with Guest(tmp,32,disk,diskboot=True,timeout=60) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('test -e /bin/setup-xii; echo $?'),'1\n')
        expect(vm.cmd('cat /kern/storage'),'state minix-v3-readwrite\nsubtree /\nreadonly 0\n')
        expect(vm.cmd('echo installed > /home/test; sync; echo $?'),'0\n')
        expect(vm.cmd('kcc --version'),'kcc 0.1 (i386)\n')
    with Guest(tmp,32,disk,diskboot=True,timeout=60) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('cat /home/test'),'installed\n')
        expect(vm.cmd('cat /kern/storage'),'state minix-v3-readwrite\nsubtree /\nreadonly 0\n')
from nettest import network, github_release, letsencrypt, dhcp_timer
if _sys.argv[1:] == ['--cpkg']:
    from cpkgtest import run
    run(Guest,expect,includes)
    raise SystemExit(0)
if _sys.argv[1:] == ['--network']:
    with tempfile.TemporaryDirectory() as tmp:
        network(Guest,tmp,expect,includes)
    print('Native RTL8139 networking PASS')
    raise SystemExit(0)
if _sys.argv[1:] == ['--dhcp-renewal']:
    with tempfile.TemporaryDirectory() as tmp:
        dhcp_timer(Guest,tmp,expect,includes)
    raise SystemExit(0)
if _sys.argv[1:] == ['--letsencrypt']:
    with tempfile.TemporaryDirectory() as tmp:
        letsencrypt(Guest,tmp,expect,includes)
    raise SystemExit(0)
if _sys.argv[1:] == ['--github-release']:
    with tempfile.TemporaryDirectory() as tmp:
        github_release(Guest,tmp,expect,includes)
    raise SystemExit(0)
error=None
try:
    with tempfile.TemporaryDirectory(dir='build') as tmp:
        tmp=str(Path(tmp).resolve())
        with Guest(tmp) as g:
            test('BIOS ISO boot and interactive greeting, 16 MiB',lambda:expect(g.prompt(),''))
            test('PS/2 command and native 80x25 selected console glyph pixels',keyboard)
            cmdtest('VGA-only output without NIC','echo vga-only >/dev/vga; echo $?; test -d /net || echo no-net','0\nno-net\n')
            test('root, executable, device, kernel and process directories',namespace)
            test('runtime inspection and memory accounting',inspect)
            test('foreground Ctrl-C, pipeline cleanup and idle shell',foreground_interrupt)
            test('redirection, pipes, files, links, permissions and native commands',basic)
            test('shell environment, PATH, quotes, status, scripts and conditionals',shell)
            test('text processing pipelines',text)
            test('extra Unix utilities, help and non-interactive shell',extras)
            test('help lists every installed command and accurate manual markers',documented)
            from kcctest import compiler
            test('native kcc: compile, execute, arithmetic, recursion, output safety and errors',lambda:compiler(g,expect,includes))
            test('trace real syscall entry, success, EOF and failure',tracing)
            test('installed manuals',lambda:includes(g.cmd('man ls; man rm; man uname; man missing; echo $?'),'ls [-al]','rm [-rf]','uname [-a | -m]','man: no entry','1\n'))
            cmdtest('pathname expansion and quoting',"mkdir /tmp/glob; cd /tmp/glob; touch ba aa .hidden; echo ?a; echo '*' b* z*; cd /","aa ba\n* ba z*\n")
            test('fetch modes, artwork availability and runtime fields',fetch)
            test('img2ppm image conversion and ascii PPM output',imgconvert)
            test('bounded recursive removal, copy replacement and directory rename',core_stress)
            cmdtest('ring 3, isolation faults, blocked pipe, preemption, process lifetime, frame reclamation, fd snapshots, kill and malformed ELF','check','CPL3 protection fork wait allocation reclamation snapshots descriptors preemption kill ELF validation passed\n')
            cmdtest('heap allocation, cross-page access and physical exhaustion rollback','check heap','heap and OOM rollback passed\n')
            cmdtest('vfork without memory for a copy','check lend','vfork from a large program passed\n')
            cmdtest('stability: syscall boundaries, sparse gaps, FPU and segment context, 48 process cycles','check stable','syscall boundaries, memory rollback, sparse files, FPU and segment isolation passed\n')
            cmdtest('cp does not truncate destination if source is unreadable','echo saved >/tmp/keep; touch /tmp/noaccess; chmod 0 /tmp/noaccess; cp /tmp/noaccess /tmp/keep; echo $?; cat /tmp/keep; rm /tmp/keep /tmp/noaccess','cp: /tmp/noaccess: failed\n1\nsaved\n')
            test('one-second sleep, host monotonic lower bound',lambda:timing(g))
            cmdtest("shell stdin, brace expansion and native identity", "export V=ok; echo 'echo ${V}' | sh; whoami", "ok\nroot\n")
            test('trace summary and concise result',lambda:includes(g.cmd('trace -s true; trace true'),'exec 1','exec('))
            test('process self and RTC',lambda:includes(g.cmd('cat /proc/self/maps; date'),'0x40000000','-'))
        test("RTL8139 networking",lambda:network(Guest,tmp,expect,includes))
        from wmtest import graphical, resolutions, apexed, wallpaper
        with tempfile.TemporaryDirectory(dir='build') as graphics_tmp:
            test('8 MiB: framebuffer, paw cursor, overlapping windows, focus, move, resize, menu, hide/restore, delete and cleanup',lambda:graphical(Guest,graphics_tmp,8,'dist/screenshots'))
        with tempfile.TemporaryDirectory(dir='build') as wallpaper_tmp:
            test('8 MiB: PPM wallpaper from wm config and named color from -w',lambda:wallpaper(Guest,wallpaper_tmp,8,'dist/screenshots'))
        with tempfile.TemporaryDirectory(dir='build') as apex_tmp:
            test('16 MiB: apex editor in a WM terminal, mouse placement, typing, Put, selection, middle-click execution and cleanup',lambda:apexed(Guest,apex_tmp,16,'dist/screenshots'))
        with tempfile.TemporaryDirectory(dir='build') as mode_tmp:
            test('640x480 to 2560x1440 modes, automatic mode, scaling, boundaries and cleanup',lambda:resolutions(Guest,mode_tmp,'dist/screenshots'))
        test('8 MiB boots, explicit commits, hardlink restore, damaged-bank fallback and unrecognized disk protection',persist)
        test('8 MiB snapshot rejects missing /home and keeps the previous generation',missing_home)
        test('live ISO install writes a bootable disk, removes setup-xii and preserves the installed root',live_install)
        test('installer accounts, hostname, su, may and passwd on an installed disk',accounts)
except Exception as e:
    error=e;traceback.print_exc()
finally:
    report={'iso_sha256':sha(iso),'qemu':subprocess.check_output(['qemu-system-i386','--version'],text=True).splitlines()[0],'results':results,'passed':error is None,'bytes':measure()}
    Path('dist/test-results.json').write_text(json.dumps(report,indent=2)+'\n')
if error:raise SystemExit(1)
print(f'{len(results)} acceptance groups passed')
