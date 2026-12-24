import contextlib, socket, socketserver, ssl, struct, subprocess, threading
from pathlib import Path
class Echo(socketserver.BaseRequestHandler):
    def handle(self):
        data=bytearray()
        while True:
            part=self.request.recv(4096)
            if not part:break
            data.extend(part)
        self.request.sendall(data)
class Http(socketserver.BaseRequestHandler):
    def handle(self):
        wire=b''
        while b'\r\n\r\n' not in wire:
            piece=self.request.recv(2048)
            if not piece:return
            wire+=piece
        if wire.startswith(b'GET /ca '):
            body=self.server.test_ca
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body)
        elif wire.startswith(b'GET /other-ca '):
            body=self.server.test_other
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body)
        elif wire.startswith(b'GET /ca-bundle '):
            body=self.server.test_bundle
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body)
        elif wire.startswith(b'GET /redirect-https '):
            self.request.sendall(b'HTTP/1.0 302 Found\r\nLocation: /xii\r\nContent-Length: 0\r\n\r\n')
        elif wire.startswith(b'GET /tls-redirect-relative '):
            self.request.sendall(b'HTTP/1.0 307 Temporary Redirect\r\nLocation: xii\r\nContent-Length: 0\r\n\r\n')
        elif wire.startswith(b'GET /downgrade '):
            self.request.sendall(b'HTTP/1.0 302 Found\r\nLocation: http://example.test/\r\nContent-Length: 0\r\n\r\n')
        elif wire.startswith(b'GET /tls-chunked '):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n')
        elif wire.startswith(b'GET /binary '):
            body=Path('build/bin/kcc').read_bytes()
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body)
        elif wire.startswith(b'GET /redirect-absolute '):
            self.request.sendall(b'HTTP/1.0 302 Found\r\nLocation: http://10.0.2.2:%d/chunked\r\nContent-Length: 0\r\n\r\n' % self.server.server_address[1])
        elif wire.startswith(b'GET /redirect-relative '):
            self.request.sendall(b'HTTP/1.0 307 Temporary Redirect\r\nLocation: chunked\r\nContent-Length: 0\r\n\r\n')
        elif wire.startswith(b'GET /redirect-loop '):
            self.request.sendall(b'HTTP/1.0 302 Found\r\nLocation: /redirect-loop\r\nContent-Length: 0\r\n\r\n')
        elif wire.startswith(b'GET /chunked '):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5;part=1\r\nhello\r\n6\r\n world\r\n0\r\nX-Test: done\r\n\r\n')
        elif wire.startswith(b'GET /dir/moved '):
            self.request.sendall(b'HTTP/1.1 302 Found\r\nLocation: .././chunked?x=1#fragment\r\n\r\n')
        elif wire.startswith(b'GET /chunked?x=1 '):
            self.request.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok')
        elif wire.startswith(b'GET /short '):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: 12\r\n\r\nshort')
        elif wire.startswith(b'GET /page '):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n\r\n<title>t</title><link rel=stylesheet href=page.css><h1>Page</h1><p>a <a href=x>b</a><p class=off>no</p><ul><li>c</ul>')
        elif wire.startswith(b'GET /page.css '):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Type: text/css\r\n\r\n.off{display:none}')
        elif wire.startswith(b'GET /to-page '):
            self.request.sendall(b'HTTP/1.0 302 Found\r\nLocation: page\r\nContent-Length: 0\r\n\r\n')
        elif wire.startswith(b'GET /gone '):
            self.request.sendall(b'HTTP/1.0 404 Not Found\r\nContent-Type: text/html\r\n\r\n<p>gone')
        elif wire.startswith(b'GET /xii HTTP/1.'):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: 20000\r\n\r\n'+b'x'*20000)
class DNS(socketserver.BaseRequestHandler):
    def handle(self):
        b,s=self.request
        if b[12:]==b'\x03xii\x04test\0\0\1\0\1':
            s.sendto(b[:2]+bytes.fromhex('81800001000100000000')+b[12:]+bytes.fromhex('c00c000100010000001e0004')+bytes([10,0,2,2]),self.client_address)
        elif b'broken' in b:
            s.sendto(b[:2]+bytes.fromhex('81800001000100000000c00c'),self.client_address)
