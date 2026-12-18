"""Additional upstream sbase ports: machine code + syscall model."""
from mxlibctest import Kernel,ABI
from mccemu import CPU

def extended_more(out):
    count=0
    def case(name,args,want=None,rc=0,data=b'',other=b'',env=(),tty=False,files=None):
        nonlocal count
        c=CPU(out['sbase-'+name].read_bytes(),argv=[name.encode(),*[a.encode() for a in args]],env=[e.encode() for e in env]);k=Kernel(c)
        k.files.update({'/a':bytearray(data),'/b':bytearray(other)});k.ids.update({'/a':10,'/b':11});k.fds[0]=['/a',0,0]
        def call(c,n,a,b,d):
            if n==ABI['TTYNAME']:
                if not tty:return -25
                for i,x in enumerate(b'/dev/cons\0'):c.write(b+i,x,1)
                return 0
            return k.call(c,n,a,b,d)
        got=c.run(limit=10000000,syscall=call)
        assert got[0]==rc and (want is None or got[1]==want),(name,args,got,want,rc)
        if files:
            for p,v in files.items():assert k.files[p]==v,(name,p,k.files[p],v)
        # tee, like upstream sponge, relies on process-exit descriptor
        # reclamation; the SYS_EXIT boundary in the model keeps them.
        if not rc and name!='tee':assert not [fd for fd in k.fds if fd>=3],k.fds
        count+=1
    case('tty',[],b'/dev/cons\n',tty=True)
    case('tty',[],b'not a tty\n',rc=1)
    case('env',['-i','A=one','B=two'],b'A=one\nB=two\n',env=['OLD=yes'])
    case('env',['-u','A','B=new'],b'B=new\n',env=['A=one','B=old'])
    case('env',['-i'],b'',env=['A=one'])
    case('tee',['/b'],b'a\x00b\n',data=b'a\x00b\n',other=b'old',files={'/b':b'a\x00b\n'})
    case('tee',['-a','/b'],b'new',data=b'new',other=b'old',files={'/b':b'oldnew'})
    case('tee',[],b'abc',data=b'abc')
    case('comm',['/a','/b'],b'a\n\t\tb\n\tc\n',data=b'a\nb\n',other=b'b\nc\n')
    case('comm',['-12','/a','/b'],b'b\n',data=b'a\nb\n',other=b'b\nc\n')
    case('comm',['/a','/b'],b'\tx\n',other=b'x\n')
    case('grep',['a','/a'],b'abc\n',data=b'abc\nxyz\n')
    case('grep',['-E','^(a|b)+$','/a'],b'aba\nb\n',data=b'aba\nb\nabc\n')
    case('grep',['-in','abc','/a'],b'2:ABC\n',data=b'xxx\nABC\n')
    case('grep',['-F','[a]','/a'],b'[a]\n',data=b'[a]\na\n')
    case('grep',['-v','-c','a','/a'],b'1\n',data=b'a\nb\n')
    case('grep',['-x','a','/a'],b'a\n',data=b'aa\na\n')
    case('grep',['-w','cat','/a'],b'a cat!\n',data=b'a cat!\ncats\n')
    case('grep',['-q','none','/a'],b'',rc=1,data=b'other\n')
    case('grep',['[','/a'],rc=2,data=b'a\n')
    print(f'sbase: {count} additional execution/error scenarios PASS (syscall model)')
