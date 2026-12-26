/* Original bounded source-to-SPX compiler. No external assembler/compiler,
 * dynamic allocation or arbitrary instruction injection. */
#include "compiler.h"
#include "paging.h"
#define VARS 16u
#define DEPTH 32u
typedef struct {char name[16];u32 value;} Variable;
typedef struct {const u8*s;usize n,p;u8*out;usize cap,used;unsigned count,depth,failed;
    Variable v[VARS];} Compiler;
static int letter(u8 c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
static int digit(u8 c){return c>='0'&&c<='9';}
static int word(u8 c){return letter(c)||digit(c);}
static int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static void skip(Compiler*c){
    while(c->p<c->n){
        u8 x=c->s[c->p];
        if(x==' '||x=='\n'||x=='\r'||x=='\t'){c->p++;continue;}
        if(x=='/'&&c->p+1<c->n&&c->s[c->p+1]=='/'){
            c->p+=2;while(c->p<c->n&&c->s[c->p]!='\n')c->p++;continue;
        }
        break;
    }
}
static int fail(Compiler*c){c->failed=1;return 0;}
static int take(Compiler*c,u8 x){skip(c);if(c->p>=c->n||c->s[c->p]!=x)return 0;c->p++;return 1;}
static int require(Compiler*c,u8 x){return take(c,x)||fail(c);}
static int id(Compiler*c,char out[16]){
    skip(c);if(c->p>=c->n||!letter(c->s[c->p]))return fail(c);
    unsigned i=0;
    while(c->p<c->n&&word(c->s[c->p])){if(i==15)return fail(c);out[i++]=(char)c->s[c->p++];}
    out[i]=0;return 1;
}
static int reserved(const char*s){return eq(s,"int")||eq(s,"main")||eq(s,"return")||eq(s,"if")||eq(s,"else")||eq(s,"for")||eq(s,"while")||eq(s,"void");}
static unsigned find(Compiler*c,const char*s){for(unsigned i=0;i<c->count;i++)if(eq(c->v[i].name,s))return i;return VARS;}
static int emit(Compiler*c,u8 x){
    if(c->failed||c->used>=c->cap)return fail(c);
    c->out[c->used++]=x;return 1;
}
static int n32(Compiler*c,u32 x){for(unsigned j=0;j<4;j++)if(!emit(c,(u8)(x>>(8*j))))return 0;return 1;}
static int number(Compiler*c,u32*out){
    skip(c);if(c->p>=c->n||!digit(c->s[c->p]))return fail(c);
    u32 value=0;
    while(c->p<c->n&&digit(c->s[c->p])){
        unsigned d=c->s[c->p++]-'0';
        if(value>(0xffffffffu-d)/10u)return fail(c);
        value=value*10u+d;
    }
    *out=value;return emit(c,0xb8)&&n32(c,value); /* mov eax, imm32 */
}
static int expression(Compiler*c,u32*out);
static int unary(Compiler*c,u32*out){
    if(c->depth>=DEPTH)return fail(c);
    c->depth++;int ok=0;
    if(take(c,'+'))ok=unary(c,out);
    else if(take(c,'-')){ok=unary(c,out);if(ok){*out=0u-*out;ok=emit(c,0xf7)&&emit(c,0xd8);}} /* neg eax */
    else if(take(c,'('))ok=expression(c,out)&&require(c,')');
    else{
        skip(c);
        if(c->p<c->n&&digit(c->s[c->p]))ok=number(c,out);
        else{char name[16];if(id(c,name)){
            unsigned i=find(c,name);if(i==VARS)fail(c);
            else{*out=c->v[i].value;ok=emit(c,0x8b)&&emit(c,0x43)&&emit(c,(u8)(i*4));} /* mov eax,[rbx+disp8] */
        }}
    }
    c->depth--;return ok;
}
static int combine(Compiler*c,u8 op,u32*a,u32 b){
    /* right in EAX, left on the guarded user stack. Move right to ECX,
     * restore left into RAX, apply one fixed opcode. */
    if(!emit(c,0x89)||!emit(c,0xc1)||!emit(c,0x58))return 0;
    if(op=='+'){*a+=b;return emit(c,0x01)&&emit(c,0xc8);}
    if(op=='-'){*a-=b;return emit(c,0x29)&&emit(c,0xc8);}
    *a*=b;return emit(c,0x0f)&&emit(c,0xaf)&&emit(c,0xc1);
}
static int term(Compiler*c,u32*out){
    if(!unary(c,out))return 0;
    while(take(c,'*')){u32 b;if(!emit(c,0x50)||!unary(c,&b)||!combine(c,'*',out,b))return 0;}
    return 1;
}
static int expression(Compiler*c,u32*out){
    if(!term(c,out))return 0;
    for(;;){
        u8 op;if(take(c,'+'))op='+';else if(take(c,'-'))op='-';else break;
        u32 b;if(!emit(c,0x50)||!term(c,&b)||!combine(c,op,out,b))return 0;
    }
    return 1;
}
static void put16(u8*p,u16 x){p[0]=(u8)x;p[1]=(u8)(x>>8);}
static void put32(u8*p,u32 x){put16(p,(u16)x);put16(p+2,(u16)(x>>16));}
static u32 crc(const u8*p,usize n){u32 x=~0u;for(usize i=0;i<n;i++){x^=p[i];for(unsigned j=0;j<8;j++)x=(x>>1)^(0xedb88320u&(0u-(x&1)));}return ~x;}
int compiler_build(const u8*source,usize length,u8*out,usize capacity,CompileResult*r){
    if(!r)return 0;
    *r=(CompileResult){0};
    if(!source||!out||!length||length>COMPILER_SOURCE_MAX||capacity<=APP_HEADER||capacity>COMPILER_FILE_MAX)return 0;
    Compiler c={.s=source,.n=length,.out=out,.cap=capacity,.used=APP_HEADER};
    char t[16];u32 result=0;
    if(!id(&c,t)||!eq(t,"int")||!id(&c,t)||!eq(t,"main")||!require(&c,'(')||!require(&c,')')||!require(&c,'{'))goto bad;
    if(!emit(&c,0x48)||!emit(&c,0xbb))goto bad; /* movabs rbx, USER_DATA */
    for(unsigned j=0;j<8;j++)if(!emit(&c,(u8)(USER_DATA>>(8*j))))goto bad;
    for(;;){
        if(!id(&c,t))goto bad;
        if(eq(t,"return")){if(!expression(&c,&result)||!require(&c,';')||!require(&c,'}'))goto bad;break;}
        int decl=eq(t,"int");unsigned i;
        if(decl){
            if(c.count==VARS||!id(&c,t)||reserved(t)||find(&c,t)!=VARS)goto bad;
            i=c.count; /* do not expose uninitialized variable to its own initializer */
        }else{if(reserved(t))goto bad;i=find(&c,t);if(i==VARS)goto bad;}
        u32 value;
        if(!require(&c,'=')||!expression(&c,&value)||!require(&c,';'))goto bad;
        if(decl){unsigned j=0;while(t[j]){c.v[i].name[j]=t[j];j++;}c.v[i].name[j]=0;c.count++;}
        c.v[i].value=value;
        if(!emit(&c,0x89)||!emit(&c,0x43)||!emit(&c,(u8)(i*4)))goto bad; /* mov [rbx+disp8], eax */
    }
    skip(&c);if(c.failed||c.p!=c.n)goto bad;
    /* EXIT with actual computed result (zero-extended EDI), followed by UD2.
     * RIP after INT81 must be inside the code section. */
    if(!emit(&c,0x89)||!emit(&c,0xc7)||!emit(&c,0xb8)||!n32(&c,2)||
       !emit(&c,0xcd)||!emit(&c,0x81)||!emit(&c,0x0f)||!emit(&c,0x0b))goto bad;
    for(unsigned i=0;i<APP_HEADER;i++)out[i]=0;
    out[0]='S';out[1]='P';out[2]='X';out[3]='1';put16(out+4,1);put16(out+6,0x8664);
    put32(out+8,APP_HEADER);put32(out+12,(u32)(c.used-APP_HEADER));put32(out+20,4*VARS);
    put32(out+28,crc(out+APP_HEADER,c.used-APP_HEADER));
    *r=(CompileResult){c.used,0,result,c.count};return 1;
bad:
    r->error=c.p;return 0;
}
