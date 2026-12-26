/* Original bounded native text document buffer. ASCII + LF only; no
 * conversion of unsupported binary files. All saves target RAM FAT32. */
#include "editor.h"
static u8 buf[RAM_FILE_BYTES],base[RAM_FILE_BYTES],scratch[RAM_FILE_BYTES];
static char name[13];
static unsigned opened,dirty,len,pos,old_len,existing,generation;
static void copy(u8*d,const u8*s,unsigned n){for(unsigned i=0;i<n;i++)d[i]=s[i];}
static void zero(u8*d,unsigned n){for(unsigned i=0;i<n;i++)d[i]=0;}
static int same(const u8*a,const u8*b,unsigned n){for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return 0;return 1;}
static int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static char upper(char c){return c>='a'&&c<='z'?c-32:c;}
static int good(char c){return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';}
static int canon(const char*n,char out[13]){
    if(!n)return 0;
    unsigned i=0,j=0;
    while(n[i]&&n[i]!='.'){char c=upper(n[i]);if(i==8||!good(c))return 0;out[i]=c;i++;}
    if(!i)return 0;
    if(n[i]){out[i++]='.';while(n[i]){char c=upper(n[i]);if(j==3||!good(c))return 0;out[i++]=c;j++;}if(!j)return 0;}
    out[i]=0;return 1;
}
static int plain(u8 ch){return ch=='\n'||(ch>=32&&ch<=126);}
static unsigned start(unsigned p){while(p&&buf[p-1]!='\n')p--;return p;}
static unsigned end(unsigned p){while(p<len&&buf[p]!='\n')p++;return p;}
static int target_exists(const char*n){
    FatFile list[FAT_LIST_LIMIT];unsigned count=ram_file_list(list);
    for(unsigned i=0;i<count;i++)if(eq(n,list[i].name))return 1;
    return 0;
}
static void mark(void){dirty=!existing||len!=old_len||!same(buf,base,len);}
EditorStatus editor_status(void){
    EditorStatus s={.open=opened,.dirty=dirty,.length=len,.cursor=pos,.generation=generation,.data=buf};
    for(unsigned i=0;i<pos;i++){if(buf[i]=='\n'){s.line++;s.column=0;}else s.column++;}
    for(unsigned i=0;i<13;i++)s.name[i]=name[i];
    return s;
}
int editor_open(const char*n,int create){
    RamStatus r=ram_status();char normalized[13]={0};usize size=0;
    if(!r.mounted||r.state==RAM_PLANNED||(opened&&dirty)||!canon(n,normalized)||(create!=0&&create!=1))return 0;
    if(create){if(target_exists(normalized))return 0;}
    else{
        if(!ram_file_read(normalized,scratch,sizeof(scratch),&size))return 0;
        for(unsigned i=0;i<size;i++)if(!plain(scratch[i]))return 0;
    }
    zero(buf,sizeof(buf));zero(base,sizeof(base));
    if(!create){copy(buf,scratch,(unsigned)size);copy(base,scratch,(unsigned)size);}
    for(unsigned i=0;i<13;i++)name[i]=normalized[i];
    opened=1;existing=!create;generation=r.generation;len=old_len=(unsigned)size;pos=0;dirty=create;return 1;
}
int editor_insert(u8 ch){
    if(!opened||!plain(ch)||len==RAM_FILE_BYTES)return 0;
    for(unsigned i=len;i>pos;i--)buf[i]=buf[i-1];
    buf[pos++]=ch;len++;mark();return 1;
}
int editor_tab(void){
    if(!opened||RAM_FILE_BYTES-len<4)return 0;
    for(unsigned i=0;i<4;i++)(void)editor_insert(' ');
    return 1;
}
int editor_key(unsigned key){
    if(!opened)return 0;
    unsigned a,b,col;
    switch(key){
        case EDIT_LEFT:if(pos)pos--;return 1;
        case EDIT_RIGHT:if(pos<len)pos++;return 1;
        case EDIT_HOME:pos=start(pos);return 1;
        case EDIT_END:pos=end(pos);return 1;
        case EDIT_UP:a=start(pos);if(a){col=pos-a;b=start(a-1);pos=b+col;if(pos>a-1)pos=a-1;}return 1;
        case EDIT_DOWN:a=start(pos);b=end(pos);if(b<len){col=pos-a;a=b+1;b=end(a);pos=a+col;if(pos>b)pos=b;}return 1;
        case EDIT_BACKSPACE:if(!pos)return 0;pos--;break;
        case EDIT_DELETE:if(pos==len)return 0;break;
        default:return 0;
    }
    for(unsigned i=pos;i+1<len;i++)buf[i]=buf[i+1];
    buf[--len]=0;mark();return 1;
}
int editor_save(void){
    RamStatus r=ram_status();usize size=0;
    if(!opened||!r.mounted||r.state==RAM_PLANNED||r.generation!=generation)return 0;
    if(existing){
        if(!ram_file_read(name,scratch,sizeof(scratch),&size)||size!=old_len||!same(scratch,base,old_len))return 0;
        if(!dirty)return 1;
    }else if(target_exists(name))return 0;
    if(!ram_file_write(name,buf,len,existing))return 0;
    zero(base,sizeof(base));copy(base,buf,len);old_len=len;existing=1;dirty=0;return 1;
}
int editor_close(int discard){
    if(!opened||(!discard&&dirty))return 0;
    zero(buf,sizeof(buf));zero(base,sizeof(base));zero(scratch,sizeof(scratch));
    for(unsigned i=0;i<13;i++)name[i]=0;
    opened=dirty=len=pos=old_len=existing=generation=0;return 1;
}
