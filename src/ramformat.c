/* Original FAT32 formatter; isolated sparse RAM storage, no hardware writes.
 * A fresh, fixed geometry uses zero-filled unallocated sectors. */
#include "ramformat.h"
#define START 2048u
#define PART 131072u
#define END (START+PART-1)
#define RESERVED 32u
#define FATSZ 1024u
#define DATA (START+RESERVED+2*FATSZ)
#define CLUSTERS (PART-RESERVED-2*FATSZ)
#define SLOTS (32u+RAM_FILE_LIMIT*FILE_SECTORS)
#define FILE_SECTORS (RAM_FILE_BYTES/512u)
#define FAT_USED ((3u+RAM_FILE_LIMIT*FILE_SECTORS+127u)/128u)
typedef struct {u32 lba;u8 data[512];} Sector;
static Sector slots[SLOTS],rollback[SLOTS];
static RamTree current,candidate;
static FatPathEntry path_list[FAT_LIST_LIMIT];
static unsigned used,generation,sample,planned,registered,state;
static unsigned index=DISK_MAX;
static FatVolume volume;
static const u8 esp[16]={0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b};
static const u8 disk_guid[16]={0x01,0x13,0x52,0x53,0x72,0x52,0x57,0x4f,0x8d,0x00,0,0,0,0,0,0x13};
static const u8 part_guid[16]={0x02,0x13,0x52,0x53,0x72,0x52,0x57,0x4f,0x8d,0x00,0,0,0,0,0,0x13};
static const char label[]="SPARROW RAM";
static const char model[]="SPARROW RAM TEST";
static const char fixture[]="SPARROW RAM TEST FILE - VOLATILE ONLY";
static void zero(u8*b,unsigned n){for(unsigned i=0;i<n;i++)b[i]=0;}
static void cp(u8*d,const u8*s,unsigned n){for(unsigned i=0;i<n;i++)d[i]=s[i];}
static int same(const u8*a,const u8*b,unsigned n){for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return 0;return 1;}
static void w16(u8*b,u16 x){b[0]=(u8)x;b[1]=(u8)(x>>8);}
static void w32(u8*b,u32 x){w16(b,(u16)x);w16(b+2,(u16)(x>>16));}
static void w64(u8*b,u64 x){w32(b,(u32)x);w32(b+4,(u32)(x>>32));}
static u32 crc(u32 c,const u8*b,unsigned n){for(unsigned i=0;i<n;i++){c^=b[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}return c;}
/* No block write callback: these functions can only access the static RAM array. */
static int ram_read(unsigned unit,u64 lba,u8 out[512]){
    if(unit||lba>=RAM_SECTORS||!out)return 0;
    for(unsigned i=0;i<used;i++)if(slots[i].lba==lba){cp(out,slots[i].data,512);return 1;}
    zero(out,512);return 1;
}
static int save(u32 lba,const u8*b){
    if(lba>=RAM_SECTORS||!b)return 0;
    for(unsigned i=0;i<used;i++)if(slots[i].lba==lba){cp(slots[i].data,b,512);return 1;}
    if(used==SLOTS)return 0;
    slots[used].lba=lba;cp(slots[used++].data,b,512);return 1;
}
static int identity(void){
    if(!registered||index>=disk_count())return 0;
    DiskInfo d=disk_info(index);
    return d.ready&&d.transport==DISK_RAM&&d.sectors==RAM_SECTORS&&same((const u8*)d.model,(const u8*)model,sizeof(model));
}
static int enroll(void){
    if(registered)return identity();
    DiskInfo d={.sectors=RAM_SECTORS,.ready=1,.transport=DISK_RAM,.model="SPARROW RAM TEST"};
    unsigned pos=disk_count();
    if(!disk_register(&d,0,ram_read))return 0;
    index=pos;registered=1;return identity();
}
static void header(u8*b,u32 here,u32 other,u32 table,u32 table_crc){
    zero(b,512);cp(b,(const u8*)"EFI PART",8);w32(b+8,0x10000);w32(b+12,92);
    w64(b+24,here);w64(b+32,other);w64(b+40,34);w64(b+48,RAM_SECTORS-34);
    cp(b+56,disk_guid,16);w64(b+72,table);w32(b+80,128);w32(b+84,128);w32(b+88,table_crc);
    w32(b+16,~crc(~0u,b,92));
}
static int fsinfo(unsigned with_sample){
    u8 b[512];zero(b,512);w32(b,0x41615252);w32(b+484,0x61417272);
    w32(b+488,CLUSTERS-1-with_sample);w32(b+492,0xffffffffu);w32(b+508,0xaa550000);
    return save(START+1,b)&&save(START+7,b);
}
static int build(void){
    /* Clear the entire physical RAM object; sparse absent sectors read as zero. */
    for(unsigned i=0;i<SLOTS;i++){slots[i].lba=0;zero(slots[i].data,512);}used=0;
    u8 b[512];zero(b,512);b[447]=0;b[448]=2;b[450]=0xee;b[451]=b[452]=b[453]=0xff;
    w32(b+454,1);w32(b+458,RAM_SECTORS-1);b[510]=0x55;b[511]=0xaa;
    if(!save(0,b))return 0;
    zero(b,512);cp(b,esp,16);cp(b+16,part_guid,16);w64(b+32,START);w64(b+40,END);
    for(unsigned i=0;i<11;i++)w16(b+56+2*i,(u16)label[i]);
    u32 entries_crc=crc(~0u,b,512);
    if(!save(2,b)||!save(RAM_SECTORS-33,b))return 0;
    zero(b,512);for(unsigned i=1;i<32;i++)entries_crc=crc(entries_crc,b,512);entries_crc=~entries_crc;
    header(b,1,RAM_SECTORS-1,2,entries_crc);if(!save(1,b))return 0;
    header(b,RAM_SECTORS-1,1,RAM_SECTORS-33,entries_crc);if(!save(RAM_SECTORS-1,b))return 0;
    zero(b,512);b[0]=0xeb;b[1]=0x58;b[2]=0x90;cp(b+3,(const u8*)"SPARROW ",8);
    w16(b+11,512);b[13]=1;w16(b+14,RESERVED);b[16]=2;b[21]=0xf8;
    w16(b+24,63);w16(b+26,255);w32(b+28,START);w32(b+32,PART);
    w32(b+36,FATSZ);w32(b+44,2);w16(b+48,1);w16(b+50,6);
    b[64]=0x80;b[66]=0x29;w32(b+67,0x53505713u);cp(b+71,(const u8*)label,11);
    cp(b+82,(const u8*)"FAT32   ",8);b[510]=0x55;b[511]=0xaa;
    if(!save(START,b)||!save(START+6,b)||!fsinfo(0))return 0;
    zero(b,512);w32(b,0x0ffffff8u);w32(b+4,0x0fffffffu);w32(b+8,0x0fffffffu);
    return save(START+RESERVED,b)&&save(START+RESERVED+FATSZ,b);
}
static int verify_empty(void){
    u8 b[512],other[512];FatFile files[FAT_LIST_LIMIT];
    if(!fat_mount(index,&volume)||volume.start!=START||volume.end!=END||volume.data!=DATA||
       volume.fatsz!=FATSZ||volume.clusters!=CLUSTERS||volume.root!=2||fat_list(&volume,files)!=0)return 0;
    /* Check both boot/FSInfo copies, first FAT sector, and wiped fixture/root. */
    if(!disk_read(index,START,b)||!disk_read(index,START+6,other)||!same(b,other,512)||
       !disk_read(index,START+1,b)||!disk_read(index,START+7,other)||!same(b,other,512)||
       !disk_read(index,START+RESERVED,b)||!disk_read(index,START+RESERVED+FATSZ,other)||!same(b,other,512)||
       !disk_read(index,DATA,b)||!disk_read(index,DATA+1,other))return 0;
    for(unsigned i=0;i<512;i++)if(b[i]||other[i])return 0;
    return 1;
}
RamStatus ram_status(void){return (RamStatus){state,generation,sample,index,volume.mounted};}
int ram_plan(void){if(!enroll())return 0;planned=1;state=RAM_PLANNED;return 1;}
int ram_cancel(void){if(!planned)return 0;planned=0;state=RAM_CANCELLED;return 1;}
int ram_confirm(void){
    if(!planned||!identity())return 0;
    planned=0;sample=0;volume=(FatVolume){0};
    if(!build()||!verify_empty()){state=RAM_FAILED;volume=(FatVolume){0};return 0;}
    zero((u8*)&current,sizeof(current));zero((u8*)&candidate,sizeof(candidate));
    generation++;state=RAM_FORMATTED;return 1;
}

static int valid_char(char c){return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';}
static char upper(char c){return c>='a'&&c<='z'?c-32:c;}
/* Strict 8.3 ASCII, no paths or control characters. */
static int name83(const char*name,u8 out[11]){
    if(!name)return 0;
    for(unsigned i=0;i<11;i++)out[i]=' ';
    unsigned i=0,j=0;
    for(;name[i]&&name[i]!='.';i++){char c=upper(name[i]);if(i==8||!valid_char(c))return 0;out[i]=c;}
    if(!i)return 0;
    if(name[i]){i++;for(;name[i];i++){char c=upper(name[i]);if(j==3||!valid_char(c))return 0;out[8+j++]=c;}if(!j)return 0;}
    return 1;
}

static int active(void){return identity()&&volume.mounted&&!planned&&state!=RAM_FAILED;}
static int blank(const u8*b,unsigned n){for(unsigned i=0;i<n;i++)if(b[i])return 0;return 1;}
static int eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
/* Accept bare root short names for existing apps or absolute paths only. */
int ram_path_canon(const char*path,char out[RAM_PATH_CAP]){
    if(!path||!out||!*path)return 0;
    int absolute=*path=='/';const char*p=path+(absolute?1:0);unsigned k=0,depth=0;
    out[k++]='/';if(!*p){out[k]=0;return absolute;}
    while(*p){
        char component[13];unsigned n=0;
        while(*p&&*p!='/'){if(n==12)return 0;component[n++]=upper(*p++);}
        component[n]=0;u8 key[11];
        if(!n||!name83(component,key)||++depth>RAM_FILE_LIMIT||k+n>=RAM_PATH_CAP)return 0;
        for(unsigned j=0;j<n;j++)out[k++]=component[j];
        if(*p){if(!absolute||!p[1]||k+1>=RAM_PATH_CAP)return 0;out[k++]='/';p++;}
    }
    out[k]=0;return 1;
}
static unsigned base(unsigned slot){return 3+slot*FILE_SECTORS;}
static unsigned find_child(const RamTree*t,unsigned parent,const char*name){
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++)if(t->node[i].kind&&t->node[i].parent==parent&&eq(t->node[i].name,name))return i;
    return RAM_FILE_LIMIT;
}
/* Resolve all parent components without ever accepting dot traversal. */
static int target(const RamTree*t,const char*path,unsigned*parent,unsigned*slot,char leaf[13]){
    char full[RAM_PATH_CAP];
    if(!ram_path_canon(path,full)||!full[1])return 0;
    const char*p=full+1;*parent=0;
    for(;;){
        unsigned n=0;while(*p&&*p!='/')leaf[n++]=*p++;leaf[n]=0;
        *slot=find_child(t,*parent,leaf);
        if(!*p)return 1;
        if(*slot==RAM_FILE_LIMIT||t->node[*slot].kind!=RAM_NODE_DIR)return 0;
        *parent=*slot+1;p++;
    }
}
int ram_tree_validate(const RamTree*t){
    if(!t)return 0;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++){
        const RamNode*n=&t->node[i];const u8*d=t->data[i];
        if(!n->kind){if(!blank((const u8*)n,sizeof(*n))||!blank(d,RAM_FILE_BYTES))return 0;continue;}
        unsigned len=0;while(len<13&&n->name[len])len++;
        u8 key[11];
        if(!len||len==13||!blank((const u8*)n->name+len,13-len)||!name83(n->name,key)||
           n->reserved||n->kind>RAM_NODE_DIR||n->bytes>RAM_FILE_BYTES||(n->kind==RAM_NODE_DIR&&n->bytes)||
           !blank(d+n->bytes,RAM_FILE_BYTES-n->bytes)||n->parent>RAM_FILE_LIMIT)return 0;
        for(unsigned j=0;j<len;j++)if(upper(n->name[j])!=n->name[j])return 0;
        for(unsigned j=0;j<i;j++)if(t->node[j].kind&&t->node[j].parent==n->parent&&eq(t->node[j].name,n->name))return 0;
        unsigned p=n->parent,steps=0;
        while(p){
            if(p>RAM_FILE_LIMIT||p==i+1||++steps>=RAM_FILE_LIMIT||t->node[p-1].kind!=RAM_NODE_DIR)return 0;
            p=t->node[p-1].parent;
        }
    }
    return 1;
}
static void dirent(u8*e,const u8*name,u8 attr,u32 cluster,u32 bytes){
    zero(e,32);cp(e,name,11);e[11]=attr;w16(e+20,(u16)(cluster>>16));w16(e+26,(u16)cluster);w32(e+28,bytes);
}
static unsigned sectors(const RamNode*n){return n->kind==RAM_NODE_DIR?1:(n->bytes+511)/512;}
static void render_dir(const RamTree*t,unsigned parent,u8 b[512]){
    zero(b,512);unsigned k=0;
    if(parent){
        const RamNode*n=t->node+parent-1;
        dirent(b,(const u8*)".          ",16,base(parent-1),0);
        dirent(b+32,(const u8*)"..         ",16,n->parent?base(n->parent-1):0,0);k=2;
    }
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++){
        const RamNode*n=t->node+i;
        if(n->kind&&n->parent==parent){
            u8 key[11];(void)name83(n->name,key);
            dirent(b+k++*32,key,n->kind==RAM_NODE_DIR?16:32,sectors(n)?base(i):0,n->bytes);
        }
    }
}
static unsigned fat_render(const RamTree*t,u8 *fat){
    zero(fat,512*FAT_USED);w32(fat,0x0ffffff8u);w32(fat+4,0x0fffffffu);w32(fat+8,0x0fffffffu);
    unsigned total=0;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++){
        unsigned n=sectors(t->node+i);total+=n;
        for(unsigned j=0;j<n;j++)w32(fat+4*(base(i)+j),j+1<n?base(i)+j+1:0x0fffffffu);
    }
    return total;
}
static void render_sector(const RamTree*t,unsigned slot,unsigned sector,u8 b[512]){
    zero(b,512);const RamNode*n=t->node+slot;
    if(n->kind==RAM_NODE_DIR&&sector==0)render_dir(t,slot+1,b);
    else if(n->kind==RAM_NODE_FILE)cp(b,t->data[slot]+sector*512,512);
}
static int verify_sector(u32 lba,const u8*b){u8 got[512];return disk_read(index,lba,got)&&same(b,got,512);}
static int verify_tree(const RamTree*t){
    if(!active()||!ram_tree_validate(t))return 0;
    u8 b[512*FAT_USED],expected[512];unsigned allocated=fat_render(t,b);
    for(unsigned k=0;k<FAT_USED;k++)
        if(!verify_sector(START+RESERVED+k,b+512*k)||!verify_sector(START+RESERVED+FATSZ+k,b+512*k))return 0;
    zero(expected,512);w32(expected,0x41615252);w32(expected+484,0x61417272);
    w32(expected+488,CLUSTERS-1-allocated);w32(expected+492,0xffffffffu);w32(expected+508,0xaa550000);
    if(!verify_sector(START+1,expected)||!verify_sector(START+7,expected))return 0;
    render_dir(t,0,b);if(!verify_sector(DATA,b))return 0;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++)for(unsigned j=0;j<FILE_SECTORS;j++){
        render_sector(t,i,j,b);if(!verify_sector(DATA+base(i)+j-2,b))return 0;
    }
    return 1;
}
static void backup(void){for(unsigned i=0;i<SLOTS;i++){rollback[i].lba=slots[i].lba;cp(rollback[i].data,slots[i].data,512);}}
static void restore(unsigned old_used){for(unsigned i=0;i<SLOTS;i++){slots[i].lba=rollback[i].lba;cp(slots[i].data,rollback[i].data,512);}used=old_used;}
static int commit_tree(const RamTree*t){
    if(!ram_tree_validate(t)||!verify_tree(&current))return 0;
    unsigned old_used=used;u8 b[512*FAT_USED];backup();
    unsigned allocated=fat_render(t,b);
    for(unsigned k=0;k<FAT_USED;k++)
        if(!save(START+RESERVED+k,b+512*k)||!save(START+RESERVED+FATSZ+k,b+512*k))goto fail;
    if(!fsinfo(allocated))goto fail;
    render_dir(t,0,b);if(!save(DATA,b))goto fail;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++)for(unsigned j=0;j<FILE_SECTORS;j++){
        render_sector(t,i,j,b);if(!save(DATA+base(i)+j-2,b))goto fail;
    }
    if(!verify_tree(t))goto fail;
    cp((u8*)&current,(const u8*)t,sizeof(current));
    sample=ram_verify_sample();return 1;