def drop_syn(vm,tmp,port,expect,cmd,want,ports=1):
    path=str((Path(tmp)/'discard.sock').resolve())
    with socket.socket(socket.AF_UNIX) as listener:
        listener.bind(path);listener.listen(1);listener.settimeout(5);seen=set()
        vm.qmp('chardev-add',{'id':'discard','backend':{'type':'socket','data':{
            'addr':{'type':'unix','data':{'path':path}},'server':False}}})
        with listener.accept()[0] as conn:
            conn.settimeout(10)
            vm.qmp('object-add',{'qom-type':'filter-redirector','id':'loss','netdev':'lan','queue':'rx','outdev':'discard'})
            vm.p.stdin.write((cmd+'\n').encode());vm.p.stdin.flush()
            try:
                with conn.makefile('rb') as wire:
                    while True:
                        size=struct.unpack('>I',wire.read(4))[0]
                        packet=wire.read(size)
                        if packet[12:14]!=b'\x08\x00' or packet[23]!=6:continue
                        tcp=14+4*(packet[14]&15)
                        if int.from_bytes(packet[tcp+2:tcp+4],'big')==port and packet[tcp+13]&2:seen.add(packet[tcp:tcp+2])
                        if len(seen)==ports:break
            finally:
                vm.qmp('object-del',{'id':'loss'})
        vm.qmp('chardev-remove',{'id':'discard'})
    Path(path).unlink()
    expect(vm.prompt(),cmd+'\n'+want)

