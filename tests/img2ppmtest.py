#!/usr/bin/env python3
"""Host test for the img2ppm PNG/PNM decoder, compared against Pillow."""
import struct, subprocess, tempfile, zlib
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent

SHIM_H = r'''
typedef unsigned int uint;
typedef unsigned char uchar;
typedef unsigned short ushort;
enum { READ = 1, WRITE, OPEN, CLOSE, STAT, UNLINK };
enum { RD = 0, WR = 1, CREATE = 4, TRUNC = 8 };
enum { REG = 1, DIR = 2 };
struct stat { int type, mode, size, links, ino; };
#define open(p,f) host_open(p,f)
#define close(f) host_close(f)
#define read(f,b,n) host_read(f,b,n)
#define write(f,b,n) host_write(f,b,n)
#define stat(p,s) host_stat(p,s)
#define send(f,b,n) host_send(f,b,n)
#define S(n,a,b,c) host_sys(n,(uint)(a),(uint)(b),(uint)(c))
int len(const char*);
int eq(const char*,const char*);
int put(int,const char*);
void number(int,uint);
void exit(int);
void *malloc(uint);
void *calloc(uint,uint);
void *realloc(void*,uint);
void free(void*);
int host_open(const char*,int);
int host_close(int);
int host_read(int,void*,int);
int host_write(int,const void*,int);
int host_send(int,const void*,int);
int host_stat(const char*,struct stat*);
int host_sys(int,uint,uint,uint);
'''

