"""Additional upstream utility tests with MCC-generated code and modeled syscalls."""
from mxlibctest import Kernel,ABI
from mccemu import CPU
class TempModel(Kernel):
 def call(self,c,n,a,b,d):
  if n==ABI['UNLINK']:
   p=self.cstr(c,a)
   if p not in self.files:return -2
   # Keep the inode behind an open descriptor, not the original pathname.
   tmp='@unlinked:'+p;self.files[tmp]=self.files.pop(p);self.ids[tmp]=self.ids.pop(p)
   for f in self.fds.values():
    if f[0]==p:f[0]=tmp
   return 0
  return super().call(c,n,a,b,d)
def extended_finish(out):
 count=0
 def case(name,args,data=b'',want=b'',rc=0,files=None):
  nonlocal count
  c=CPU(out['sbase-'+name].read_bytes(),argv=[name.encode(),*[a.encode() for a in args]])
  k=TempModel(c);k.files['/a']=bytearray(data);k.ids['/a']=10;k.fds[0]=['/a',0,0]
  got=c.run(limit=12000000,syscall=k.call);assert got[0]==rc and (want is None or got[1]==want),(name,args,got,want,rc)
  if files:
   for p,v in files.items():assert k.files.get(p)==v,(name,p,k.files.get(p),v)
  # Upstream sponge deliberately returns with its temp and output
  # descriptors open; the kernel closes them on process exit.  The model
  # stops at SYS_EXIT, so require explicit closure only for other tools.
  if not rc and name!='sponge':assert not [fd for fd in k.fds if fd>=3],k.fds
  count+=1
 case('wc',[],b'a b\nc\n',b'2 3 6\n')
 case('wc',['-m'], 'ə😀\n'.encode(),b'3\n')
 case('wc',['-c'], 'ə😀\n'.encode(),b'7\n')
 case('wc',['-lw'], 'a\u2003b\n'.encode(),b'1 2\n')
 case('wc',['-m'],b'\xffx\n',b'2\n')
 case('wc',['/a','/a'],b'x\n',b'1 1 2 /a\n1 1 2 /a\n2 2 4 total\n')
 case('wc',['/missing'],rc=1,want=None)
 case('split',['-l','1','/a','/p'],b'a\nb\nc',files={'/paa':b'a\n','/pab':b'b\n','/pac':b'c'})
 case('split',['-b','2','-d','/a','/p'],b'abcde',files={'/p00':b'ab','/p01':b'cd','/p02':b'e'})
 case('split',['-b','0'],rc=1,want=None)
 case('split',['-a','0','-b','1','/a','/p'],b'ab',rc=1,want=None)
 case('sponge',['/a'],b'old\0content\n',files={'/a':b'old\0content\n'})
 case('sponge',['/b'],b'new',files={'/b':b'new'})
 case('seq',['3'],want=b'1\n2\n3\n')
 case('seq',['3','-1','1'],want=b'3\n2\n1\n')
 case('seq',['0','0.25','0.75'],want=b'0.00\n0.25\n0.50\n0.75\n')
 case('seq',['0.1','0.1','0.3'],want=b'0.1\n0.2\n0.3\n')
 case('seq',['-w','8','10'],want=b'08\n09\n10\n')
 case('seq',['-s',',','1','3'],want=b'1,2,3\n')
 case('seq',['-f','%.1f','2'],want=b'1.0\n2.0\n')
 case('seq',['1','0','2'],rc=1)
 case('seq',['-f','%s','2'],rc=1,want=None)
 print(f'sbase: {count} additional execution/error scenarios PASS (syscall model)')
