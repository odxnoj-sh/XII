"""Small bounded interpreter for MCC-emitted i386 instructions.
Not a general x86 emulator and not a MINIXEL guest. Rejects unknown opcodes.
Checks actual ELF permissions and instruction/memory bounds.
"""
import struct, math
from fractions import Fraction
MASK=0xffffffff

def sx(x,n=32):return x-(1<<n) if x&(1<<(n-1)) else x
def round_ratio(n,d):
    q,r=divmod(n,d)
    return q+(2*r>d or (2*r==d and q&1))
def binary_round(x,precision,emin=None,emax=None):
    if not isinstance(x,Fraction):return x
    if not x:return x
    sign=-1 if x<0 else 1;n=abs(x.numerator);d=x.denominator;e=n.bit_length()-d.bit_length()
    if (n<d<<e if e>=0 else n<<-e<d):e-=1
    if emax is not None and e>emax:return math.copysign(math.inf,sign)
    exponent=max(emin,e) if emin is not None else e;shift=precision-1-exponent
    q=round_ratio(n<<shift,d) if shift>=0 else round_ratio(n,d<<-shift)
    if not q:return math.copysign(0.,sign)
    if q==1<<precision:q>>=1;shift-=1;exponent+=1
    if emax is not None and exponent>emax:return math.copysign(math.inf,sign)
    return sign*(Fraction(q,1<<shift) if shift>=0 else Fraction(q<<-shift))
def fpdecode(raw,n):
    bits=32 if n==4 else 64;frac=23 if n==4 else 52;bias=127 if n==4 else 1023
    sign=-1 if raw>>(bits-1) else 1;exp=(raw>>frac)&(2*bias+1);m=raw&((1<<frac)-1)
    if exp==2*bias+1:return math.nan if m else math.copysign(math.inf,sign)
    if exp==0 and m==0:return math.copysign(0.,sign)
    e=(exp if exp else 1)-bias-frac;m|=(1<<frac) if exp else 0
    return sign*(Fraction(m<<e) if e>=0 else Fraction(m,1<<-e))
def fpencode(x,n):
    frac=23 if n==4 else 52;bias=127 if n==4 else 1023;sign=(1<<(31 if n==4 else 63)) if x<0 or (isinstance(x,float) and math.copysign(1.,x)<0) else 0
    if isinstance(x,float):
        if math.isnan(x):return sign|((2*bias+1)<<frac)|(1<<(frac-1))
        if math.isinf(x):return sign|((2*bias+1)<<frac)
        if x==0:return sign
        x=Fraction(x)
    x=binary_round(abs(x),frac+1,1-bias,bias)
    if isinstance(x,float):return sign|(((2*bias+1)<<frac) if math.isinf(x) else 0)
    if not x:return sign
    a,b=x.numerator,x.denominator;e=a.bit_length()-b.bit_length()
    if (a<b<<e if e>=0 else a<<-e<b):e-=1
    sub=e<1-bias;shift=frac-(1-bias if sub else e);q=(a<<shift)//b if shift>=0 else a//(b<<-shift)
    return sign|((0 if sub else e+bias)<<frac)|(q&((1<<frac)-1))
def fpcalc(op,a,b):
    if isinstance(a,float) and math.isnan(a) or isinstance(b,float) and math.isnan(b):return math.nan
    if op==0xf9 and b==0:
        if a==0:return math.nan
        return math.copysign(math.inf,(-1 if a<0 else 1)*math.copysign(1.,float(b)))
    if isinstance(a,float) and a==0 and isinstance(b,Fraction):a=Fraction(0)
    if isinstance(b,float) and b==0 and isinstance(a,Fraction):b=Fraction(0)
    x=a+b if op==0xc1 else a-b if op==0xe9 else a*b if op==0xc9 else a/b
    return binary_round(x,64)
