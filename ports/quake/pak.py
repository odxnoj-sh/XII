from pathlib import Path
import struct
import sys

def entries(path):
    data=open(path,'rb').read()
    _,start,size=struct.unpack('<4sii',data[:12])
    for i in range(start,start+size,64):
        name,at,length=struct.unpack('<56sii',data[i:i+64])
        yield name.split(b'\0')[0].decode(),data[at:at+length]

def save(path,files):
    with open(path,'wb') as out:
        out.write(bytes(12))
        table=b''
        for name,data in files:
            table+=struct.pack('<56sii',name.encode(),out.tell(),len(data))
            out.write(data)
        start=out.tell()
        out.write(table)
        out.seek(0)
        out.write(struct.pack('<4sii',b'PACK',start,len(table)))

base,extra=dict(entries('id1/pak0.pak')),dict(entries('id1/pak1.pak'))
extra['default.cfg']=(Path(__file__).parent/'default.cfg').read_bytes()
maps={x:y for x,y in base.items() if x.startswith(('maps/','progs/'))}
save(sys.argv[2],sorted((maps if sys.argv[1]=='maps' else {x:y for x,y in base.items() if x not in maps}|extra).items()))
