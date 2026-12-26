/* Original polled, read-only AHCI driver for 512-byte SATA devices.
 * Standard AHCI 1.3.1 registers; no disk write, reset, hotplug or NCQ path. */
#include "disk.h"
#include "paging.h"
#include "pci.h"
#include "settings.h"
#include "archive.h"
#define MAX_PORTS 16u
#define ST 1u
#define FRE (1u<<4)
#define FR (1u<<14)
#define CR (1u<<15)
#define TFES (1u<<30)
typedef struct {
    u8 list[1024] __attribute__((aligned(1024)));
    u8 fis[256] __attribute__((aligned(256)));
    u8 table[256] __attribute__((aligned(128)));
    u8 data[4096] __attribute__((aligned(4096)));
} Dma;
static Dma dma[DISK_MAX] __attribute__((aligned(4096)));
static DiskInfo devices[DISK_MAX];
static volatile u32 *hba,*ports[DISK_MAX];
static unsigned count;
#ifdef SPARROW_SETTINGS_LAB
static char serial_number[DISK_MAX][21];
static unsigned settings_unit=DISK_MAX;
#endif
static void zero(void *v,usize n){volatile u8*p=v;for(usize i=0;i<n;i++)p[i]=0;}
static int wait_clear(volatile u32 *reg,u32 mask){
    for(unsigned i=0;i<20000000;i++){if(!(*reg&mask))return 1;__asm__ volatile("pause");}
    return 0;
}
static void put32(u8*p,u32 v){for(unsigned i=0;i<4;i++)p[i]=(u8)(v>>(i*8));}
static u16 idword(const u8*p,unsigned n){return (u16)(p[2*n]|((u16)p[2*n+1]<<8));}
static int stop(volatile u32*p){
    p[6]&=~ST;if(!wait_clear(p+6,CR))return 0;
    p[6]&=~FRE;return wait_clear(p+6,FR);
}
static int init_port(unsigned index,unsigned port,int s64){
    volatile u32*p=hba+0x40+port*0x20; /* 0x100 + port * 0x80 */
    if((p[10]&0xf)!=3||((p[10]>>8)&0xf)!=1||p[9]!=0x00000101u||p[13]||p[14])return 0;
    Dma*d=&dma[index];u64 cl=(u64)d->list,fb=(u64)d->fis,ct=(u64)d->table,data=(u64)d->data;
    if(!s64&&((cl|fb|ct|data|((u64)d->data+4095))>>32))return 0;
    if(!stop(p))return 0;
    zero(d,sizeof(*d));
    p[0]=(u32)cl;p[1]=(u32)(cl>>32);p[2]=(u32)fb;p[3]=(u32)(fb>>32);
    p[5]=0;p[4]=~0u;p[12]=~0u;
    p[6]|=FRE;p[6]|=ST;ports[index]=p;devices[index].port=port;return 1;
}
static int command(unsigned index,u8 op,u64 lba,usize bytes,const u8*input){
    volatile u32*p=ports[index];Dma*d=&dma[index];
    int write=0,flush=0;
#ifdef SPARROW_SETTINGS_LAB
    write=op==0x35;flush=op==0xea;
    if((write||flush)&&(index!=settings_unit||!devices[index].ready||(write&&(!input||!((lba>=1&&lba<=2)||(lba>=ARCHIVE_FIRST_LBA&&lba<ARCHIVE_FIRST_LBA+2*ARCHIVE_SECTORS))))))return 0;
#endif
    if(!p||bytes!=(flush?0u:512u)||(!(op==0xec||op==0x25||write||flush))||!wait_clear(p+8,0x88)||p[13]||p[14])return 0;
    zero(d->list,sizeof(d->list));zero(d->table,sizeof(d->table));zero(d->data,bytes);
    if(write)for(unsigned j=0;j<512;j++)d->data[j]=input[j];
    /* Slot 0: CFL=5 dwords, W=0, one PRD. */
    put32(d->list,5u|(write?1u<<6:0)|(flush?0:1u<<16));
    put32(d->list+8,(u32)(u64)d->table);put32(d->list+12,(u32)((u64)d->table>>32));
    d->table[0]=0x27;d->table[1]=0x80;d->table[2]=op;
    if(op==0x25||write){
        d->table[4]=(u8)lba;d->table[5]=(u8)(lba>>8);d->table[6]=(u8)(lba>>16);d->table[7]=0x40;
        d->table[8]=(u8)(lba>>24);d->table[9]=(u8)(lba>>32);d->table[10]=(u8)(lba>>40);d->table[12]=1;
    }
    if(!flush){put32(d->table+0x80,(u32)(u64)d->data);put32(d->table+0x84,(u32)((u64)d->data>>32));
    put32(d->table+0x8c,(u32)(bytes-1));}
    p[4]=~0u;p[12]=~0u;
    __asm__ volatile("mfence":::"memory");p[14]=1;
    for(unsigned i=0;i<20000000;i++){
        if(p[4]&TFES)break;
        if(!(p[14]&1)){
            __asm__ volatile("mfence":::"memory");
            u32 transferred=0;for(unsigned j=0;j<4;j++)transferred|=(u32)((volatile u8*)d->list)[4+j]<<(8*j);
            if(!(p[8]&1)&&!(p[4]&TFES)&&transferred==bytes)return 1;
            break;
        }
        __asm__ volatile("pause");
    }
    /* Leave static DMA storage reserved even on timeout. */
    stop(p);devices[index].ready=0;return 0;
}
static int sata_read(unsigned i,u64 lba,u8 out[BLOCK_BYTES]);
unsigned sata_init(void){
    if(hba)return count;
    for(unsigned d=0;d<32&&!hba;d++)for(unsigned f=0;f<8;f++){
        if((pci_read(d,f,0)&0xffff)==0xffff)continue;
        if((pci_read(d,f,8)>>8)!=0x010601u)continue;
        u32 bar=pci_read(d,f,0x24);
        if(!bar||bar==~0u||(bar&0xfff)||!vm_map_mmio_page(bar))continue;
        hba=(volatile u32*)(u64)bar;
        pci_enable_dma(d,f);
        /* If BOH is advertised, request ownership and require BIOS release. */
        if(hba[9]&1){hba[10]|=2u;if(!wait_clear(hba+10,0x11)){hba=0;return 0;}}
        hba[1]=(hba[1]|(1u<<31))&~2u;
        break;
    }
    if(!hba)return 0;
    u32 implemented=hba[3];unsigned max=(hba[0]&31)+1;
    if(max>MAX_PORTS)max=MAX_PORTS;
    for(unsigned p=0;p<max&&count<DISK_MAX;p++)if(implemented&(1u<<p)){
        unsigned i=count;if(!init_port(i,p,(hba[0]>>31)&1))continue;
        if(!command(i,0xec,0,512,0)){stop(ports[i]);ports[i]=0;break;}
        const u8*id=dma[i].data;
        u64 sectors=0;for(unsigned w=0;w<4;w++)sectors|=(u64)idword(id,100+w)<<(16*w);
        u16 geom=idword(id,106);
        if(!(idword(id,83)&(1u<<10))||!sectors||sectors>(1ULL<<48)||
           (((geom&0xc000)==0x4000)&&(geom&(1u<<12))&&(idword(id,117)!=256||idword(id,118)!=0))){
            stop(ports[i]);ports[i]=0;continue;
        }
        devices[i].sectors=sectors;devices[i].rotation=idword(id,217);
        for(unsigned j=0;j<40;j++){u8 c=id[54+(j^1u)];devices[i].model[j]=(c>=32&&c<=126)?(char)c:'?';}
        devices[i].model[40]=0;
#ifdef SPARROW_SETTINGS_LAB
        for(unsigned j=0;j<20;j++)serial_number[i][j]=(char)id[20+(j^1u)];
        serial_number[i][20]=0;
        for(int j=19;j>=0&&serial_number[i][j]==' ';j--)serial_number[i][j]=0;
#endif
        for(int j=39;j>=0&&devices[i].model[j]==' ';j--)devices[i].model[j]=0;
        devices[i].ready=1;devices[i].transport=DISK_SATA;
        if(!disk_register(&devices[i],i,sata_read)){stop(ports[i]);ports[i]=0;break;}count++;
    }
    return count;
}
static int sata_read(unsigned i,u64 lba,u8 out[BLOCK_BYTES]){
    if(i>=count||!out||!devices[i].ready||lba>=devices[i].sectors)return 0;
    if(!command(i,0x25,lba,512,0)){devices[i].errors++;return 0;}
    for(unsigned j=0;j<BLOCK_BYTES;j++)out[j]=dma[i].data[j];
    devices[i].reads++;return 1;
}

