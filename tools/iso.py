import pathlib, struct, sys
boot, kernel, dest = map(pathlib.Path, sys.argv[1:])
block = 2048
payload = kernel.read_bytes()
n = (len(payload)+2047)//2048
if not 0 < n <= 8192 or not 0 < boot.stat().st_size <= block:
    raise ValueError("boot loader exceeds 2 KiB or kernel exceeds 16 MiB (or is empty)")
iso = bytearray((24+n)*block)
def put(sec, off, data):
    i = sec*block+off
    iso[i:i+len(data)] = data
def both(n, size):
    return n.to_bytes(size,'little')+n.to_bytes(size,'big')
def record(extent, length, name, flags):
    r = bytes(2)+both(extent,4)+both(length,4)+bytes([126,1,1,0,0,0,0,flags,0,0])+both(1,2)+bytes([len(name)])+name
    r += bytes(len(r)%2)
    return bytes([len(r)])+r[1:]
root = record(21,block,b'\0',2)
put(16,0,b'\x01CD001\x01\0'+b'MINIXEL'.ljust(32)+b'MINIXEL'.ljust(32))
put(16,80,both(24+n,4)); put(16,120,both(1,2)*2+both(block,2)+both(10,4))
put(16,140,struct.pack('<I',19)); put(16,148,struct.pack('>I',20))
put(16,156,root); put(16,881,b'\1')
put(17,0,b'\0CD001\1'+b'EL TORITO SPECIFICATION'.ljust(32,b'\0')+bytes(32)+struct.pack('<I',22))
put(18,0,b'\xffCD001\1')
for sec,order in [(19,'<'),(20,'>')]:
    put(sec,0,struct.pack(order+'BBIHBB',1,0,21,1,0,0))
put(21,0,root+record(21,block,b'\1',2)+record(23,block,b'BOOT.BIN;1',0)+record(24,len(payload),b'KERNEL.BIN;1',0))
entry=bytearray(32); entry[0]=1; entry[30:]=b'\x55\xaa'
struct.pack_into('<H',entry,28,-sum(struct.unpack('<16H',entry))&65535)
put(22,0,entry+struct.pack('<BBHBBHI',0x88,0,0,0,0,4,23))
put(23,0,boot.read_bytes()); put(24,0,payload)
dest.write_bytes(iso)