class CPU:
    def __init__(self,elf,argv=None,env=None):
        assert elf[:7]==b'\x7fELF\x01\x01\x01'
        self.ip=struct.unpack_from('<I',elf,24)[0];self.reg=[0]*8;self.mem=[];self.out=bytearray();self.flags=(0,0,0,0);self.pf=0;self.x87=[];self.cw=0x037f
        for i in range(struct.unpack_from('<H',elf,44)[0]):
            t,o,v,p,fs,ms,fl,a=struct.unpack_from('<8I',elf,52+32*i);assert t==1 and fs<=ms and o+fs<=len(elf)
            self.mem.append((v,v+ms,bytearray(elf[o:o+fs])+bytearray(ms-fs),fl))
        self.mem.append((0x43ff0000,0x44000000,bytearray(65536),6));self.reg[4]=0x44000000
        argv=[b'program'] if argv is None else argv;env=[] if env is None else env
        vec=[]
        for values in (argv,env):
            pointers=[]
            for value in values:
                self.reg[4]-=len(value)+1;at=self.reg[4];b,i=self.region(at,len(value)+1,2);b[i:i+len(value)+1]=value+b'\0';pointers.append(at)
            self.reg[4]&=~3;self.push(0)
            for at in reversed(pointers):self.push(at)
            vec.append(self.reg[4])
        self.push(vec[1]);self.push(vec[0]);self.push(len(argv))
    def region(self,a,n,perm):
        for lo,hi,b,fl in self.mem:
            if lo<=a and a+n<=hi and fl&perm:return b,a-lo
        raise AssertionError(f'bad memory access {a:#x}+{n} permission {perm} at {self.ip:#x}')
    def read(self,a,n=4,perm=4):
        b,i=self.region(a,n,perm);return int.from_bytes(b[i:i+n],'little')
    def write(self,a,v,n=4):
        b,i=self.region(a,n,2);b[i:i+n]=(v&((1<<(8*n))-1)).to_bytes(n,'little')
    def take(self,n=1):
        x=self.read(self.ip,n,1);self.ip+=n;return x
    def push(self,v):self.reg[4]-=4;self.write(self.reg[4],v)
    def pop(self):x=self.read(self.reg[4]);self.reg[4]+=4;return x
    def setflags(self,x,carry=0,overflow=0):self.flags=(int((x&MASK)==0),int(bool(x&0x80000000)),carry,overflow);self.pf=int((x&255).bit_count()%2==0)
    def cond(self,c):
        z,s,cf,o=self.flags
        return {2:cf,3:not cf,4:z,5:not z,6:cf or z,7:not(cf or z),8:s,9:not s,10:self.pf,11:not self.pf,12:s!=o,13:s==o,14:z or s!=o,15:not z and s==o}[c&15]
    def sub(self,a,b):
        x=(a-b)&MASK;self.setflags(x,int(a<b),int(bool((a^b)&(a^x)&0x80000000)));return x
    def add(self,a,b):
        x=(a+b)&MASK;self.setflags(x,int(a+b>MASK),int(bool(~(a^b)&(a^x)&0x80000000)));return x
    def operand(self,m):
        mod=m>>6;rm=m&7
        if mod==3:return (True,rm)
        if rm==4:
            sib=self.take();base=sib&7;idx=(sib>>3)&7
            a=(0 if mod==0 and base==5 else self.reg[base])+(0 if idx==4 else self.reg[idx]<<(sib>>6))
            if mod==0 and base==5:a+=self.take(4)
        elif mod==0 and rm==5:a=self.take(4)
        else:a=self.reg[rm]
        if mod==1:a+=sx(self.take(),8)
        elif mod==2:a+=sx(self.take(4))
        return False,a&MASK
    def get(self,o,n=4):return (self.reg[o[1]]&((1<<(8*n))-1)) if o[0] else self.read(o[1],n)
    def put(self,o,v,n=4):
        if o[0]:
            mask=(1<<(8*n))-1;self.reg[o[1]]=(self.reg[o[1]]&~mask)|(v&mask)
        else:self.write(o[1],v,n)
    def run(self,limit=500000,syscall=None):
        r=self.reg
        for _ in range(limit):
            start=self.ip;op=self.take();width=4
            if op==0x66:width=2;op=self.take()
            if 0xb8<=op<=0xbf:r[op-0xb8]=self.take(4)
            elif op==0x68:self.push(self.take(4))
            elif 0x50<=op<=0x57:self.push(r[op-0x50])
            elif 0x58<=op<=0x5f:r[op-0x58]=self.pop()
            elif op==0xe8:
                d=sx(self.take(4));self.push(self.ip);self.ip+=d
            elif op==0xe9:d=sx(self.take(4));self.ip+=d
            elif op==0xc3:self.ip=self.pop()
            elif op==0xc9:r[4]=r[5];r[5]=self.pop()
            elif op==0xff:
                m=self.take();o=self.operand(m);assert (m>>3)&7==2;dest=self.get(o);self.push(self.ip);self.ip=dest
            elif op==0x91:r[0],r[1]=r[1],r[0]
            elif op==0x99:r[2]=MASK if r[0]&0x80000000 else 0
            elif op==0xfc:pass
            elif op==0xf3:
                ext=self.take();assert ext in (0xa4,0xaa) and r[1]<=65536
                n=r[1];d,j=self.region(r[7],n,2)
                if ext==0xa4:
                    b,i=self.region(r[6],n,4);d[j:j+n]=b[i:i+n];r[6]+=n
                else:d[j:j+n]=bytes([r[0]&255])*n
                r[7]+=n;r[1]=0
            elif op in (0xd9,0xdd,0xdf,0xdc,0xde):
                m=self.take();group=(m>>3)&7
                if op==0xdf and m==0xe9:
                    right=self.x87.pop();left=self.x87[-1];unordered=any(isinstance(x,float) and math.isnan(x) for x in (left,right))
                    self.flags=(int(unordered or right==left),0,int(unordered or right<left),0);self.pf=int(unordered)
                elif op==0xdd and m==0xd8:self.x87.pop()
                elif op==0xde and m in (0xc1,0xe9,0xc9,0xf9):
                    right=self.x87.pop();left=self.x87.pop();self.x87.append(fpcalc(m,left,right))
                else:
                    o=self.operand(m);assert not o[0],(op,m);addr=o[1]
                    if op in (0xd9,0xdd) and group==0:self.x87.append(fpdecode(self.read(addr,4 if op==0xd9 else 8),4 if op==0xd9 else 8))
                    elif op in (0xd9,0xdd) and group==3:
                        n=4 if op==0xd9 else 8;self.write(addr,fpencode(self.x87.pop(),n),n)
                    elif op==0xdf and group==5:self.x87.append(Fraction(sx(self.read(addr,8),64)))
                    elif op==0xdf and group==7:
                        v=self.x87.pop();n=-(1<<63)
                        if not isinstance(v,float) or math.isfinite(v):
                            mode=(self.cw>>10)&3;q=int(v) if mode==3 else math.floor(v) if mode==1 else math.ceil(v) if mode==2 else round(v)
                            if -(1<<63)<=q<1<<63:n=q
                        self.write(addr,n,8)
                    elif op==0xd9 and group==7:self.write(addr,self.cw,2)
                    elif op==0xd9 and group==5:self.cw=self.read(addr,2)
                    elif op==0xdc and group in (0,4):self.x87[-1]=fpcalc(0xc1 if group==0 else 0xe9,self.x87[-1],fpdecode(self.read(addr,8),8))
                    else:raise AssertionError(f'unsupported x87 {op:x}/{group} at {start:#x}')
                assert len(self.x87)<=8
            elif op==0xcd:
                assert self.take()==0x80
                if r[0]==8:return r[3],bytes(self.out)
                if syscall is not None:r[0]=syscall(self,r[0],r[3],r[1],r[2])&MASK
                elif r[0]==2:
                    assert r[3]==1 and r[2]<=65536;b,i=self.region(r[1],r[2],4);self.out+=b[i:i+r[2]];r[0]=r[2]
                else:raise AssertionError(f'unsupported syscall {r[0]}')
            elif op==0x05:r[0]=self.add(r[0],self.take(4))
            elif op==0x3d:self.sub(r[0],self.take(4))
            elif op==0x0f:
                ext=self.take()
                if 0x80<=ext<=0x8f:
                    d=sx(self.take(4));self.ip+=d if self.cond(ext) else 0
                elif 0x90<=ext<=0x9f:
                    m=self.take();self.put(self.operand(m),int(self.cond(ext)),1)
                elif ext in (0xb6,0xb7,0xbe,0xbf):
                    m=self.take();o=self.operand(m);n=1 if ext in (0xb6,0xbe) else 2;v=self.get(o,n);r[(m>>3)&7]=(sx(v,n*8) if ext in (0xbe,0xbf) else v)&MASK
                elif ext in (0xa5,0xad):
                    m=self.take();o=self.operand(m);a=self.get(o);b=r[(m>>3)&7];n=r[1]&31
                    if n:self.put(o,(a<<n|b>>(32-n)) if ext==0xa5 else (a>>n|b<<(32-n)))
                elif ext==0xaf:
                    m=self.take();o=self.operand(m);i=(m>>3)&7;r[i]=(r[i]*self.get(o))&MASK
                else:raise AssertionError(f'unsupported 0f {ext:02x} at {start:#x}')
            elif op in (0xf6,0x87,0x11,0x89,0x8b,0x88,0x8d,0x01,0x29,0x21,0x09,0x31,0x39,0x85,0x69,0x81,0x83,0xf7,0xd3):
                m=self.take();i=(m>>3)&7;o=self.operand(m)
                if op==0x8d:assert not o[0];r[i]=o[1]
                elif op in (0x89,0x88):self.put(o,r[i],1 if op==0x88 else width)
                elif op==0x87:
                    v=self.get(o);self.put(o,r[i]);r[i]=v
                elif op==0xf6:
                    assert i==0;self.setflags(self.get(o,1)&self.take())
                elif op==0x11:
                    a=self.get(o);b=r[i];v=a+b+self.flags[2]
                    self.put(o,v);self.setflags(v,int(v>MASK),int(bool(~(a^b)&(a^v)&0x80000000)))
                elif op==0x8b:r[i]=self.get(o,width)
                elif op==0x69:r[i]=(self.get(o)*self.take(4))&MASK
                elif op in (0x81,0x83):
                    a=self.get(o);b=self.take(4) if op==0x81 else sx(self.take(),8)&MASK
                    if i==0:self.put(o,self.add(a,b))
                    elif i==1:self.put(o,a|b);self.setflags(a|b)
                    elif i==4:self.put(o,a&b);self.setflags(a&b)
                    elif i==6:self.put(o,a^b);self.setflags(a^b)
                    elif i==5:self.put(o,self.sub(a,b))
                    elif i==7:self.sub(a,b)
                    else:raise AssertionError(f'unsupported group {op:x}/{i}')
                elif op==0xf7:
                    a=self.get(o)
                    if i==2:self.put(o,~a)
                    elif i==3:self.put(o,self.sub(0,a))
                    elif i==4:
                        product=r[0]*a;r[0]=product&MASK;r[2]=product>>32
                    elif i in (6,7):
                        n=(r[2]<<32)|r[0];d=a
                        if i==7:n=sx(n,64);d=sx(d)
                        assert d!=0;q=abs(n)//abs(d)*(1 if (n>=0)==(d>=0) else -1);rem=n-q*d
                        assert (-2**31<=q<2**31) if i==7 else (0<=q<=MASK)
                        r[0]=q&MASK;r[2]=rem&MASK
                    else:raise AssertionError(f'unsupported f7/{i}')
                elif op==0xd3:
                    a=self.get(o);n=r[1]&31;assert i in (4,5,7);self.put(o,(a<<n if i==4 else a>>n if i==5 else sx(a)>>n))
                else:
                    a=self.get(o);b=r[i]
                    if op==0x01:self.put(o,self.add(a,b))
                    elif op==0x29:self.put(o,self.sub(a,b))
                    elif op==0x39:self.sub(a,b)
                    else:
                        v=a&b if op in (0x21,0x85) else a|b if op==0x09 else a^b;self.setflags(v)
                        if op!=0x85:self.put(o,v)
            else:raise AssertionError(f'unsupported opcode {op:02x} at {start:#x}')
        raise AssertionError('instruction budget exhausted')

def execute(elf,argv=None,env=None):return CPU(elf,argv,env).run()
