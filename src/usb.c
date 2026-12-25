/* Original EHCI high-speed USB 2.0 root-port, control and bulk transport.
 * Single direct device, polling, static DMA, no controller hub/hotplug support.
 * Mass storage path uses only inquiry, sense, capacity and READ(10). */
#include "disk.h"
#include "paging.h"
#include "pci.h"
#include "usb.h"
#define CMD 0
#define STS 4
#define INTR 8
#define FRINDEX 0xc
#define SEG 0x10
#define PERIODIC 0x14
#define ASYNC 0x18
#define CONFIG 0x40
#define PORT 0x44
#define RUN 1u
#define RESET 2u
#define ASE (1u<<5)
#define HALTED (1u<<12)
#define ASS (1u<<15)
#define TERM 1u
#define ACTIVE (1u<<7)
#define TD_ERRORS 0x7cu
#define USB_ADDR 1u
typedef struct {volatile u32 w[16];} __attribute__((aligned(64))) TD;
typedef struct {volatile u32 w[32];} __attribute__((aligned(128))) QH;
static TD td[3] __attribute__((aligned(4096)));
static QH qh __attribute__((aligned(4096)));
static u32 periodic[1024] __attribute__((aligned(4096)));
static u8 setup_buf[4096] __attribute__((aligned(4096)));
static u8 io_buf[4096] __attribute__((aligned(4096)));
static volatile u32 *op;
static UsbMsc msc;
static unsigned root_port,address,toggle_in,toggle_out,ready,stage;
static u32 tag;
static u64 capacity;
static inline u32 reg(unsigned off){return op[off/4];}
static inline void wr(unsigned off,u32 v){op[off/4]=v;}
static void zero(volatile void *v,usize n){volatile u8*p=v;for(usize i=0;i<n;i++)p[i]=0;}
static void put32(u8*p,u32 v){for(unsigned i=0;i<4;i++)p[i]=(u8)(v>>(i*8));}
static u16 r16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 be32(const u8*p){return ((u32)p[0]<<24)|((u32)p[1]<<16)|((u32)p[2]<<8)|p[3];}
static u64 ticks_cpu(void){u32 a,d;__asm__ volatile("rdtsc":"=a"(a),"=d"(d));return ((u64)d<<32)|a;}
static inline void out8(u16 p,u8 v){__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p));}
static inline u8 in8(u16 p){u8 v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p));return v;}
static int wait_bits(unsigned off,u32 mask,u32 target){
    u64 start=ticks_cpu();
    for(unsigned i=0;i<20000000;i++){
        if((reg(off)&mask)==target)return 1;
        if(!(i&1023)&&ticks_cpu()-start>3000000000ULL)break;
        __asm__ volatile("pause");
    }
    return 0;
}
/* Use the independent 8254 channel 2 before the kernel starts channel 0.
 * EHCI FRINDEX may not advance while both schedules are disabled. */
