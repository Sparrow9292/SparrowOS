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
#define SLOTS 24u
typedef struct {u32 lba;u8 data[512];} Sector;
static Sector slots[SLOTS];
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
    w32(b+488,CLUSTERS-1-with_sample);w32(b+492,3+with_sample);w32(b+508,0xaa550000);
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
    generation++;state=RAM_FORMATTED;return 1;
}
int ram_verify_sample(void){
    u8 b[512];usize n=0;
    return identity()&&volume.mounted&&sample&&fat_read(&volume,"SAMPLE  TXT",b,512,&n)&&
        n==sizeof(fixture)-1&&same(b,(const u8*)fixture,(unsigned)n);
}
int ram_seed(void){
    if(!identity()||!volume.mounted||planned||sample||state==RAM_FAILED)return 0;
    u8 b[512];zero(b,512);cp(b,(const u8*)fixture,sizeof(fixture)-1);
    if(!save(DATA+1,b)||!disk_read(index,START+RESERVED,b))goto failed;
    w32(b+12,0x0fffffffu);if(!save(START+RESERVED,b)||!save(START+RESERVED+FATSZ,b)||!fsinfo(1))goto failed;
    zero(b,512);cp(b,(const u8*)"SAMPLE  TXT",11);b[11]=32;w16(b+26,3);w32(b+28,sizeof(fixture)-1);
    if(!save(DATA,b))goto failed;
    sample=1;if(ram_verify_sample())return 1;
failed: sample=0;state=RAM_FAILED;volume=(FatVolume){0};return 0;
}
