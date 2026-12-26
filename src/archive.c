/* Original fixed-volume, two-bank RAM snapshot laboratory.
 * Each bank is header + 64 sectors (8 x 4096 bytes). The active bank
 * is never overwritten until the other bank has been fully committed.
 * This is a bounded test format, not a general-purpose filesystem. */
#include "archive.h"
#include "settings.h"
static ArchiveStatus status;
#ifdef SPARROW_SETTINGS_LAB
typedef struct {u8 head[512];u8 body[ARCHIVE_BODY_BYTES];} Bank;
static Bank active,scratch,check;
static unsigned selected;
static const char magic[]="SPRFIL01";
static void zero(u8*p,unsigned n){for(unsigned i=0;i<n;i++)p[i]=0;}
static void cp(u8*d,const u8*s,unsigned n){for(unsigned i=0;i<n;i++)d[i]=s[i];}
static int same(const u8*a,const u8*b,unsigned n){for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return 0;return 1;}
static int blank(const u8*p,unsigned n){for(unsigned i=0;i<n;i++)if(p[i])return 0;return 1;}
static u32 get(const u8*p){return (u32)p[0]|(u32)p[1]<<8|(u32)p[2]<<16|(u32)p[3]<<24;}
static void put(u8*p,u32 n){for(unsigned i=0;i<4;i++)p[i]=(u8)(n>>(8*i));}
static u32 crc(const u8*p,unsigned len){u32 n=~0u;for(unsigned i=0;i<len;i++){n^=p[i];for(unsigned j=0;j<8;j++)n=(n>>1)^(0xedb88320u&(0u-(n&1u)));}return ~n;}
static int alnum(u8 c){return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';}
static int filename(const u8*n){
    unsigned i=0,j=0;
    while(i<16&&n[i]&&n[i]!='.'){if(i>=8||!alnum(n[i]))return 0;i++;}
    if(!i||i==16)return 0;
    if(n[i]=='.'){i++;while(i<16&&n[i]){if(j++>=3||!alnum(n[i++]))return 0;}if(!j||i==16)return 0;}
    return i<16&&blank(n+i,16-i);
}
static u8*entry(Bank*b,unsigned i){return b->head+32+20*i;}
static const u8*centry(const Bank*b,unsigned i){return b->head+32+20*i;}
static int validate(const Bank*b,ArchiveStatus*out){
    if(!same(b->head,(const u8*)magic,8)||get(b->head+8)!=1||!get(b->head+12))return 0;
    unsigned count=get(b->head+16);
    if(count>RAM_FILE_LIMIT||get(b->head+508)!=crc(b->head,508)||get(b->head+20)!=crc(b->body,ARCHIVE_BODY_BYTES)||
       !blank(b->head+24,8)||!blank(b->head+32+20*RAM_FILE_LIMIT,508-32-20*RAM_FILE_LIMIT))return 0;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++){
        const u8*e=centry(b,i);const u8*d=b->body+i*RAM_FILE_BYTES;
        if(i>=count){if(!blank(e,20)||!blank(d,RAM_FILE_BYTES))return 0;continue;}
        unsigned len=get(e+16);
        if(!filename(e)||len>RAM_FILE_BYTES||!blank(d+len,RAM_FILE_BYTES-len))return 0;
        for(unsigned j=0;j<i;j++)if(same(e,centry(b,j),16))return 0;
    }
    *out=(ArchiveStatus){ARCHIVE_READY,count,get(b->head+12)};return 1;
}
static int read_bank(unsigned i,Bank*b){
    if(!sata_archive_read(i,0,b->head))return 0;
    for(unsigned j=1;j<ARCHIVE_SECTORS;j++)if(!sata_archive_read(i,j,b->body+(j-1)*512))return 0;
    return 1;
}
static int commit(unsigned i,const Bank*b){
    u8 erased[512];zero(erased,512);
    /* Inactive header cleared first; payload and checksum-bearing header
     * written last. Every bounded sector write is flushed by the lab driver. */
    if(!sata_archive_write(i,0,erased))return 0;
    for(unsigned j=1;j<ARCHIVE_SECTORS;j++)if(!sata_archive_write(i,j,b->body+(j-1)*512))return 0;
    return sata_archive_write(i,0,b->head);
}
#endif
void archive_init(void){
    status=(ArchiveStatus){ARCHIVE_OFF,0,0};
#ifdef SPARROW_SETTINGS_LAB
    selected=0;
    if(!sata_settings_open())return;
    if(!read_bank(0,&active)||!read_bank(1,&scratch)){status.state=ARCHIVE_INVALID;return;}
    ArchiveStatus a={0},b={0};int va=validate(&active,&a),vb=validate(&scratch,&b);
    if(!va&&!vb){status.state=blank(active.head,512)&&blank(scratch.head,512)?ARCHIVE_EMPTY:ARCHIVE_INVALID;return;}
    if(va&&vb&&a.sequence==b.sequence&&(!same(active.head,scratch.head,512)||!same(active.body,scratch.body,ARCHIVE_BODY_BYTES))){status.state=ARCHIVE_INVALID;return;}
    if(vb&&(!va||b.sequence>a.sequence)){cp(active.head,scratch.head,512);cp(active.body,scratch.body,ARCHIVE_BODY_BYTES);status=b;selected=1;}else status=a;
#endif
}
ArchiveStatus archive_status(void){return status;}
int archive_save(void){
#ifdef SPARROW_SETTINGS_LAB
    RamStatus rs=ram_status();
    if(status.state==ARCHIVE_OFF||status.state==ARCHIVE_INVALID||status.sequence==~0u||!rs.mounted||rs.state==RAM_PLANNED)return 0;
    FatFile files[FAT_LIST_LIMIT];unsigned count=ram_file_list(files);
    if(count>RAM_FILE_LIMIT)return 0;
    zero(scratch.head,512);zero(scratch.body,ARCHIVE_BODY_BYTES);
    cp(scratch.head,(const u8*)magic,8);put(scratch.head+8,1);put(scratch.head+12,status.sequence+1);put(scratch.head+16,count);
    for(unsigned i=0;i<count;i++){
        u8*e=entry(&scratch,i);usize n=0;unsigned j=0;
        if(files[i].directory||files[i].bytes>RAM_FILE_BYTES)return 0;
        for(;j<13&&files[i].name[j];j++)e[j]=(u8)files[i].name[j];
        if(j>=13||!filename(e)||!ram_file_read(files[i].name,scratch.body+i*RAM_FILE_BYTES,RAM_FILE_BYTES,&n)||n!=files[i].bytes)return 0;
        put(e+16,(u32)n);
    }
    put(scratch.head+20,crc(scratch.body,ARCHIVE_BODY_BYTES));put(scratch.head+508,crc(scratch.head,508));
    ArchiveStatus v={0};if(!validate(&scratch,&v))return 0;
    unsigned target=status.sequence?1-selected:0;
    if(!commit(target,&scratch)||!read_bank(target,&check)||!validate(&check,&v)||
       !same(check.head,scratch.head,512)||!same(check.body,scratch.body,ARCHIVE_BODY_BYTES)){status.state=ARCHIVE_INVALID;return 0;}
    cp(active.head,scratch.head,512);cp(active.body,scratch.body,ARCHIVE_BODY_BYTES);selected=target;status=v;status.state=ARCHIVE_SAVED;return 1;
#else
    return 0;
#endif
}
int archive_restore(void){
#ifdef SPARROW_SETTINGS_LAB
    ArchiveStatus v;FatFile files[FAT_LIST_LIMIT];RamStatus rs=ram_status();
    if(status.state==ARCHIVE_OFF||status.state==ARCHIVE_EMPTY||status.state==ARCHIVE_INVALID||rs.state==RAM_PLANNED||
       !validate(&active,&v)||(rs.mounted&&ram_file_list(files)!=0))return 0;
    /* Empty or absent volatile volume only. Existing files are never replaced. */
    if(!rs.mounted&&(!ram_plan()||!ram_confirm()))return 0;
    for(unsigned i=0;i<v.count;i++){
        const u8*e=centry(&active,i);
        if(!ram_file_write((const char*)e,active.body+i*RAM_FILE_BYTES,get(e+16),0)){
            /* Only newly restored files can exist here. Return to empty on failure. */
            if(ram_plan())ram_confirm();
            return 0;
        }
    }
    status.state=ARCHIVE_RESTORED;return 1;
#else
    return 0;
#endif
}
