#!/usr/bin/env python3
"""Convert a host image into a bounded MINIXEL MXW1 indexed wallpaper or P6."""
import argparse, struct
from pathlib import Path
LIMIT=128*1024

def pack(data):
    """Bounded LZ matches; 16-bit distances; overlapping matches allowed."""
    out=bytearray(); literals=bytearray(); seen={}; i=0; n=len(data)
    def flush():
        if literals:
            out.append(len(literals)-1); out.extend(literals); literals.clear()
    while i<n:
        key=data[i:i+3]; prev=seen.get(key,-1); length=0
        if len(key)==3 and prev>=0 and 0<i-prev<=65535:
            limit=min(130,n-i); length=3
            while length<limit and data[prev+length]==data[i+length]: length+=1
        if length>=3:
            flush(); out.append(128+length-3); out.extend(struct.pack('<H',i-prev))
            for j in range(i,i+length):
                if j+3<=n: seen[data[j:j+3]]=j
            i+=length
        else:
            if len(key)==3: seen[key]=i
            literals.append(data[i]); i+=1
            if len(literals)==128: flush()
    flush(); return bytes(out)

def encode(image, budget=LIMIT, dither=False):
    from PIL import Image
    image=image.copy(); image.thumbnail((960,720),Image.Resampling.LANCZOS)
    while True:
        q=image.quantize(colors=224,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE)
        pal=bytes(q.getpalette()[:672]).ljust(672,b'\0')
        raw=q.tobytes(); assert max(raw)<224
        result=b'MXW1\n'+struct.pack('<HH',q.width,q.height)+pal+pack(raw)
        if len(result)<=budget:return result,q.size
        if min(image.size)<=1:raise ValueError('cannot fit wallpaper into file budget')
        factor=min(.88,max(.5,(budget/len(result))**.5))
        image=image.resize(tuple(max(1,int(x*factor)) for x in image.size),Image.Resampling.LANCZOS)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('input',type=Path);p.add_argument('output',type=Path)
    p.add_argument('--size',help='maximum WxH; preserves source aspect ratio for MXW1')
    p.add_argument('--ppm',action='store_true',help='legacy P6, instead of MXW1')
    p.add_argument('--dither',action='store_true');p.add_argument('--budget',type=int,default=LIMIT)
    a=p.parse_args()
    if not 2048<=a.budget<=LIMIT:p.error('budget must be 2048..131072 bytes')
    if a.input.resolve()==a.output.resolve():p.error('input and output must differ')
    try:
        from PIL import Image,ImageOps
    except ImportError:p.error('install python3-pil on host')
    with Image.open(a.input) as src:
        im=ImageOps.exif_transpose(src).convert('RGB')
        try:w,h=map(int,(a.size or ('256x144' if a.ppm else '960x720')).lower().split('x'))
        except ValueError:p.error('size must be WxH')
        if not 1<=w<=960 or not 1<=h<=720:p.error('size outside 960x720 bound')
        if a.ppm:
            if w>320 or h>320 or w*h>43200:p.error('legacy P6 limit: 320 per side and 43200 pixels')
            im=ImageOps.fit(im,(w,h),method=Image.Resampling.LANCZOS)
            data=f'P6\n{w} {h}\n255\n'.encode()+im.tobytes();size=im.size
            if len(data)>a.budget:p.error('P6 exceeds budget')
        else:
            im.thumbnail((w,h),Image.Resampling.LANCZOS);data,size=encode(im,a.budget,a.dither)
    with a.output.open('xb') as f:f.write(data)
    print(f'{a.output}: {size[0]}x{size[1]}, {len(data)} bytes ({"P6" if a.ppm else "MXW1"})')
if __name__=='__main__':main()
