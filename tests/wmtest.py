import os,select,struct,time,zlib
from pathlib import Path

def graphical(Guest,tmp,ram,save=None):
    with Guest(tmp,ram) as vm:
        assert vm.prompt()==''
        def resources():
            m=dict(line.split() for line in vm.cmd('mem').splitlines())
            f=dict(line.split() for line in vm.cmd('df').splitlines())
            return m['allocated'],f['open_files'],f['pipes'],len(vm.cmd('ls /proc').splitlines())
        # Raw CSI A/B input for the terminal, written through head(1): the
        # shell line editor would drop ESC if it were typed.
        vm.p.stdin.write(b'head -n 1 > /tmp/csi\n');vm.p.stdin.flush();time.sleep(.7)
        vm.p.stdin.write(b'\x1b[3AUP\x1b[3B\x1b[1GDN\n');vm.p.stdin.flush()
        vm.prompt()
        before=resources()
        cmd='wm --defaults -r 640x480 -s 1'
        vm.p.stdin.write((cmd+'\n').encode());vm.p.stdin.flush();time.sleep(.4)
        def shot():
            p=Path(tmp).resolve()/'display.ppm'
            vm.qmp('screendump',{'filename':str(p)})
            magic,dims,depth,img=p.read_bytes().split(b'\n',3)
            assert magic==b'P6' and depth==b'255'
            return tuple(map(int,dims.split())),img
        def screen():
            dims,img=shot()
            assert dims==(640,480),f'graphics unavailable at {ram} MiB: {dims}'
            return img
        def pixel(img,x,y):
            at=(640*y+x)*3
            return img[at:at+3]
        def capture(name,img):
            if not save:return
            def chunk(tag,data):
                return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
            data=b''.join(b'\0'+img[i:i+1920] for i in range(0,len(img),1920))
            Path(save).mkdir(parents=True,exist_ok=True)
            (Path(save)/(name+'.png')).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>2I5B',640,480,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(data))+chunk(b'IEND',b''))
        def key(c):
            code={' ':'spc','\n':'ret','/':'slash','>':'shift-dot','-':'minus',';':'semicolon'}.get(c,c)
            vm.qmp('human-monitor-command',{'command-line':'sendkey '+code+' 10'});time.sleep(.025)
        def command(line):
            for c in line+'\n':key(c)
            time.sleep(.08)
        def events(items):
            vm.qmp('input-send-event',{'events':items});time.sleep(.06)
        def cursor_position(img):
            white = bytes([255, 255, 255])
            black = bytes([0, 0, 0])

            shape = ('W', 'WK', 'WKK', 'WKKK', 'WKKKK', 'WKKKKK', 'WKKKKKK', 'WKKKWWWW', 'WKWKKW', 'WW WKKW', 'W  WKKW', '    WW')

            signature = white + black * 3 + white * 4
            at = img.find(signature)
            found = []

            while at >= 0:
                if at % 3 == 0:
                    x = at // 3 % 640
                    y = at // 3 // 640 - 7

                    if 0 <= x <= 632 and 0 <= y <= 468:
                        valid = all(
                            pixel(img, x+i, y+j) ==
                            (white if c == 'W' else black)
                            for j, row in enumerate(shape)
                            for i, c in enumerate(row)
                            if c != ' ' and x+i<640 and y+j<480
                        )

                        if valid:
                            found.append((x, y))

                at = img.find(signature, at + 1)

            assert len(found) == 1, f'cursor candidates: {found}'
            return found[0]

        def move(x,y):
            for _ in range(12):
                cx, cy = cursor_position(screen())
                dx, dy = x-cx, y-cy

                if dx == dy == 0:
                    return

                events([
                    {'type':'rel','data':{
                        'axis':a,
                        'value':max(-90,min(90,v))
                    }}
                    for a,v in [('x',dx),('y',dy)] if v
                ])

            raise AssertionError('mouse movement failed')

        def button(which,down):
            events([{'type':'btn','data':{'button':which,'down':down}}])
        def wheel(which,n=1):
            for _ in range(n):button(which,True);button(which,False)
        def click(x,y,which='left'):
            move(x,y);button(which,True);button(which,False)
        # The master occupies x=2..350, stack begins at x=353.
        root=bytes(3)
        def near(rgb,v):return all(abs(c-v)<=3 for c in rgb) and len(set(rgb))==1
        def focused(img,x,y):return near(pixel(img,x+100,y+5),136)
        def inactive(img,x,y):return near(pixel(img,x+100,y+5),48)
        def settle(fn,message):
            until=time.monotonic()+4
            while time.monotonic()<until:
                dims,img=shot()
                if dims==(640,480) and fn(img):return img
                time.sleep(.04)
            if dims==(640,480):capture('debug-failure',img)
            raise AssertionError(message)
        # VGA can remain in text mode briefly while the process starts.
        # Wait for the same initial title assertion, then report serial diagnostics.
        deadline=time.monotonic()+4
        while True:
            dims,img=shot()
            if dims==(640,480) and focused(img,2,2):break
            if time.monotonic()>=deadline:
                serial=b''
                while select.select([vm.p.stdout],[],[],0)[0]:
                    part=os.read(vm.p.stdout.fileno(),8192)
                    if not part:break
                    serial+=part
                if dims==(640,480):capture('debug-failure',img)
                raise AssertionError(f'WM initial title unavailable at {ram} MiB: {dims}; serial={serial[-2000:]!r}')
            time.sleep(.04)
        assert pixel(img,0,0)==root
        colors=set(zip(img[0::3],img[1::3],img[2::3]))
        assert all(any(near(rgb,v) for v in (0,48,80,136,168,208,255)) for rgb in colors),colors
        glyphs=bytes.fromhex(Path('font/bunix.hex').read_text())
        console=bytes.fromhex(Path('font/sony-fixed.hex').read_text())
        def visible(img,x,y,c,ink=208):
            for row in range(7):
                bits=0
                for col in range(5):bits=bits*2+near(pixel(img,x+col,y+row),ink)
                if bits!=((glyphs[(ord(c)-32)*16+1+2*row]>>2)&31):return False
            return True
        def phrase(img,x,y,text,ink=208):
            return all(visible(img,x+6*i,y,c,ink) for i,c in enumerate(text))
        def tvisible(img,x,y,c,ink=208):
            for row in range(16):
                bits=0
                for col in range(8):bits=bits*2+near(pixel(img,x+col,y+row),ink)
                if bits!=console[(ord(c)-32)*16+row]:return False
            return True
        def tphrase(img,x,y,text,ink=208):
            return all(tvisible(img,x+8*i,y,c,ink) for i,c in enumerate(text))
        settle(lambda im:tphrase(im,6,17,'#'),'msh startup prompt and Sony Fixed glyphs')
        command('echo oldclearmark')
        settle(lambda im:any(tphrase(im,6,17+j*18,'oldclearmark') for j in range(24)),'clear setup text')
        command('clear')
        settle(lambda im:tphrase(im,6,17,'#') and not any(tphrase(im,6,17+j*18,'oldclearmark') for j in range(24)),'clear wipes the screen and homes the cursor')
        command('clear')
        settle(lambda im:tphrase(im,6,17,'#') and not any(tphrase(im,6,17+j*18,'oldclearmark') for j in range(24)),'repeated clear')
        command('seq 1 40')
        settle(lambda im:any(tphrase(im,6,17+j*18,'40') for j in range(24)),'output before clear')
        command('clear')
        settle(lambda im:tphrase(im,6,17,'#') and not any(tphrase(im,6,17+j*18,'40') for j in range(24)),'clear after scrolling')
        # CSI A/B move the cursor and must return to the original row without
        # truncating the rows in between.
        command('seq 1 30')
        settle(lambda im:any(tphrase(im,6,17+j*18,'30') for j in range(24)),'seq before CSI navigation')
        command('cat /tmp/csi')
        img=settle(lambda im:any(tphrase(im,6,17+j*18,'UP') for j in range(24)) and any(tphrase(im,6,17+j*18,'DN') for j in range(24)),'CSI up/down output')
        up=[j for j in range(24) if tphrase(img,6,17+j*18,'UP')]
        dn=[j for j in range(24) if tphrase(img,6,17+j*18,'DN')]
        assert up and dn and dn[0]-up[0]==3,f'CSI A/B did not return to the original row: {up} {dn}'
        if ram>=8:
            command('sleep 30');time.sleep(.3);key('ctrl-c')
            settle(lambda im:any(tphrase(im,6,17+j*18,'^C') for j in range(25)),
                   'Ctrl-C interrupts a foreground msh process')
        command('seq 1 90')
        settle(lambda im:any(tphrase(im,6,17+j*18,'90') for j in range(25)),'scrolled terminal output')
        key('pgup')
        settle(lambda im:any(tphrase(im,6,17+j*18,'64') for j in range(25)),'scrollback page up')
        key('pgdn')
        settle(lambda im:any(tphrase(im,6,17+j*18,'90') for j in range(25)),'scrollback page down')
        # Wheel/trackpad scrolling over the terminal drives the same scrollback.
        move(120,120)
        wheel('wheel-up',4)
        settle(lambda im:not any(tphrase(im,6,17+j*18,'90') for j in range(25)),'wheel scrolls back')
        wheel('wheel-down',40)
        settle(lambda im:any(tphrase(im,6,17+j*18,'90') for j in range(25)),'wheel returns to live view')
        command('uname -a');command('echo first >/tmp/window1')
        key('meta_l-ret')
        settle(lambda im:focused(im,353,2) and inactive(im,2,2),'Super+Enter and two-window tiling')
        settle(lambda im:tphrase(im,357,17,'#'),'second msh prompt')
        command('mem');command('echo second >/tmp/window2')
        for c in 'echo ac':key(c)
        key('left');key('b');key('end')
        for c in ' >/tmp/edit\n':key(c)
        time.sleep(.15)
        key('meta_l-k')
        settle(lambda im:focused(im,2,2) and inactive(im,353,2),'focus previous, stable geometry')
        key('meta_l-j')
        settle(lambda im:focused(im,353,2) and inactive(im,2,2),'focus next, stable geometry')
        move(120,120)
        for _ in range(5):
            move(210,160);move(120,120)
        click(20,7)
        settle(lambda im:focused(im,2,2),'mouse focus')
        click(370,7)
        settle(lambda im:focused(im,353,2),'mouse focus stack')
        # The hardware cursor overlay can cover title glyphs after a swap.
        # Park it outside both title bars before checking exact pixels.
        move(370,40)
        key('meta_l-left')
        settle(lambda im:focused(im,2,2) and inactive(im,353,2) and phrase(im,6,5,'msh 2',0) and phrase(im,357,5,'msh 1'),'Super+Left swaps actual shell identities')
        key('meta_l-right')
        settle(lambda im:focused(im,353,2) and inactive(im,2,2) and phrase(im,357,5,'msh 2',0) and phrase(im,6,5,'msh 1'),'Super+Right swaps actual shell identities back')
        capture('terminals',screen())
        key('meta_l-f')
        settle(lambda im:focused(im,2,2) and near(pixel(im,637,200),168),'maximize stack tile')
        key('meta_l-f')
        settle(lambda im:focused(im,353,2) and inactive(im,2,2),'restore tiling')
        key('meta_l-m')
        settle(lambda im:focused(im,2,2) and near(pixel(im,104,465),80),'minimize and expand remaining tile')
        click(120,466)
        settle(lambda im:focused(im,353,2) and inactive(im,2,2),'restore minimized tile')
        if ram>=8:
            command('sleep 30');time.sleep(.3)
        key('meta_r-q')
        settle(lambda im:focused(im,2,2) and near(pixel(im,637,200),168),'right Super close and retile')
        # Menu creation remains available; repeat open/close to detect leaks.
        click(320,240,'right')
        img=settle(lambda im:all(near(pixel(im,x,240),80) for x in (340,355,370)) and near(pixel(im,320,255),80),'root menu')
        capture('root-menu',img)
        click(335,245)
        settle(lambda im:focused(im,353,2),'menu new msh')
        click(629,7)
        settle(lambda im:focused(im,2,2) and near(pixel(im,637,200),168),'mouse close')
        for _ in range(2):
            key('meta_l-ret')
            settle(lambda im:focused(im,353,2),'reopen msh')
            key('meta_l-q')
            settle(lambda im:focused(im,2,2) and near(pixel(im,637,200),168),'close reopened msh')
        if ram>=8:
            for n in range(2,5):
                key('meta_l-ret')
                height=460;usable=height-(n-2)*2
                y=2+usable*(n-2)//(n-1)+(n-2)*2
                settle(lambda im:focused(im,353,y),f'{n} tiled windows')
            # Check all four windows survive in non-overlapping slots.
            img=screen()
            assert inactive(img,2,2) and inactive(img,353,2) and inactive(img,353,156)
            capture('four-msh',img)
            for _ in range(3):key('meta_l-q')
            key('meta_l-ret')
            settle(lambda im:focused(im,353,2),'two slots before float')
            key('meta_l-t')
            settle(lambda im:inactive(im,2,2) and pixel(im,450,5)==root,'floating preserves the master and leaves a hole')
            capture('mixed-layout',screen())
            key('meta_l-t')
            settle(lambda im:focused(im,353,2) and inactive(im,2,2),'restore reserved tile slot')
        key('esc');assert vm.prompt()==cmd+'\n';assert shot()[0]==(720,400)
        assert vm.cmd('cat /tmp/window1 /tmp/window2')=='first\nsecond\n'
        assert vm.cmd('cat /tmp/edit')=='abc\n'
        assert vm.cmd('rm /tmp/window1 /tmp/window2 /tmp/edit')==''
        after=resources()
        assert after==before,f'WM resource leak: {before} -> {after}'

        assert vm.cmd("printf 'layout=grid\\ngap=2\\n' >/home/.wmrc")==''
        vm.p.stdin.write((cmd+'\n').encode());vm.p.stdin.flush()
        settle(lambda im:focused(im,2,2),'reload session')
        key('meta_l-ret')
        settle(lambda im:focused(im,353,2),'master layout before reload')
        key('meta_l-r')
        settle(lambda im:near(pixel(im,330,7),136) and inactive(im,2,2),'live grid layout')
        key('esc');assert cmd in vm.prompt()
        assert vm.cmd('rm /home/.wmrc')==''
        after=resources()
        assert after==before,f'WM reload resource leak: {before} -> {after}'