#ifdef SPARROW_SETTINGS_LAB
/* No general disk write function. Writer exists only in separately compiled
 * VM lab build. Require virtual CPU, one exact model+serial+capacity, and
 * the complete synthetic marker sector, including zero padding. */
static int str_eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static int marker(unsigned i){
    static const char tag[]="SPARROW SETTINGS LAB V016";
    u8 b[512];if(!sata_read(i,0,b))return 0;
    for(unsigned j=0;j<512;j++)if(b[j]!=(j<sizeof(tag)-1?(u8)tag[j]:0))return 0;
    return 1;
}
static int exact(unsigned i){
    return i<count&&devices[i].ready&&devices[i].sectors==SETTINGS_SECTORS&&str_eq(devices[i].model,"SPARROW SETTINGS LAB")&&str_eq(serial_number[i],"SPARROW-SETTINGS-016");
}
int sata_settings_open(void){
    u32 a=1,b,c,d;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    if(!(c&(1u<<31)))return 0;
    settings_unit=DISK_MAX;unsigned found=DISK_MAX;
    for(unsigned i=0;i<count;i++)if(exact(i)){if(found!=DISK_MAX)return 0;found=i;}
    if(found==DISK_MAX||!marker(found))return 0;
    settings_unit=found;return 1;
}
int sata_settings_read(unsigned slot,u8 b[512]){
    return slot<2&&b&&exact(settings_unit)&&sata_read(settings_unit,slot+1,b);
}
int sata_settings_write(unsigned slot,const u8 b[512]){
    if(slot>=2||!b||!exact(settings_unit)||!marker(settings_unit))return 0;
    unsigned i=settings_unit;
    return command(i,0x35,slot+1,512,b)&&command(i,0xea,0,0,0);
}
int sata_archive_read(unsigned bank,unsigned sector,u8 b[512]){
    return bank<2&&sector<ARCHIVE_SECTORS&&b&&exact(settings_unit)&&sata_read(settings_unit,ARCHIVE_FIRST_LBA+bank*ARCHIVE_SECTORS+sector,b);
}
int sata_archive_write(unsigned bank,unsigned sector,const u8 b[512]){
    if(bank>=2||sector>=ARCHIVE_SECTORS||!b||!exact(settings_unit)||!marker(settings_unit))return 0;
    unsigned i=settings_unit;
    return command(i,0x35,ARCHIVE_FIRST_LBA+bank*ARCHIVE_SECTORS+sector,512,b)&&command(i,0xea,0,0,0);
}
#endif