def network(Guest,tmp,expect,includes):
    with contextlib.ExitStack() as stack:
        ports=[]
        for cls,handler in [(socketserver.TCPServer,Echo),(socketserver.TCPServer,Http),(socketserver.UDPServer,DNS)]:
            srv=stack.enter_context(cls(('127.0.0.1',0),handler));threading.Thread(target=srv.serve_forever,daemon=True).start();stack.callback(srv.shutdown);ports.append(srv.server_address[1])
        socket_tests(Guest,tmp,expect)
        print("Native KCC socket loopback: PASS",flush=True)
        with Guest(tmp,8,network=True) as vm:
            expect(vm.prompt(),'')
            expect(vm.cmd('ifconfig -l'),'ether0 ethernet\n')
            includes(vm.cmd('dhclient ether0'),'10.0.2.15 255.255.255.0')
            includes(vm.cmd('dhclient ether0; ifconfig ether0'),'10.0.2.15','lease bound')
            vm.qmp('set_link',{'name':'ether0','up':False})
            includes(vm.cmd('sleep 1; ifconfig ether0'),'link down')
            vm.qmp('set_link',{'name':'ether0','up':True})
            for _ in range(15):
                state=vm.cmd('sleep 1; ifconfig ether0')
                if 'lease bound' in state:break
            includes(state,'link up','lease bound')
            expect(vm.cmd('host localhost'),'127.0.0.1\n')
            expect(vm.cmd('route; cat /net/dns'),'10.0.2.2\n10.0.2.3\n')
            ping=vm.cmd('ping -c 3 10.0.2.2')
            for seq in range(1,4):includes(ping,f'64 bytes from 10.0.2.2 icmp_seq={seq} ttl=',' ms')
            includes(ping,'3 packets transmitted, 3 received, 0% packet loss')
            includes(vm.cmd('route -n'),'10.0.2.0 0.0.0.0 255.255.255.0 ether0','0.0.0.0 10.0.2.2')
            includes(vm.cmd('ifconfig'),'ether0','ether 52:54:','inet 10.0.2.15 netmask 255.255.255.0','link up')
            includes(vm.cmd('ping -c 0 10.0.2.2; echo $?'),'usage: ping','2\n')
            expect(vm.cmd(f'host xii.test 10.0.2.2!{ports[2]}'),'10.0.2.2\n')
            expect(vm.cmd(f'host broken.test 10.0.2.2!{ports[2]}; echo $?'),'host: cannot resolve host\n1\n')
            expect(vm.cmd(f'echo payload | nc 10.0.2.2 {ports[0]}'),'payload\n')
            drop_syn(vm,tmp,ports[1],expect,f'httpget http://10.0.2.2:{ports[1]}/chunked','hello world')
            n=len(b'HTTP/1.0 200 OK\r\nContent-Length: 20000\r\n\r\n')+20000
            expect(vm.cmd(f'httpget -i http://10.0.2.2:{ports[1]}/xii | wc -c'),str(n)+'\n')
            expect(vm.cmd(f'httpget -i http://10.0.2.2:{ports[1]}/xii | head -2'),'HTTP/1.0 200 OK\nContent-Length: 20000\n')
            expect(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/xii | wc -c'),'20000\n')
            expect(vm.cmd(f'httpget -o /tmp/download http://10.0.2.2:{ports[1]}/binary && cmp /tmp/download /bin/kcc; echo $?'),'0\n')
            expect(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/redirect-absolute | wc -c'),'11\n')
            expect(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/redirect-relative | wc -c'),'11\n')
            expect(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/dir/moved'),'ok')
            expect(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/chunked | wc -c'),'11\n')
            includes(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/redirect-loop; echo $?'),'redirect limit exceeded','1\n')
            includes(vm.cmd(f'echo keep > /tmp/short; httpget -o /tmp/short http://10.0.2.2:{ports[1]}/short; echo $?; cat /tmp/short'),'interrupted response','1\nkeep\n')
            expect(vm.cmd(f'web -d http://10.0.2.2:{ports[1]}/to-page; echo $?'),'Page\n\na b\n\n  * c\n0\n')
            expect(vm.cmd(f'web -d http://10.0.2.2:{ports[1]}/gone; echo $?'),'gone\n0\n')
            includes(vm.cmd(f'web -d http://10.0.2.2:{ports[1]}/short; echo $?'),'Cannot open page','incomplete or malformed response','\n1\n')
            expect(vm.cmd('ls /tmp | grep web; echo $?'),'1\n')
            includes(vm.cmd('httpget https://xii.test/; echo $?'),'httpget:', 'HTTPS request failed','1\n')
            expect(vm.cmd(f'host silent.test 10.0.2.2!{ports[2]}; echo $?'),'host: cannot resolve host\n1\n')
            includes(vm.cmd('ifconfig 10.0.2.40 255.255.255.0; route 10.0.2.2; ping 10.0.2.2'),'1 packets transmitted, 1 received')
            includes(vm.cmd('netstat'),'connections 0\n','driver rtl8139')
            expect(vm.cmd('ifconfig ether0 dns 10.0.2.2; cat /net/ether0/dns; dhclient -r ether0; cat /net/ether0/ip'),'10.0.2.2\n0.0.0.0 0.0.0.0\n')
            vm.qmp('set_link',{'name':'ether0','up':False})
            includes(vm.cmd('sleep 1; ifconfig ether0'),'link down')
            vm.qmp('set_link',{'name':'ether0','up':True})
            includes(vm.cmd('dhclient ether0; ifconfig ether0'),'link up','lease bound')
            expect(vm.cmd('ls /net/tcp; ls /net/udp; ls /net/icmp'),'clone\nclone\nclone\n')
        print('Native RTL8139 IPv4/DHCP/DNS/ICMP/TCP/HTTP: PASS',flush=True)
        tls_tests(Guest,tmp,expect,includes,stack)

def dhcp_timer(Guest,tmp,expect,includes):
    server=socket.inet_aton('192.0.2.1')
    address=socket.inet_aton('192.0.2.10')
    mac=bytes.fromhex('020000000001')
    broadcast=b'\xff'*6
    renewed=threading.Event()

    def reply(frame):
        if frame[12:14]==b'\x08\x06' and frame[20:22]==b'\x00\x01' and frame[38:42]==server:
            return frame[6:12]+mac+frame[12:20]+b'\x00\x02'+mac+server+frame[22:32]
        if frame[12:14]!=b'\x08\x00' or frame[23]!=17:return
        udp=14+4*(frame[14]&15)
        if frame[udp:udp+4]!=struct.pack('>HH',68,67):return
        msg=frame[udp+8:]
        opts={};i=240
        while i<len(msg) and msg[i]!=255:
            code=msg[i];i+=1
            if not code:continue
            n=msg[i];opts[code]=msg[i+1:i+1+n];i+=1+n
        kind=opts.get(53)
        if kind not in (b'\x01',b'\x03'):return
        renewal=kind==b'\x03' and msg[12:16]==address
        dns=socket.inet_aton('192.0.2.54' if renewal else '192.0.2.53')
        fields=[(53,b'\x02' if kind==b'\x01' else b'\x05'),(54,server),
                (1,socket.inet_aton('255.255.255.0')),(3,server),(6,dns),
                (51,struct.pack('>I',180)),(58,struct.pack('>I',60)),(59,struct.pack('>I',120))]
        boot=bytearray(msg[:240]);boot[0]=2;boot[16:20]=address
        for code,data in fields:boot.extend(bytes([code,len(data)])+data)
        boot.append(255)
        payload=struct.pack('>HHHH',67,68,8+len(boot),0)+boot
        ip=bytearray(struct.pack('>BBHHHBBH4s4s',0x45,0,20+len(payload),0,0,64,17,0,server,b'\xff'*4))
        checksum=sum(struct.unpack('>10H',ip))
        while checksum>>16:checksum=(checksum&65535)+(checksum>>16)
        ip[10:12]=struct.pack('>H',checksum^65535)
        if renewal:renewed.set()
        return broadcast+mac+b'\x08\x00'+ip+payload

    def serve(peer):
        with peer.makefile('rb') as stream:
            while header:=stream.read(4):
                frame=stream.read(struct.unpack('>I',header)[0])
                packet=reply(frame)
                if packet:peer.sendall(struct.pack('>I',len(packet))+packet)

    with contextlib.ExitStack() as stack:
        peer,lan=socket.socketpair()
        stack.enter_context(peer);stack.enter_context(lan)
        with Guest(tmp,8,network=True,lanfd=lan.fileno()) as vm:
            lan.close()
            thread=threading.Thread(target=serve,args=(peer,),daemon=True);thread.start()
            vm.prompt()
            includes(vm.cmd('dhclient ether0'),'192.0.2.10')
            expect(vm.cmd('cat /net/dns'),'192.0.2.53\n')
            assert renewed.wait(75),'no timer-driven DHCPREQUEST'
            expect(vm.cmd('sleep 1; cat /net/dns'),'192.0.2.54\n')
        thread.join(2)
    print('Native DHCP T1 renewal and replacement DNS option: PASS',flush=True)

def letsencrypt(Guest,tmp,expect,includes):
    with Guest(tmp,64,network=True,cpu='max',timeout=120) as vm:
        vm.prompt();includes(vm.cmd('dhclient ether0'),'10.0.2.15')
        for host in ('letsencrypt.org','wiby.me','example.com'):
            out=vm.cmd(f'httpsget https://{host}/ > /tmp/page; echo $?; wc -c < /tmp/page')
            status,size=out.splitlines()
            expect(status,'0')
            assert int(size)>0,host
            print(f'{host}: verified HTTPS, {size} bytes',flush=True)
        for host in ('expired','wrong.host','self-signed','untrusted-root'):
            out=vm.cmd(f'httpsget https://{host}.badssl.com/ > /tmp/page; echo $?; wc -c < /tmp/page')
            includes(out,'httpsget:','\n1\n0\n')
            print(f'{host}.badssl.com: rejected',flush=True)

def github_release(Guest,tmp,expect,includes):
    with Guest(tmp,64,network=True,cpu='max',timeout=120) as vm:
        vm.prompt();includes(vm.cmd('dhclient ether0'),'10.0.2.15')
        url='https://github.com/cli/cli/releases/download/v2.106.0/gh_2.106.0_checksums.txt'
        out=vm.cmd(f'httpget -o /tmp/gh-checksums {url}; echo $?; wc -c < /tmp/gh-checksums')
        expect(out,'0\n1971\n')
        includes(vm.cmd('head -1 /tmp/gh-checksums'),'31c0befe386fbd8d02e51c19870e04548008a2024d67fd99a4af5680c8d4ad18  gh_2.106.0_linux_386.deb')
    print('Native QEMU GitHub Release HTTPS asset download: PASS',flush=True)

def socket_tests(Guest,tmp,expect):
    source = """#include <arpa/inet.h>
#include <poll.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <errno.h>
#include <sys/wait.h>
int main(void){
struct sockaddr_in a={0}; struct sockaddr *p=(struct sockaddr*)&a;
socklen_t n=sizeof(a); int f,g,h,i,status;
char c; a.sin_family=AF_INET;
struct addrinfo *res;
if(getaddrinfo("localhost","http",0,&res))return 14;
freeaddrinfo(res);
char noise[32];if(getentropy(noise,sizeof(noise)))return 15;
if(inet_pton(AF_INET,"127.0.0.1",&a.sin_addr)!=1)return 1;
f=socket(AF_INET,SOCK_DGRAM|SOCK_NONBLOCK,0);
if(f<0||bind(f,p,n)||getsockname(f,p,&n)||!a.sin_port)return 2;
if(recv(f,&c,1,0)!=-1||errno!=EAGAIN)return 3;
if(sendto(f,"x",1,0,p,n)!=1)return 4;
struct pollfd q={f,POLLIN,0};if(poll(&q,1,2000)!=1)return 5;
fd_set set;FD_ZERO(&set);FD_SET(f,&set);if(select(f+1,&set,0,0,0)!=1)return 13;
if(recvfrom(f,&c,1,0,p,&n)!=1||c!=120)return 6;
for(i=0;i<5;i++){c=i;if(sendto(f,&c,1,0,p,n)!=1)return 17;}
sleep(1);
for(i=0;i<4;i++)if(recv(f,&c,1,0)!=1||c!=i)return 18;
if(recv(f,&c,1,0)!=-1||errno!=EAGAIN)return 19;
if(sendto(f,"",0,0,p,n)||poll(&q,1,2000)!=1||recv(f,&c,1,0))return 20;
close(f);a.sin_port=0;
f=socket(AF_INET,SOCK_STREAM,0);
int one=1;if(setsockopt(f,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one)))return 16;
if(f<0||bind(f,p,n)||getsockname(f,p,&n)||listen(f,2))return 7;
int clients[2];
for(i=0;i<2;i++){clients[i]=socket(AF_INET,SOCK_STREAM,0);if(connect(clients[i],p,n))return 21;}
for(i=0;i<2;i++){h=accept(f,0,0);if(h<0)return 22;close(h);close(clients[i]);}
for(i=0;i<10;i++){
int pid=fork();if(pid<0)return 8;
if(!pid){close(f);g=socket(AF_INET,SOCK_STREAM,0);
if(g<0||connect(g,p,n)||write(g,"z",1)!=1)_exit(9);
if(!i){char b[2048];unsigned off=0;int count;
if(fcntl(g,F_SETFL,O_NONBLOCK))_exit(27);
while(off<131072){for(int j=0;j<2048;j++)b[j]=(off+j)%233;
count=write(g,b,131072-off<2048?131072-off:2048);if(count<0){struct pollfd w={g,POLLOUT,0};
if(errno!=EAGAIN||poll(&w,1,4000)!=1)_exit(28);}else off+=count;}
if(fcntl(g,F_SETFL,0)||shutdown(g,SHUT_WR))_exit(29);}
if(recv(g,&c,0,0)!=0||read(g,&c,1)!=1||c!=122)_exit(10);
_exit(0);}
h=accept(f,0,0);if(h<0||read(h,&c,1)!=1)return 11;
if(!i){unsigned off=0;char b[731];int count;
while((count=read(h,b,sizeof(b)))>0){for(int j=0;j<count;j++)if((unsigned char)b[j]!=off++%233)return 30;}
if(count<0||off!=131072)return 31;}
if(write(h,&c,1)!=1)return 11;
close(h);if(waitpid(pid,&status,0)!=pid||status)return 12;
}
close(f);
int child=fork();if(!child){
for(i=0;i<6;i++)if(socket(AF_INET,i<3?SOCK_DGRAM:SOCK_STREAM,0)<0)_exit(23);
if(socket(AF_INET,SOCK_DGRAM,0)>=0||errno!=ENFILE)_exit(24);
_exit(0);}
if(waitpid(child,&status,0)!=child||status)return 25;
for(i=0;i<6;i++)if(socket(AF_INET,i<3?SOCK_DGRAM:SOCK_STREAM,0)<0)return 26;
return 0;}
"""
    with Guest(tmp,64,cpu="max") as vm:
        vm.prompt()
        for i,line in enumerate(source.splitlines()):
            expect(vm.cmd("echo '"+line+"' "+('>' if not i else '>>')+' /tmp/s.c'),'')
        expect(vm.cmd('kcc -I /usr/include -c /tmp/s.c -o /tmp/s.o; echo $?'),'0\n')
        expect(vm.cmd('kcc --link /tmp/s.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/s; echo $?'),'0\n')
        expect(vm.cmd('/tmp/s; echo $?'),'0\n')

def tls_tests(Guest,tmp,expect,includes,stack):
    tmp=Path(tmp)
    def openssl(*args):
        subprocess.run(['openssl',*args],cwd=tmp,check=True,capture_output=True)
    openssl('req','-x509','-newkey','rsa:2048','-nodes','-keyout','ca.key','-out','ca.pem',
            '-subj','/CN=XII test root','-days','2','-addext','basicConstraints=critical,CA:TRUE')
    openssl('x509','-in','ca.pem','-outform','DER','-out','ca.der')
    openssl('req','-x509','-newkey','rsa:2048','-nodes','-keyout','other.key','-out','other.pem',
            '-subj','/CN=unrelated test root','-days','2','-addext','basicConstraints=critical,CA:TRUE')
    openssl('x509','-in','other.pem','-outform','DER','-out','other.der')
    openssl('req','-new','-newkey','rsa:2048','-nodes','-keyout','leaf.key','-out','leaf.csr','-subj','/CN=xii.test')
    (tmp/'ext').write_text('subjectAltName=DNS:xii.test\nbasicConstraints=critical,CA:FALSE\n')
    (tmp/'ca.ext').write_text('basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign\n')
    for name,parent,parentkey,serial in [('int1','ca','ca.key','18'),('int2','int1','int1.key','19')]:
        openssl('req','-new','-newkey','rsa:2048','-nodes','-keyout',name+'.key','-out',name+'.csr','-subj','/CN=XII '+name)
        openssl('x509','-req','-in',name+'.csr','-CA',parent+'.pem','-CAkey',parentkey,'-set_serial',serial,
                '-extfile','ca.ext','-days','1','-out',name+'.pem')
    def serve(days=None):
        srv=stack.enter_context(socketserver.ThreadingTCPServer(('127.0.0.1',0),Http))
        srv.test_ca=(tmp/'ca.der').read_bytes()
        srv.test_other=(tmp/'other.der').read_bytes()
        srv.test_bundle=srv.test_ca+srv.test_other
        if days is not None:
            openssl('x509','-req','-in','leaf.csr','-CA','int2.pem','-CAkey','int2.key','-set_serial','17',
                    '-extfile','ext','-days',str(days),'-out','leaf.pem')
            (tmp/'leaf-chain.pem').write_bytes((tmp/'leaf.pem').read_bytes()+(tmp/'int2.pem').read_bytes()+(tmp/'int1.pem').read_bytes())
            ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(tmp/'leaf-chain.pem',tmp/'leaf.key')
            srv.socket=ctx.wrap_socket(srv.socket,server_side=True)
        threading.Thread(target=srv.serve_forever,daemon=True).start()
        stack.callback(srv.shutdown)
        return srv.server_address[1]
    plain,good,expired=serve(),serve(1),serve(0)
    with Guest(tmp,32,network=True,cpu='max') as vm:
        vm.prompt()
        includes(vm.cmd('dhclient ether0'),'10.0.2.15')
        expect(vm.cmd(f'httpget -o /tmp/ca http://10.0.2.2:{plain}/ca; echo $?'),'0\n')
        expect(vm.cmd(f'httpget -o /tmp/other-ca http://10.0.2.2:{plain}/other-ca; echo $?'),'0\n')
        expect(vm.cmd(f'httpget -o /tmp/ca-bundle http://10.0.2.2:{plain}/ca-bundle; echo $?'),'0\n')
        probe=[
            '#include <arpa/inet.h>', '#include <poll.h>', '#include <errno.h>',
            'int main(void){struct sockaddr_in a={0};int err=0;socklen_t n=sizeof(err);',
            'int f=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK,0);a.sin_family=AF_INET;a.sin_port=htons(443);',
            'inet_pton(AF_INET,"10.0.2.199",&a.sin_addr);',
            'if(connect(f,(struct sockaddr*)&a,sizeof(a))!=-1||errno!=EINPROGRESS)return 1;',
            'struct pollfd p={f,POLLOUT,0};if(poll(&p,1,-1)!=1||!(p.revents&POLLERR))return 2;',
            'if(getsockopt(f,SOL_SOCKET,SO_ERROR,&err,&n)||err!=ETIMEDOUT)return 3;',
            'return close(f);}'
        ]
        for i,line in enumerate(probe):
            expect(vm.cmd("echo '"+line+"' "+('>' if not i else '>>')+' /tmp/w.c'),'')
        expect(vm.cmd('kcc -I /usr/include -c /tmp/w.c -o /tmp/w.o && kcc --link /tmp/w.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/w; echo $?'),'0\n')
        expect(vm.cmd('/tmp/w; echo $?'),'0\n')
        command='httpsget -C /tmp/ca -a 10.0.2.2'
        url=f'https://xii.test:{good}/xii'
        actual=vm.cmd(f'{command} {url} > /tmp/body; echo $?; wc -c < /tmp/body')
        if actual.startswith('142\n'):

            print('HTTPS page fault; raw guest trace:',flush=True)
            print(vm.cmd(f'trace -r {command} {url}'),flush=True)
        expect(actual,'0\n20000\n')
        drop_syn(vm,tmp,good,expect,f'{command} {url} | wc -c','20000\n',2)
        multi='httpsget -C /tmp/other-ca -C /tmp/ca -a 10.0.2.2'
        expect(vm.cmd(f'{multi} https://xii.test:{good}/redirect-https | wc -c'),'20000\n')
        expect(vm.cmd(f'{multi} https://xii.test:{good}/tls-redirect-relative | wc -c'),'20000\n')
        expect(vm.cmd(f'{multi} https://xii.test:{good}/tls-chunked | wc -c'),'11\n')
        expect(vm.cmd(f'httpsget -C /tmp/ca-bundle -a 10.0.2.2 https://xii.test:{good}/xii | wc -c'),'20000\n')
        includes(vm.cmd(f'{multi} https://xii.test:{good}/downgrade; echo $?'),'invalid or insecure redirect','1\n')
        for name,port in [('wrong.test',good),('xii.test',expired)]:
            includes(vm.cmd(f'{command} https://{name}:{port}/xii; echo $?'),'httpsget:', '1\n')
        includes(vm.cmd(f'httpsget -a 10.0.2.2 https://xii.test:{good}/xii; echo $?'),'httpsget:', '1\n')