SHIM_C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
struct stat2 { int type, mode, size, links, ino; };
int host_open(const char *p, int f) {
    int flags = (f & 1) ? O_WRONLY : O_RDONLY;
    if (f & 4) flags |= O_CREAT;
    if (f & 8) flags |= O_TRUNC;
    return open(p, flags, 0644);
}
int host_close(int f) { return close(f); }
int host_read(int f, void *b, int n) { return (int)read(f, b, n); }
int host_write(int f, const void *b, int n) { return (int)write(f, b, n); }
int host_send(int f, const void *b, int n) {
    int off = 0;
    while (off < n) {
        int w = host_write(f, (const char *)b + off, n - off);
        if (w <= 0) return -1;
        off += w;
    }
    return 0;
}
int host_stat(const char *p, struct stat2 *s) {
    struct stat st;
    if (stat(p, &st) < 0) return -1;
    s->type = S_ISDIR(st.st_mode) ? 2 : 1;
    s->mode = st.st_mode; s->size = (int)st.st_size; s->links = st.st_nlink; s->ino = st.st_ino;
    return 0;
}
int host_sys(int n, unsigned a, unsigned b, unsigned c) {
    (void)b; (void)c;
    if (n == 16) return unlink((const char *)(unsigned long)a);
    return 0;
}
int len(const char *s) { return (int)strlen(s); }
int eq(const char *a, const char *b) { return strcmp(a, b) == 0; }
int put(int f, const char *s) { (void)f; return (int)fwrite(s, 1, strlen(s), stderr); }
void number(int f, unsigned v) { (void)f; (void)v; }
'''

HARNESS = r'''
#define main img2ppm_main
#include "img2ppm.c"
#undef main
int main(int ac, char **av) { return img2ppm_main(ac, av); }
'''

def png_chunk(tag, data):
    return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)

def write_interlaced(path, w, h, rgb):
    raw = bytearray()
    passes = [(0,0,8,8),(4,0,8,8),(0,4,4,8),(2,0,4,4),(0,2,2,4),(1,0,2,2),(0,1,1,2)]
    for x0, y0, dx, dy in passes:
        pw = (w - x0 + dx - 1)//dx
        ph = (h - y0 + dy - 1)//dy
        if pw <= 0 or ph <= 0:
            continue
        for y in range(y0, h, dy):
            raw.append(0)
            for x in range(x0, w, dx):
                raw.extend(rgb[(y*w + x)*3:(y*w + x)*3 + 3])
    ihdr = struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 1)
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', ihdr) + png_chunk(b'IDAT', zlib.compress(bytes(raw))) + png_chunk(b'IEND', b''))

def read_ppm(path):
    data = Path(path).read_bytes()
    parts = data.split(b'\n', 3)
    assert parts[0] == b'P6', parts[0]
    w, h = map(int, parts[1].split())
    assert parts[2] == b'255'
    return w, h, parts[3]

def main():
    from PIL import Image
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(t)
        (tmp / 'u.h').write_text(SHIM_H)
        (tmp / 'shim.c').write_text(SHIM_C)
        src = (ROOT / 'user/img2ppm.c').read_text()
        (tmp / 'img2ppm.c').write_text(src)
        (tmp / 'harness.c').write_text(HARNESS)
        exe = tmp / 'img2ppmtest'
        subprocess.run(['gcc', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-builtin', '-I' + str(tmp), str(tmp / 'harness.c'), str(tmp / 'shim.c'), '-o', str(exe)], check=True)
        base = Image.new('RGB', (13, 7))
        for y in range(7):
            for x in range(13):
                base.putpixel((x, y), ((x * 19) % 256, (y * 37) % 256, (x * y * 11) % 256))
        cases = {
            'rgb8': base,
            'rgba8': base.convert('RGBA'),
            'gray8': base.convert('L'),
            'la8': base.convert('LA'),
            'pal8': base.convert('P', palette=Image.Palette.ADAPTIVE),
            'bilevel': base.convert('1'),
        }
        for name, im in cases.items():
            src = tmp / (name + '.png')
            im.save(src)
            want = im.convert('RGB')
            out = tmp / (name + '.ppm')
            subprocess.run([str(exe), '-s', '13x7', str(src), str(out)], check=True)
            w, h, data = read_ppm(out)
            assert (w, h) == (13, 7), (name, w, h)
            assert data == want.tobytes(), name
            print(name, 'PASS')
        rgb = base.tobytes()
        inter = tmp / 'inter.png'
        write_interlaced(inter, 13, 7, rgb)
        out = tmp / 'inter.ppm'
        subprocess.run([str(exe), '-s', '13x7', str(inter), str(out)], check=True)
        w, h, data = read_ppm(out)
        assert data == rgb, 'interlaced'
        print('interlaced PASS')
        ppm = tmp / 'in.ppm'
        ppm.write_bytes(b'P6\n2 2\n255\n' + bytes(range(12)))
        out = tmp / 'out.ppm'
        subprocess.run([str(exe), '-s', '2x2', str(ppm), str(out)], check=True)
        w, h, data = read_ppm(out)
        assert (w, h) == (2, 2) and data == bytes(range(12)), 'ppm passthrough'
        print('ppm passthrough PASS')
        out = tmp / 'ascii_out.ppm'
        subprocess.run([str(exe), '-a', '-s', '2x2', str(ppm), str(out)], check=True)
        assert out.read_text() == 'P3\n2 2\n255\n0 1 2 3 4 5\n6 7 8 9 10 11\n', out.read_text()
        print('ascii output PASS')
        r = subprocess.run([str(exe), str(ppm)], capture_output=True)
        assert r.returncode == 2 and b'same file' in r.stderr, r.stderr
        print('same file rejected PASS')
        p3 = tmp / 'in.ppm3'
        p3.write_text('P3\n# comment\n2 1\n255\n255 0 0  0 255 0\n')
        out = tmp / 'out3.ppm'
        subprocess.run([str(exe), '-s', '2x1', str(p3), str(out)], check=True)
        w, h, data = read_ppm(out)
        assert data == bytes((255, 0, 0, 0, 255, 0)), data
        print('ascii ppm PASS')
        out = tmp / 'scaled.ppm'
        subprocess.run([str(exe), str(tmp / 'rgb8.png'), str(out)], check=True)
        w, h, data = read_ppm(out)
        assert (w, h) == (13, 7) and len(data) == 13 * 7 * 3
        print('default fit PASS')
        def jpeg_case(name, im, size, sub=None, tol=(2, 10)):
            src = tmp / (name + '.jpg')
            if sub is None:
                im.save(src, quality=92)
            else:
                im.save(src, quality=92, subsampling=sub)
            want = Image.open(src).convert('RGB')
            out = tmp / (name + '.ppm')
            subprocess.run([str(exe), '-s', size, str(src), str(out)], check=True)
            w, h, data = read_ppm(out)
            assert (w, h) == want.size, (name, w, h, want.size)
            ref = want.tobytes()
            diffs = [abs(a - b) for a, b in zip(data, ref)]
            mean = sum(diffs) / len(diffs)
            assert mean < tol[0] and max(diffs) < tol[1], (name, mean, max(diffs))
            print(f'{name} jpeg PASS (mean {mean:.2f}, max {max(diffs)})')
        jpeg_case('j444', base, '13x7', 0)
        jpeg_case('j422', base, '13x7', 1, (12, 60))
        jpeg_case('j420', base, '13x7', 2, (12, 60))
        jpeg_case('jgray', base.convert('L'), '13x7', tol=(1, 3))
        jpeg_case('jodd', base.resize((37, 23)), '37x23', 0)
        prog = tmp / 'prog.jpg'
        base.save(prog, quality=92, progressive=True)
        r = subprocess.run([str(exe), str(prog), str(tmp / 'p.ppm')], capture_output=True)
        assert r.returncode == 1 and b'progressive' in r.stderr, r.stderr
        print('progressive jpeg rejected PASS')
        wide = Image.effect_noise((90, 61), 90).convert('RGB').quantize(200)
        gif = tmp / 'case.gif'
        def gif_case(name, want):
            out = tmp / 'gif.ppm'
            subprocess.run([str(exe), '-s', '%dx%d' % want.size, str(gif), str(out)], check=True)
            assert read_ppm(out)[2] == want.tobytes(), name
            print(name, 'gif PASS')
        for name, im, kw in (('plain', wide, {'interlace': 0}), ('interlaced', wide, {'interlace': 1}), ('small', base.quantize(2), {}), ('bilevel', base.convert('1'), {})):
            im.save(gif, **kw)
            gif_case(name, Image.open(gif).convert('RGB'))
        wide.save(gif, save_all=True, append_images=[wide.rotate(180)], duration=50, loop=0)
        gif_case('animated', Image.open(gif).convert('RGB'))
        wide.save(gif, transparency=7)
        clear = Image.new('RGB', wide.size, 'white')
        clear.paste(wide.convert('RGB'), mask=wide.point(lambda v: 0 if v == 7 else 255, 'L'))
        gif_case('transparent', clear)
        whole = bytearray(gif.read_bytes())
        for i in range(400):
            broken = bytearray(whole[:len(whole) if i & 1 else i * 37 % len(whole)])
            if i & 1:
                broken[i * 7919 % len(broken)] ^= 1 << i % 8
                broken[i * 31 % 40] ^= 1 << i % 7
            (tmp / 'broken.gif').write_bytes(broken)
            r = subprocess.run([str(exe), str(tmp / 'broken.gif'), str(tmp / 'x.ppm')], capture_output=True)
            assert r.returncode in (0, 1), (i, r)
        print('damaged gif PASS')
        bad = tmp / 'bad.png'
        bad.write_bytes(b'\x89PNG\r\n\x1a\n' + b'garbage')
        r = subprocess.run([str(exe), str(bad), str(tmp / 'x.ppm')], capture_output=True)
        assert r.returncode == 1
        print('corrupt input rejected PASS')
    print('img2ppm: PNG color types, interlace, PNM input, scaling and corrupt input PASS')

if __name__ == '__main__':
    main()
