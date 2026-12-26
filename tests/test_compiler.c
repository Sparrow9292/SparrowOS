#include "../src/compiler.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static u8 b[COMPILER_FILE_MAX],copy[COMPILER_FILE_MAX];
static u8 large_source[COMPILER_SOURCE_MAX+1];
static CompileResult r;
static void good(const char*s,u32 want){
    AppImage p;
    assert(compiler_build((const u8*)s,strlen(s),b,sizeof(b),&r));
    assert(r.length<=4096&&r.expected==want&&app_parse(b,r.length,&p)&&p.data_mem==64&&!p.data_len&&!p.entry);
    assert(p.code[0]==0x48&&p.code[1]==0xbb&&p.code[p.code_len-2]==0x0f&&p.code[p.code_len-1]==0x0b);
    CompileResult s2;assert(compiler_build((const u8*)s,strlen(s),copy,sizeof(copy),&s2)&&s2.length==r.length&&!memcmp(b,copy,r.length));
}
static void bad(const char*s){assert(!compiler_build((const u8*)s,strlen(s),b,sizeof(b),&r)&&!r.length);}
int main(void){
    good("int main(){return 12+30;}",42);
    good("int main(){int a=12;int b=30;return a+b;}",42);
    good("int main(){int x=2; x=x*3; return x+4*5;}",26);
    good("int main(){return (2+3)*4-8;}",12);
    good("int main(){return -1;}",0xffffffffu);
    good("int main(){return 4294967295+2;}",1);
    good("int main(){//hello\nint A=3;int a=4;return A*a;}",12);
    good("int main(){return +(-(-5));}",5);
    bad("");bad("int main(){return 1/0;}");bad("int main(){return 4294967296;}");bad("int main(){return x;}");
    bad("int main(){int x=x;return 0;}");bad("int main(){int x=1;int x=2;return x;}");
    bad("int main(){int return=1;return 0;}");bad("int main(){x=2;return x;}");bad("int main(){return 1;}junk");
    bad("int main(){return 1}");bad("int main(){return 1;");bad("int main(){return 1+;}");
    bad("int main(){return ((((((((((((((((((((((((((((((((((1))))))))))))))))))))))))))))))))));}");
    bad("int main(){int abcdefghijklmnop=1;return 0;}");
    assert(!compiler_build((const u8*)"int main(){return 1;}",21,b,33,&r)&&!r.length);
    /* Every strict prefix of valid source lacks a complete body. */
    const char*src="int main(){int a=12;int b=30;return a+b;}";
    for(usize i=0;i<strlen(src);i++)assert(!compiler_build((const u8*)src,i,b,sizeof(b),&r)&&!r.length);
    const char *prefix="int main(){return 42;}\n//";
    usize plen=strlen(prefix);
    memcpy(large_source,prefix,plen);
    memset(large_source+plen,'x',COMPILER_SOURCE_MAX-plen);
    assert(compiler_build(large_source,COMPILER_SOURCE_MAX,b,sizeof(b),&r));
    assert(r.expected==42&&r.length<=COMPILER_FILE_MAX);
    large_source[COMPILER_SOURCE_MAX]='x';
    assert(!compiler_build(large_source,COMPILER_SOURCE_MAX+1,b,sizeof(b),&r)&&!r.length);
    puts("PASS: native SPX deterministic encoding/CRC, variable assignment, precedence, u32 wrap, comments, 32768-byte source bound, truncation, invalid syntax, depth, range, capacity and uninitialized references");
}