def resolutions(Guest,tmp,save=None):
    """Check mode selection, scaled bitmap glyphs, tiling and text restoration."""
    with Guest(tmp,32) as vm:
        assert vm.prompt()==''
        def resources():
            m=dict(line.split() for line in vm.cmd('mem').splitlines())
            f=dict(line.split() for line in vm.cmd('df').splitlines())
            return m['allocated'],f['open_files'],f['pipes'],len(vm.cmd('ls /proc').splitlines())
        before=resources()
        for bad in ('wm -r 999x999','wm -s 0','wm -s 3','wm -r','wm -s 2 -s 1'):
            out=vm.cmd(bad.replace('wm ','wm --defaults ',1)+'; echo $?')
            assert out.startswith('usage: wm ') and out.endswith('2\n'),out
        glyphs=bytes.fromhex(Path('font/bunix.hex').read_text())
        console=bytes.fromhex(Path('font/sony-fixed.hex').read_text())
        def shot():
            p=Path(tmp).resolve()/'mode.ppm'
            vm.qmp('screendump',{'filename':str(p)})
            magic,dims,depth,img=p.read_bytes().split(b'\n',3)
            assert magic==b'P6' and depth==b'255'
            w,h=map(int,dims.split());assert len(img)==w*h*3
            return w,h,img
        def key(code):
            vm.qmp('human-monitor-command',{'command-line':'sendkey '+code+' 10'})
            time.sleep(.04)
        def settle(predicate,label):
            deadline=time.monotonic()+10
            while time.monotonic()<deadline:
                w,h,img=shot()
                if predicate(w,h,img):return img
                time.sleep(.08)
            raise AssertionError(label)
        for width,height,opt,scale in ((640,480,'2',2),(1024,768,'1',1),
                                       (1280,720,'auto',2),(1920,1080,'2',2),
                                       (1920,1080,'3',3),(1920,1080,'1',1)):
            cmd=f'wm --defaults -r {width}x{height} -s {opt}'
            vm.p.stdin.write((cmd+'\n').encode());vm.p.stdin.flush()
            def pixel(img,x,y):
                at=(y*width+x)*3;return img[at:at+3]
            def gray(img,x,y,v):
                rgb=pixel(img,x,y);return len(set(rgb))==1 and abs(rgb[0]-v)<=3
            def title(img,x,y,v):return gray(img,x+100*scale,y+5*scale,v)
            def phrase(img,x,y,text):
                for k,ch in enumerate(text):
                    for row in range(7):
                        bits=glyphs[(ord(ch)-32)*16+1+2*row]
                        for col in range(5):
                            expected=208 if bits&(64>>col) else 0
                            for dy in range(scale):
                                for dx in range(scale):
                                    if not gray(img,x+(k*6+col)*scale+dx,y+row*scale+dy,expected):return False
                return True
            def tvisible(img,x,y,c):
                for row in range(16):
                    for col in range(8):
                        expected=208 if (console[(ord(c)-32)*16+row]>>(7-col))&1 else 0
                        for dy in range(scale):
                            for dx in range(scale):
                                if not gray(img,x+col*scale+dx,y+row*scale+dy,expected):return False
                return True
            def tphrase(img,x,y,text):
                for k,ch in enumerate(text):
                    if not tvisible(img,x+8*k*scale,y,ch):return False
                return True
            gap=2*scale;stackx=gap+(width-2*gap)*55//100+gap
            def ready(w,h,img):
                return (w,h)==(width,height) and title(img,gap,gap,136) and tphrase(img,gap+4*scale,gap+15*scale,'#')
            settle(ready,cmd+' initial resolution/font')
            key('meta_l-ret')
            img=settle(lambda w,h,im:(w,h)==(width,height) and title(im,gap,gap,48) and title(im,stackx,gap,136) and tphrase(im,stackx+4*scale,gap+15*scale,'#'),cmd+' second tile')
            if save and width==1920 and opt=='2':
                # Raw screenshot: no host scaling or antialiasing.
                Path(save).mkdir(parents=True,exist_ok=True)
                (Path(save)/'1080p.ppm').write_bytes(f'P6\n{width} {height}\n255\n'.encode()+img)
            key('meta_l-left')
            settle(lambda w,h,im:(w,h)==(width,height) and title(im,gap,gap,136),cmd+' move master')
            key('meta_l-right')
            settle(lambda w,h,im:(w,h)==(width,height) and title(im,stackx,gap,136),cmd+' move stack')
            key('meta_l-m')
            settle(lambda w,h,im:(w,h)==(width,height) and title(im,gap,gap,136),cmd+' minimize')
            key('meta_l-ret')
            settle(lambda w,h,im:(w,h)==(width,height) and title(im,stackx,gap,136),cmd+' reopen')
            key('meta_l-q')
            settle(lambda w,h,im:(w,h)==(width,height) and title(im,gap,gap,136),cmd+' close')
            key('esc');assert vm.prompt()==cmd+'\n'
            assert shot()[:2]==(720,400),cmd+' text restore'
            assert resources()==before,cmd+' resource leak'
        for tool in ('orbit','beacon'):
            cmd='wm --defaults -a '+tool
            vm.p.stdin.write((cmd+'\n').encode());vm.p.stdin.flush()
            width,height,scale=640,480,1
            def toolready(w,h,img):
                return (w,h)==(640,480) and gray(img,100,7,136) and any(img[(y*640+x)*3]>0 for y in range(180,290) for x in range(270,370))
            first=settle(toolready,tool+' startup and raster output')
            if tool=='orbit':
                settle(lambda w,h,img:toolready(w,h,img) and img!=first,'orbit animation')
            key('esc');assert vm.prompt()==cmd+'\n'
            assert shot()[:2]==(720,400),tool+' text restore'
            assert resources()==before,tool+' resource leak'
