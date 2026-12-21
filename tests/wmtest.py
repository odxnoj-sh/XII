import struct, time, zlib
from pathlib import Path

BLACK = bytes((0, 0, 0))
WHITE = bytes((255, 255, 255))

class Driver:
    def __init__(self, vm, save=None):
        self.vm = vm; self.save = save; self.pos = [320, 240]; self.limit = [640, 480]; self.row = 20
    def events(self, items):
        self.vm.qmp('input-send-event', {'events': items}); time.sleep(.06)
    def btn(self, which, down):
        self.events([{'type': 'btn', 'data': {'button': which, 'down': down}}])
    def move(self, dx, dy):
        items = []
        if dx: items.append({'type': 'rel', 'data': {'axis': 'x', 'value': max(-90, min(90, dx))}})
        if dy: items.append({'type': 'rel', 'data': {'axis': 'y', 'value': max(-90, min(90, dy))}})
        if items: self.events(items)
    def moveto(self, x, y):
        x = max(0, min(self.limit[0] - 1, x)); y = max(0, min(self.limit[1] - 1, y))
        while self.pos[0] != x or self.pos[1] != y:
            dx = max(-90, min(90, x - self.pos[0])); dy = max(-90, min(90, y - self.pos[1]))
            self.move(dx, dy); self.pos[0] += dx; self.pos[1] += dy
    def sendkey(self, code):
        self.vm.qmp('human-monitor-command', {'command-line': 'sendkey ' + code + ' 10'}); time.sleep(.05)
    def key(self, c):
        code = {' ': 'spc', '\n': 'ret', '/': 'slash', '>': 'shift-dot', '-': 'minus',
                ';': 'semicolon', '.': 'dot', '_': 'shift-minus'}.get(c, c)
        self.sendkey(code)
    def type(self, s):
        for c in s: self.key(c)
    def menu(self, x, y, item):
        self.moveto(x, y); self.btn('right', True); time.sleep(.2)
        self.moveto(x, y + 1 + item * self.row + self.row // 2); time.sleep(.2)
        self.btn('right', False); time.sleep(.3)
    def menu_cancel(self, x, y, item):
        self.moveto(x, y); self.btn('right', True); time.sleep(.2)
        self.moveto(x, y + 1 + item * self.row + self.row // 2); time.sleep(.2)
        self.moveto(x, y + 200); time.sleep(.2)
        self.btn('right', False); time.sleep(.3)
    def drag(self, x0, y0, x1, y1):
        self.moveto(x0, y0); self.btn('left', True); time.sleep(.15)
        self.moveto(x1, y1); time.sleep(.15)
        self.btn('left', False); time.sleep(.3)
    def shot(self):
        p = Path(self.vm.qpath).parent / 'screen.ppm'
        self.vm.qmp('screendump', {'filename': str(p)})
        magic, dims, depth, img = p.read_bytes().split(b'\n', 3)
        assert magic == b'P6' and depth == b'255', (magic, depth)
        w, h = map(int, dims.split())
        assert len(img) == w * h * 3, (len(img), w, h)
        return w, h, img
    def pixel(self, x, y):
        w, h, img = self.shot()
        assert 0 <= x < w and 0 <= y < h, (x, y, w, h)
        at = (y * w + x) * 3
        return img[at:at + 3]
    def region(self, x, y, w, h):
        width, _, img = self.shot()
        return b''.join(img[(j * width + x) * 3:(j * width + x + w) * 3] for j in range(y, y + h))
    def ink(self, x, y, w, h):
        width, _, img = self.shot()
        n = 0
        for j in range(y, y + h):
            for i in range(x, x + w):
                at = (j * width + i) * 3
                if img[at:at + 3] == BLACK: n += 1
        return n
    def border(self, side, fixed):
        w, h, img = self.shot()
        def dark(x, y):
            at = (y * w + x) * 3
            return img[at:at + 3] == BLACK
        if side == 'left': return next(x for x in range(w) if dark(x, fixed))
        if side == 'right': return next(x for x in range(w - 1, -1, -1) if dark(x, fixed))
        if side == 'top': return next(y for y in range(h) if dark(fixed, y))
        return next(y for y in range(h - 1, -1, -1) if dark(fixed, y))
    def capture(self, name):
        if not self.save: return
        w, h, img = self.shot()
        def chunk(tag, data):
            return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
        rows = b''.join(b'\0' + img[i:i + w * 3] for i in range(0, len(img), w * 3))
        Path(self.save).mkdir(parents=True, exist_ok=True)
        (Path(self.save) / (name + '.png')).write_bytes(
            b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', w, h, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))

def title(d, x, y, active):
    return d.pixel(x, y) == (BLACK if active else WHITE)

def geometry(d, want):
    d.moveto(639, 479)
    got = (d.border('left', 250), d.border('right', 250), d.border('top', 300), d.border('bottom', 300))
    assert got == want, (got, want)

def graphical(Guest, tmp, ram, save=None):
    with Guest(tmp, ram) as vm:
        vm.prompt()
        def resources():
            m = dict(line.split() for line in vm.cmd('mem').splitlines())
            f = dict(line.split() for line in vm.cmd('df').splitlines())
            return m['allocated'], f['open_files'], f['pipes'], len(vm.cmd('ls /proc').splitlines())
        before = resources()
        vm.p.stdin.write(b'wm --defaults -r 640x480 -s 1\n'); vm.p.stdin.flush()
        time.sleep(1.2)
        d = Driver(vm, save)

        assert title(d, 300, 5, True), 'initial window is not active'
        assert d.pixel(600, 400) == WHITE, 'desktop is not empty white'
        assert d.ink(312, 232, 20, 20) > 8, 'kitty paw cursor not drawn'

        d.sendkey('meta_l-q'); time.sleep(.5)
        assert d.pixel(300, 5) == WHITE, 'closed window left pixels'
        d.capture('wm-empty')

        d.sendkey('meta_l-ret'); time.sleep(.8)
        d.sendkey('meta_l-ret'); time.sleep(.8)
        assert title(d, 316, 21, False), 'first new window should be inactive'
        assert title(d, 332, 37, True), 'top window should be active'
        d.capture('wm-overlap')

        d.moveto(100, 21); d.btn('left', True); d.btn('left', False); time.sleep(.4)
        assert title(d, 316, 21, True), 'click did not focus the lower window'
        d.capture('wm-active')

        before_a = d.region(20, 30, 200, 80)
        before_b = d.region(402, 40, 12, 120)
        d.type('echo one\n'); time.sleep(.5)
        assert d.region(20, 30, 200, 80) != before_a, 'typing did not reach the active window'
        assert d.region(402, 40, 12, 120) == before_b, 'typing leaked into the inactive window'

        d.moveto(405, 100); d.btn('left', True); d.btn('left', False); time.sleep(.4)
        assert title(d, 332, 37, True), 'clicking the visible strip did not focus'
        before_a = d.region(20, 30, 12, 120)
        before_b = d.region(36, 46, 200, 80)
        d.type('echo two\n'); time.sleep(.5)
        assert d.region(36, 46, 200, 80) != before_b, 'typing did not reach the newly active window'
        assert d.region(20, 30, 12, 120) == before_a, 'typing leaked into the previous window'

        d.moveto(590, 300)
        d.btn('right', True); time.sleep(.4)
        d.capture('wm-menu')
        d.btn('right', False); time.sleep(.3)

        d.menu_cancel(590, 300, 2)
        assert title(d, 332, 37, True), 'menu cancel changed focus'

        d.sendkey('meta_l-q'); time.sleep(.6)
        d.sendkey('meta_l-q'); time.sleep(.6)
        assert d.pixel(300, 5) == WHITE and d.pixel(316, 21) == WHITE, 'windows not deleted'

        d.menu(590, 300, 0)
        d.drag(450, 50, 450, 50)
        d.moveto(600, 300)
        assert d.ink(450, 50, 20, 33) == 0, 'tiny rectangle created a window'
        d.menu(590, 300, 0)
        d.drag(100, 100, 500, 400)
        time.sleep(.5)
        d.moveto(639, 479)
        geometry(d, (100, 500, 100, 400))

        d.drag(500, 250, 550, 250); geometry(d, (100, 550, 100, 400))
        d.drag(300, 400, 300, 450); geometry(d, (100, 550, 100, 450))
        d.drag(100, 250, 60, 250); geometry(d, (60, 550, 100, 450))
        d.drag(300, 100, 300, 60); geometry(d, (60, 550, 60, 450))
        d.drag(60, 60, 40, 40); geometry(d, (40, 550, 40, 450))
        d.drag(550, 40, 570, 20); geometry(d, (40, 570, 20, 450))
        d.drag(570, 450, 600, 470); geometry(d, (40, 600, 20, 470))
        d.drag(40, 470, 20, 479); geometry(d, (20, 600, 20, 479))

        d.moveto(639, 479)
        d.capture('wm-resized')
        d.menu(300, 25, 4); time.sleep(.5)
        assert d.pixel(500, 25) == WHITE, 'hidden window still drawn'
        d.moveto(590, 300)
        d.btn('right', True); time.sleep(.4)
        d.capture('wm-hidden-menu')
        d.btn('right', False); time.sleep(.3)
        d.menu(590, 300, 5); time.sleep(.5)
        assert title(d, 500, 25, True), 'restored window missing or inactive'
        d.menu(300, 25, 3); time.sleep(.5)
        assert d.pixel(500, 25) == WHITE, 'deleted window still drawn'

        for _ in range(3):
            d.sendkey('meta_l-ret'); time.sleep(.6)
            d.sendkey('meta_l-q'); time.sleep(.5)

        d.sendkey('meta_l-shift-q'); time.sleep(1.0)
        vm.prompt()
        after = resources()
        assert after == before, f'WM leaked resources: {before} -> {after}'
        listing = vm.cmd('ps')
        assert 'xsh' not in listing and 'wm' not in listing, listing
        print('WM: overlapping windows, focus, keyboard routing, menu, new/move/resize/hide/restore/delete and cleanup PASS')

def acme(Guest, tmp, ram, save=None):
    with Guest(tmp, ram) as vm:
        vm.prompt()
        vm.cmd('echo alpha beta > /tmp/acme.txt; echo gamma delta >> /tmp/acme.txt')
        def resources():
            m = dict(line.split() for line in vm.cmd('mem').splitlines())
            f = dict(line.split() for line in vm.cmd('df').splitlines())
            return m['allocated'], f['open_files'], f['pipes'], len(vm.cmd('ls /proc').splitlines())
        before = resources()
        vm.p.stdin.write(b'wm --defaults -r 640x480 -s 1\n'); vm.p.stdin.flush()
        time.sleep(1.2)
        d = Driver(vm, save)
        def mid(x, y):
            d.moveto(x, y); time.sleep(.1)
            d.btn('middle', True); time.sleep(.15); d.btn('middle', False); time.sleep(.35)
        def click(x, y):
            d.moveto(x, y); time.sleep(.1)
            d.btn('left', True); time.sleep(.1); d.btn('left', False); time.sleep(.2)
        d.type('cd /tmp\n'); time.sleep(.4)
        d.type('echo acme.txt\n'); time.sleep(.5)
        d.moveto(20, 85); time.sleep(.1)
        d.btn('right', True); time.sleep(.15); d.btn('right', False); time.sleep(.5)
        assert title(d, 300, 20, True), 'relative file did not open active'
        assert title(d, 100, 5, False), 'terminal should be inactive'
        assert d.ink(20, 36, 200, 18) > 20, 'file tag line missing'
        d.capture('wm-acme-file')
        d.moveto(639, 479); time.sleep(.2)
        baseline = d.region(20, 75, 88, 18)
        d.moveto(76, 83); time.sleep(.1)
        d.btn('right', True); time.sleep(.15); d.btn('right', False); time.sleep(.4)
        d.moveto(639, 479); time.sleep(.2)
        assert d.region(20, 75, 88, 18) != baseline, 'Look did not select match'
        click(172, 45)
        assert d.region(20, 75, 88, 18) != baseline, 'Cut did not remove selection'
        click(212, 45)
        assert d.region(20, 75, 88, 18) == baseline, 'Paste did not restore selection'
        click(108, 83)
        d.moveto(639, 479); time.sleep(.2)
        edit_before = d.region(20, 75, 104, 18)
        d.sendkey('shift-1'); time.sleep(.3)
        assert d.region(20, 75, 104, 18) != edit_before, 'typing did not edit file'
        d.sendkey('ctrl-z'); time.sleep(.3)
        assert d.region(20, 75, 104, 18) == edit_before, 'undo did not restore text'
        d.sendkey('ctrl-y'); time.sleep(.3)
        assert d.region(20, 75, 104, 18) != edit_before, 'redo did not reapply edit'
        d.sendkey('ctrl-s'); time.sleep(.4)
        click(140, 45)
        assert title(d, 200, 36, True), 'New did not create active file window'
        assert title(d, 300, 20, False), 'previous file window should be inactive'
        d.type('echo hi'); time.sleep(.3)
        d.drag(36, 81, 92, 81)
        d.capture('wm-acme-select')
        mid(60, 81)
        d.moveto(639, 479); time.sleep(.7)
        d.capture('wm-acme-output')
        assert title(d, 200, 52, True), 'output window missing'
        assert d.ink(52, 89, 40, 18) > 4, 'output window has no command output'
        mid(244, 75)
        assert title(d, 200, 36, True), 'output Del did not restore file window'
        mid(396, 61)
        assert title(d, 300, 20, True), 'file Del did not restore previous window'
        d.sendkey('meta_l-q'); time.sleep(.5)
        assert title(d, 100, 5, True), 'terminal not focused after file close'
        d.sendkey('meta_l-q'); time.sleep(.5)
        assert d.pixel(300, 5) == WHITE, 'terminal did not close'
        d.sendkey('meta_l-shift-q'); time.sleep(1.0)
        vm.prompt()
        after = resources()
        assert after == before, f'WM leaked resources: {before} -> {after}'
        listing = vm.cmd('ps')
        assert 'xsh' not in listing and 'wm' not in listing, listing
        assert vm.cmd('cat /tmp/acme.txt') == 'alpha beta\ngamma delta!\n'
        print('WM: Acme tag line, relative file open, selection, Cut/Paste, edit, undo/redo, Put, New, command output, Del and cleanup PASS')

def resolutions(Guest, tmp, save=None):
    for scale in ('1', '2'):
        with Guest(tmp, 8) as vm:
            vm.prompt()
            vm.p.stdin.write(f'wm --defaults -r 640x480 -s {scale}\n'.encode()); vm.p.stdin.flush()
            time.sleep(1.2)
            d = Driver(vm, save)
            w, h, img = d.shot()
            d.limit = [w, h]
            assert (w, h) == (640, 480), (w, h)
            d.moveto(w - 1, h - 1)
            d.moveto(0, 0)
            assert title(d, min(300, w - 10), 5, True)
            d.sendkey('meta_l-shift-q'); time.sleep(1.0)
            vm.prompt()
    print('WM: 640x480 and 320x240 logical screens, boundaries and cleanup PASS')
