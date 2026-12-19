"""Native compiler integration checks, executed in a Kinix guest."""

def compiler(g, expect, includes):
    includes(g.cmd('kcc --version'), 'kcc 0.6-experimental')
    lines = [
        'int fact(int n){if(n<=1)return 1;return n*fact(n-1);}',
        'int sub(int a,int b){return a-b;}',
        'int main(void){int i=0,sum=0;puts("hello from kcc");',
        'while(i<5){putchar(65+i);sum=sum+i;i=i+1;}putchar(10);',
        'if(sum==10&&fact(5)==120&&sub(20,7)==13&&-17/5==-3&&',
        '-17%5==-2&&!(0&&putchar(88))&&(1||putchar(89)))return 42;',
        'else return 99;}',
    ]
    for i, line in enumerate(lines):
        expect(g.cmd("echo '" + line + "' " + ('>>' if i else '>') + '/tmp/kcc-demo.c'), '')
    expect(g.cmd('kcc /tmp/kcc-demo.c -o /tmp/kcc-demo; echo $?'), '0\n')
    expect(g.cmd('/tmp/kcc-demo; echo $?'), 'hello from kcc\nABCDE\n42\n')
    expect(g.cmd('kcc /tmp/kcc-demo.c -o /tmp/kcc-demo; echo $?'), 'kcc: line 8: output already exists\n1\n')
    expect(g.cmd('/tmp/kcc-demo; echo $?'), 'hello from kcc\nABCDE\n42\n')
    expect(g.cmd("echo 'int main(void){return missing;}' >/tmp/kcc-bad.c"), '')
    includes(g.cmd('kcc /tmp/kcc-bad.c -o /tmp/kcc-bad; echo $?'), 'kcc: line 1:', '1\n')
    expect(g.cmd('test -e /tmp/kcc-bad; echo $?'), '1\n')
    source = [
        "int main(void){int a[64],i,s=0;",
        "for(i=0;i<64;i=i+1){a[i]=i&0xf;}",
        "for(i=0;i<64;i=i+1){if(i==2)continue;if(i==5)break;s=s+a[i];}",
        "if(s==8&&(a[63]^0xf)==0&&('A'|1)==65&&~0==-1)return 43;return 99;}",
    ]
    for i,line in enumerate(source):

        expect(g.cmd('echo "'+line+'" '+('>>' if i else '>')+'/tmp/kcc-array.c'),'')
    expect(g.cmd('kcc /tmp/kcc-array.c -o /tmp/kcc-array; echo $?'),'0\n')
    expect(g.cmd('/tmp/kcc-array; echo $?'),'43\n')
    expect(g.cmd('rm /tmp/kcc-array.c /tmp/kcc-array'),'')
    expect(g.cmd('rm /tmp/kcc-demo.c /tmp/kcc-demo /tmp/kcc-bad.c'), '')