fail:
    restore(old_used);return 0;
}
int ram_tree_export(RamTree*t){
    if(!t||!verify_tree(&current))return 0;
    cp((u8*)t,(const u8*)&current,sizeof(current));return 1;
}
int ram_tree_restore(const RamTree*t){
    if(!active())return 0;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++)if(current.node[i].kind)return 0;
    return commit_tree(t);
}
int ram_dir_list(const char*path,FatFile out[FAT_LIST_LIMIT],unsigned*count){
    if(!count)return 0;
    *count=0;char full[RAM_PATH_CAP];int more=0;
    if(!out||!identity()||!volume.mounted||!ram_path_canon(path,full)||
       !fat_path_list(&volume,full,path_list,count,&more)||more)return 0;
    for(unsigned i=0;i<*count;i++)out[i]=path_list[i].file;
    return 1;
}
unsigned ram_file_list(FatFile out[FAT_LIST_LIMIT]){unsigned n=0;return ram_dir_list("/",out,&n)?n:0;}
int ram_path_exists(const char*name){
    unsigned parent,slot;char leaf[13];
    return active()&&target(&current,name,&parent,&slot,leaf)&&slot<RAM_FILE_LIMIT;
}
int ram_file_can_create(const char*path){
    unsigned parent,slot;char leaf[13];
    if(!active()||!target(&current,path,&parent,&slot,leaf)||slot!=RAM_FILE_LIMIT)return 0;
    for(unsigned i=0;i<RAM_FILE_LIMIT;i++)if(!current.node[i].kind)return 1;
    return 0;
}
int ram_file_read(const char*name,u8*data,usize cap,usize*length){
    char full[RAM_PATH_CAP];if(length)*length=0;
    return identity()&&volume.mounted&&ram_path_canon(name,full)&&cap<=RAM_FILE_BYTES&&fat_path_read(&volume,full,data,cap,length);
}
/* 0 create, 1 replace, 2 delete file, 3 mkdir, 4 nonrecursive rmdir. */
static int mutate(const char*name,const u8*data,usize length,unsigned op){
    unsigned parent,slot;char leaf[13];
    if(!active()||length>RAM_FILE_BYTES||(!data&&length)||!target(&current,name,&parent,&slot,leaf))return 0;
    if(op==0||op==3){
        if(slot!=RAM_FILE_LIMIT)return 0;
        for(slot=0;slot<RAM_FILE_LIMIT&&current.node[slot].kind;slot++){}
        if(slot==RAM_FILE_LIMIT)return 0;
    }else{
        if(slot==RAM_FILE_LIMIT||current.node[slot].kind!=(op==4?RAM_NODE_DIR:RAM_NODE_FILE))return 0;
        if(op==4)for(unsigned j=0;j<RAM_FILE_LIMIT;j++)if(current.node[j].kind&&current.node[j].parent==slot+1)return 0;
    }
    cp((u8*)&candidate,(const u8*)&current,sizeof(current));
    RamNode*n=candidate.node+slot;zero((u8*)n,sizeof(*n));zero(candidate.data[slot],RAM_FILE_BYTES);
    if(op==0||op==1||op==3){
        unsigned i=0;for(;leaf[i];i++)n->name[i]=leaf[i];
        n->parent=(u8)parent;n->kind=op==3?RAM_NODE_DIR:RAM_NODE_FILE;n->bytes=(u32)length;
        if(length)cp(candidate.data[slot],data,(unsigned)length);
    }
    return commit_tree(&candidate);
}
int ram_file_write(const char*name,const u8*data,usize length,int replace){return (replace==0||replace==1)&&mutate(name,data,length,(unsigned)replace);}
int ram_file_delete(const char*name){return mutate(name,0,0,2);}
int ram_dir_make(const char*path){return mutate(path,0,0,3);}
int ram_dir_remove(const char*path){return mutate(path,0,0,4);}
int ram_verify_sample(void){
    u8 b[512];usize n=0;
    return ram_file_read("SAMPLE.TXT",b,512,&n)&&n==sizeof(fixture)-1&&same(b,(const u8*)fixture,(unsigned)n);
}
int ram_seed(void){return ram_file_write("SAMPLE.TXT",(const u8*)fixture,sizeof(fixture)-1,0);}