static int delay_ms(unsigned ms){
    u8 prior=in8(0x61);
    while(ms){
        unsigned part=ms>50?50:ms,divisor=(1193182u*part+999)/1000;
        out8(0x61,prior&~3u);out8(0x43,0xb0);
        out8(0x42,(u8)divisor);out8(0x42,(u8)(divisor>>8));out8(0x61,(prior&~2u)|1u);
        u64 start=ticks_cpu();int done=0;
        for(unsigned j=0;j<8000000;j++){
            if(in8(0x61)&0x20){done=1;break;}
            if(!(j&1023)&&ticks_cpu()-start>3000000000ULL)break;
            __asm__ volatile("pause");
        }
        out8(0x61,prior);if(!done)return 0;ms-=part;
    }
    return 1;
}
static int port_connected(void){u32 s=reg(PORT+root_port*4);return (s&5)==5&&!(s&(1u<<13));}
static void port_write(unsigned port,u32 set,u32 clear){
    unsigned off=PORT+port*4;u32 s=reg(off);
    /* Preserve routing and power; don't write-one-to-clear change flags. */
    s&=~(2u|8u|32u);s&=~clear;s|=set;wr(off,s);
}
static int stop_async(void){wr(CMD,reg(CMD)&~ASE);return wait_bits(STS,ASS,0);}
static int fail(void){
    ready=0;
    if(op){(void)stop_async();wr(CMD,reg(CMD)&~RUN);(void)wait_bits(STS,HALTED,HALTED);}
    return 0;
}
static int dma32(void){
    return (((u64)&qh|(u64)td|(u64)periodic|(u64)setup_buf|(u64)io_buf|((u64)io_buf+4095))>>32)==0;
}
static void td_setup(TD*t,unsigned pid,unsigned bytes,unsigned toggle,const u8*buf){
    zero(t,sizeof(*t));t->w[0]=TERM;t->w[1]=TERM;
    t->w[2]=ACTIVE|(pid<<8)|(3u<<10)|(bytes<<16)|(toggle<<31);
    if(buf)t->w[3]=(u32)(u64)buf;
}
static int run_chain(unsigned ep,unsigned packet,unsigned count){
    if(!count||count>3||!port_connected()||!stop_async())return fail();
    zero(&qh,sizeof(qh));
    qh.w[0]=(u32)(u64)&qh|2u; /* circular asynchronous reclamation head */
    qh.w[1]=address|(ep<<8)|(2u<<12)|(1u<<14)|(1u<<15)|(packet<<16);
    qh.w[2]=1u<<30;qh.w[4]=(u32)(u64)&td[0];qh.w[5]=TERM;
    for(unsigned i=0;i+1<count;i++)td[i].w[0]=(u32)(u64)&td[i+1];
    wr(STS,0x3f);wr(ASYNC,(u32)(u64)&qh);
    __asm__ volatile("mfence":::"memory");wr(CMD,reg(CMD)|ASE);
    int done=0;
    u64 start=ticks_cpu();
    for(unsigned i=0;i<20000000;i++){
        if(!(i&1023)&&ticks_cpu()-start>3000000000ULL)break;
        if((reg(STS)&(1u<<4))||(qh.w[6]&TD_ERRORS))break;
        if(!(td[count-1].w[2]&ACTIVE)){done=1;break;}
        __asm__ volatile("pause");
    }
    if(!stop_async())return fail();
    __asm__ volatile("mfence":::"memory");
    if(!done)return fail();
    for(unsigned i=0;i<count;i++)if(td[i].w[2]&(ACTIVE|TD_ERRORS))return fail();
    return 1;
}
static int control(u8 type,u8 req,u16 value,u16 index,u16 length){
    if(length>1024)return 0;
    zero(setup_buf,8);zero(io_buf,length);
    setup_buf[0]=type;setup_buf[1]=req;setup_buf[2]=(u8)value;setup_buf[3]=(u8)(value>>8);
    setup_buf[4]=(u8)index;setup_buf[5]=(u8)(index>>8);setup_buf[6]=(u8)length;setup_buf[7]=(u8)(length>>8);
    td_setup(&td[0],2,8,0,setup_buf);
    unsigned count=2;
    if(length){
        if(!(type&0x80))return 0; /* only standard IN descriptor data supported */
        td_setup(&td[1],1,length,1,io_buf);td_setup(&td[2],0,0,1,0);count=3;
        td[1].w[1]=(u32)(u64)&td[2];
    }else td_setup(&td[1],1,0,1,0);
    if(!run_chain(0,64,count))return 0;
    if((td[0].w[2]>>16)&0x7fff)return 0;
    return !length||!((td[1].w[2]>>16)&0x7fff);
}
static int bulk(int in,u8 *bytes,unsigned n){
    if(!bytes||!n||n>4096)return 0;
    unsigned *toggle=in?&toggle_in:&toggle_out;
    unsigned ep=(in?msc.bulk_in:msc.bulk_out)&15,packet=in?msc.in_packet:msc.out_packet;
    if(!in)for(unsigned j=0;j<n;j++)io_buf[j]=bytes[j];else zero(io_buf,n);
    td_setup(&td[0],in?1u:0u,n,*toggle,io_buf);
    if(!run_chain(ep,packet,1))return 0;
    unsigned remain=(td[0].w[2]>>16)&0x7fff;
    if(remain>n)return fail();
    unsigned got=n-remain;
    /* Short transfer is not accepted unless specifically handled by later BOT
     * logic. Each supported successful command has exact expected length. */
    if(got!=n)return fail();
    *toggle^=((n+packet-1)/packet)&1u;
    if(in)for(unsigned j=0;j<n;j++)bytes[j]=io_buf[j];
    return 1;
}
static int bot(const u8*cdb,unsigned clen,u8*data,unsigned len){
    if(!cdb||!clen||clen>16||len>4096||(len&&!data))return -1;
    u8 cbw[31]={0},csw[13]={0};
    u32 t=++tag;put32(cbw,0x43425355u);put32(cbw+4,t);put32(cbw+8,len);
    cbw[12]=len?0x80:0;cbw[14]=(u8)clen;
    for(unsigned j=0;j<clen;j++)cbw[15+j]=cdb[j];
    if(!bulk(0,cbw,31)||(len&&!bulk(1,data,len))||!bulk(1,csw,13))return -1;
    int status=usb_csw(csw,13,t,len);
    if(status<0)fail();
    return status;
}
static int usb_read(unsigned unit,u64 lba,u8 out[BLOCK_BYTES]){
    if(unit!=root_port||!ready||!out||lba>=capacity||lba>0xffffffffULL)return 0;
    u8 cdb[10]={0x28,0,(u8)(lba>>24),(u8)(lba>>16),(u8)(lba>>8),(u8)lba,0,0,1,0};
    if(bot(cdb,10,out,512)!=1)return fail();
    return 1;
}
unsigned usb_init(void){
    if(op||!dma32())return 0;
    unsigned ports=0,power=0;
    for(unsigned d=0;d<32&&!op;d++)for(unsigned f=0;f<8;f++){
        if((pci_read(d,f,0)&0xffff)==0xffff||(pci_read(d,f,8)>>8)!=0x0c0320u)continue;
        u32 bar=pci_read(d,f,0x10);
        if(!bar||bar==~0u||(bar&0xfff)||!vm_map_mmio_page(bar))continue;
        pci_enable_dma(d,f);
        volatile const u32*cap=(volatile const u32*)(u64)bar; unsigned len=cap[0]&255;
        ports=cap[1]&15;power=(cap[1]>>4)&1;u32 eecp=(cap[2]>>8)&255;
        if(len<0x10||len>0x80||!ports)continue;
        /* Claim legacy support semaphore only when that capability is present. */
        for(unsigned n=0;eecp>=0x40&&eecp<0xfc&&!(eecp&3)&&n<16;n++){
            u32 ext=pci_read(d,f,eecp);
            if((ext&255)==1){
                pci_write(d,f,eecp,ext|(1u<<24));
                unsigned tries=0;while((pci_read(d,f,eecp)&(1u<<16))&&tries++<1000000)__asm__ volatile("pause");
                if(pci_read(d,f,eecp)&(1u<<16))return 0;
                pci_write(d,f,eecp+4,0);break;
            }
            eecp=(ext>>8)&255;
        }
        op=(volatile u32*)((u64)bar+len);break;
    }
    if(!op)return 0;
    stage=1;
    wr(CMD,reg(CMD)&~(RUN|ASE|(1u<<4)));
    if(!wait_bits(STS,HALTED,HALTED))return fail();
    stage=101;wr(CMD,RESET);if(!wait_bits(CMD,RESET,0))return fail();
    stage=102;wr(INTR,0);wr(SEG,0);
    for(unsigned i=0;i<1024;i++)periodic[i]=TERM;
    wr(PERIODIC,(u32)(u64)periodic);wr(ASYNC,(u32)(u64)&qh);
    wr(CMD,RUN|(8u<<16));if(!wait_bits(STS,HALTED,0))return fail();
    stage=103;wr(CONFIG,1);
    if(power)for(unsigned i=0;i<ports;i++)port_write(i,1u<<12,0);
    stage=104;if(!delay_ms(100))return fail();
    stage=2;
    unsigned found=0;
    for(unsigned i=0;i<ports;i++)if(reg(PORT+i*4)&1u){
        root_port=i;port_write(i,1u<<8,(1u<<13)|4u);
        if(!delay_ms(60))return fail();
        port_write(i,0,1u<<8);
        if(!wait_bits(PORT+i*4,1u<<8,0)||!delay_ms(20))return fail();
        if(port_connected()){found=1;break;}
    }
    if(!found)return fail();
    stage=3;address=0;
    if(!control(0x80,6,0x0100,0,18)||io_buf[0]!=18||io_buf[1]!=1||io_buf[7]!=64)return fail();
    if(!control(0,5,USB_ADDR,0,0)||!delay_ms(10))return fail();
    address=USB_ADDR;stage=4;
    if(!control(0x80,6,0x0200,0,9)||io_buf[1]!=2)return fail();
    u16 total=r16(io_buf+2);
    if(total<9||total>1024||!control(0x80,6,0x0200,0,total)||!usb_parse_msc(io_buf,total,&msc))return fail();
    if(!control(0,9,msc.config,0,0)||!delay_ms(10))return fail();
    toggle_in=toggle_out=0;stage=5;
    u8 inquiry[36],sense[18],cap[8];u8 icdb[6]={0x12,0,0,0,36,0},tur[6]={0},scdb[6]={0x03,0,0,0,18,0},ccdb[10]={0x25};
    if(bot(icdb,6,inquiry,36)!=1||(inquiry[0]&31)!=0)return fail();
    int status=bot(tur,6,0,0);
    if(status==0){if(bot(scdb,6,sense,18)!=1)return fail();status=bot(tur,6,0,0);}
    if(status!=1||bot(ccdb,10,cap,8)!=1||be32(cap+4)!=512||be32(cap)==0xffffffffu)return fail();
    capacity=(u64)be32(cap)+1;DiskInfo info={0};
    for(unsigned j=0;j<24;j++){u8 c=inquiry[8+j];info.model[j]=(c>=32&&c<=126)?(char)c:'?';}
    for(int j=23;j>=0&&info.model[j]==' ';j--)info.model[j]=0;
    if(!info.model[0]){const char*s="USB MASS STORAGE";for(unsigned j=0;s[j];j++)info.model[j]=s[j];}
    info.sectors=capacity;info.port=root_port;info.rotation=0;info.ready=1;info.transport=DISK_USB;
    ready=1;if(!disk_register(&info,root_port,usb_read))return fail();stage=6;return 1;
}
/* Diagnostics for controlled test VM bring-up. */
unsigned usb_stage(void){return stage;}
