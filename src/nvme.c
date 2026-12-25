/* Original polled, read-only NVM Express PCIe driver.
 * One controller, namespace 1, 512-byte LBA, queue depth eight, one command
 * outstanding. Admin commands only configure queues/identify; no NVM writes. */
#include "disk.h"
#include "paging.h"
#include "pci.h"
#define DEPTH 8u
#define CAP 0x00
#define INTMS 0x0c
#define CC 0x14
#define CSTS 0x1c
#define AQA 0x24
#define ASQ 0x28
#define ACQ 0x30
#define DB 0x1000
typedef struct {u32 d[16];} Entry;
typedef struct {u32 d[4];} Completion;
_Static_assert(sizeof(Entry)==64&&sizeof(Completion)==16,"NVMe command sizes");
static Entry admin_sq[DEPTH] __attribute__((aligned(4096))),io_sq[DEPTH] __attribute__((aligned(4096)));
static volatile Completion admin_cq[DEPTH] __attribute__((aligned(4096))),io_cq[DEPTH] __attribute__((aligned(4096)));
static u8 buffer[4096] __attribute__((aligned(4096)));
typedef struct {Entry *sq;volatile Completion *cq;unsigned qid,tail,head,phase;u16 cid;} Queue;
static Queue admin,io;
static volatile u32 *regs;
static unsigned stride,enabled;
static u64 capacity;
static inline u32 reg(unsigned off){return regs[off/4];}
static inline void wr(unsigned off,u32 v){regs[off/4]=v;}
static void wr64(unsigned off,u64 v){wr(off,(u32)v);wr(off+4,(u32)(v>>32));}
static u64 rd64(unsigned off){return (u64)reg(off)|((u64)reg(off+4)<<32);}
static void zero(volatile void *v,usize n){volatile u8*p=v;for(usize i=0;i<n;i++)p[i]=0;}
static u16 r16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 r32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static u64 r64(const u8*p){return (u64)r32(p)|((u64)r32(p+4)<<32);}
static int wait_ready(unsigned ready){
    for(unsigned i=0;i<20000000;i++){u32 st=reg(CSTS);if((st&1)==ready)return !(st&2);__asm__ volatile("pause");}
    return 0;
}
static void disable(void){
    enabled=0;if(!regs)return;
    wr(CC,reg(CC)&~1u);(void)wait_ready(0);
    /* Static queue/data pages stay reserved, even if a controller times out. */
}
static void init_queue(Queue*q,Entry*sq,volatile Completion*cq,unsigned id){
    zero(sq,sizeof(Entry)*DEPTH);zero(cq,sizeof(Completion)*DEPTH);
    *q=(Queue){sq,cq,id,0,0,1,0};
}
static int submit(Queue*q,u8 op,u32 ns,u64 prp,u32 cdw10,u32 cdw11,u32 cdw12,u32*result){
    if(!enabled||(reg(CSTS)&3)!=1)return 0;
    Entry *e=&q->sq[q->tail];zero(e,sizeof(*e));
    u16 cid=++q->cid;
    e->d[0]=(u32)op|((u32)cid<<16);e->d[1]=ns;
    e->d[6]=(u32)prp;e->d[7]=(u32)(prp>>32);
    e->d[10]=cdw10;e->d[11]=cdw11;e->d[12]=cdw12;
    q->tail=(q->tail+1)%DEPTH;
    __asm__ volatile("mfence":::"memory");wr(DB+2*q->qid*stride,q->tail);
    volatile Completion*c=&q->cq[q->head];
    for(unsigned i=0;i<20000000;i++){
        u32 dw3=c->d[3];
        if(((dw3>>16)&1)==q->phase){
            __asm__ volatile("mfence":::"memory");
            u32 dw2=c->d[2],dw0=c->d[0];
            int good=(u16)dw3==cid&&(dw2>>16)==q->qid&&(u16)dw2<DEPTH&&(dw3>>17)==0;
            if(result)*result=dw0;
            q->head=(q->head+1)%DEPTH;if(!q->head)q->phase^=1;
            wr(DB+(2*q->qid+1)*stride,q->head);
            if(good)return 1;
            break;
        }
        if(reg(CSTS)&2)break;
        __asm__ volatile("pause");
    }
    disable();return 0;
}
static int nvme_read(unsigned unit,u64 lba,u8 out[BLOCK_BYTES]){
    if(unit!=1||!out||!enabled||lba>=capacity)return 0;
    zero(buffer,sizeof(buffer));
    if(!submit(&io,0x02,1,(u64)buffer,(u32)lba,(u32)(lba>>32),0,0))return 0;
    for(unsigned i=0;i<BLOCK_BYTES;i++)out[i]=buffer[i];
    return 1;
}
unsigned nvme_init(void){
    if(regs)return 0;
    for(unsigned d=0;d<32&&!regs;d++)for(unsigned f=0;f<8;f++){
        if((pci_read(d,f,0)&0xffff)==0xffff||(pci_read(d,f,8)>>8)!=0x010802u)continue;
        u32 lo=pci_read(d,f,0x10);if(!lo||lo==~0u||(lo&1))continue;
        unsigned type=(lo>>1)&3;if(type!=0&&type!=2)continue;
        u64 base=(u64)(lo&~0xfu);if(type==2)base|=(u64)pci_read(d,f,0x14)<<32;
        if(!base||(base&4095)||base>~0ULL-4096||!vm_map_mmio_page(base)||!vm_map_mmio_page(base+4096))continue;
        regs=(volatile u32*)base;pci_enable_dma(d,f);break;
    }
    if(!regs)return 0;
    u64 cap=rd64(CAP);
    unsigned ds=(unsigned)((cap>>32)&15),mpsmin=(unsigned)((cap>>48)&15);
    if((cap&0xffff)<DEPTH-1||ds>8||mpsmin||!(cap&(1ULL<<37)))return 0;
    stride=4u<<ds;
    wr(CC,reg(CC)&~1u);if(!wait_ready(0))return 0;
    wr(INTMS,~0u);
    init_queue(&admin,admin_sq,admin_cq,0);init_queue(&io,io_sq,io_cq,1);
    wr(AQA,(DEPTH-1)|((DEPTH-1)<<16));wr64(ASQ,(u64)admin_sq);wr64(ACQ,(u64)admin_cq);
    wr(CC,1u|(6u<<16)|(4u<<20));
    if(!wait_ready(1)){disable();return 0;}enabled=1;
    DiskInfo info={0};
    zero(buffer,sizeof(buffer));
    if(!submit(&admin,0x06,0,(u64)buffer,1,0,0,0))return 0;
    if(!r32(buffer+516)){disable();return 0;}
    for(unsigned j=0;j<40;j++){u8 c=buffer[24+j];info.model[j]=(c>=32&&c<=126)?(char)c:'?';}
    for(int j=39;j>=0&&info.model[j]==' ';j--)info.model[j]=0;
    zero(buffer,sizeof(buffer));
    if(!submit(&admin,0x06,1,(u64)buffer,0,0,0,0))return 0;
    unsigned format=buffer[26]&15;u32 lbaf=r32(buffer+128+4*format);
    capacity=r64(buffer);
    /* No metadata, PI or extended LBA formats in this preview. */
    if(!capacity||format>buffer[25]||(buffer[26]&0xf0)||((lbaf>>16)&255)!=9||
       r16(buffer+128+4*format)||(buffer[29]&7)){disable();return 0;}
    u32 negotiated=0;
    if(!submit(&admin,0x09,0,0,7,0,0,&negotiated))return 0; /* Number of Queues: request one pair. */
    (void)negotiated; /* zero-based returned counts always permit queue pair 1 */
    if(!submit(&admin,0x05,0,(u64)io_cq,1|((DEPTH-1)<<16),1,0,0)||
       !submit(&admin,0x01,0,(u64)io_sq,1|((DEPTH-1)<<16),1|(1u<<16),0,0))return 0;
    info.sectors=capacity;info.port=1;info.rotation=1;info.ready=1;info.transport=DISK_NVME;
    if(!disk_register(&info,1,nvme_read)){disable();return 0;}
    return 1;
}
