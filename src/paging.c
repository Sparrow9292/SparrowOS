/* Sparrow OS original four-level 4 KiB page tables. No imported memory runtime. */
#include "paging.h"
#include "memory.h"
#include "gdt.h"
#include "scheduler.h"
#define P 1ULL
#define W 2ULL
#define PWT 8ULL
#define PCD 16ULL
#define NX (1ULL<<63)
#define ADDR 0x000ffffffffff000ULL
#define MAX_TABLES 192u
#define ALIAS 0x0000400000000000ULL
#define S_WRITABLE 0x80000000u
#define S_EXEC 0x20000000u
static u64 pool[MAX_TABLES][512] __attribute__((aligned(4096)));
static u64 (*root)[512];
static unsigned used;
static u8 table_live[MAX_TABLES];
static u64 mapped;
static int active;
static volatile unsigned armed;
static volatile u64 expected_addr,expected_rip,recover_rip,expected_error;
static VmStats stats;
extern int vm_probe_write(void*),vm_probe_read(void*),vm_probe_nx(void*);
extern char vm_write_fault[],vm_write_resume[],vm_read_fault[],vm_read_resume[],vm_nx_resume[];
static u16 rd16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 rd32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static u64 round_page(u64 n){return (n+4095)&~4095ULL;}
static int lower_canonical(u64 n){return n<0x0000800000000000ULL;}
static u64 *new_table(void){
    if(used==MAX_TABLES||((u64)pool&4095))return 0;
    for(unsigned j=0;j<MAX_TABLES;j++)if(!table_live[j]){
        table_live[j]=1;used++;u64 *t=pool[j];
        for(unsigned i=0;i<512;i++)t[i]=0;
        return t;
    }
    return 0;
}
static void release_table(u64 *t){
    for(unsigned j=0;j<MAX_TABLES;j++)if(t==pool[j]&&table_live[j]){
        for(unsigned i=0;i<512;i++)t[i]=0;
        table_live[j]=0;used--;return;
    }
}
static u64 *leaf(u64 va,int create){
    if(!root||!lower_canonical(va))return 0;
    u64 *t=*root;
    for(int shift=39;shift>=21;shift-=9){
        unsigned i=(va>>shift)&511;
        if(!(t[i]&P)){
            if(!create)return 0;
            u64 *next=new_table();if(!next)return 0;
            t[i]=(u64)next|P|W; /* supervisor-only at every level */
        }
        t=(u64*)(t[i]&ADDR);
    }
    return &t[(va>>12)&511];
}
static void flush(u64 va){if(active)__asm__ volatile("invlpg (%0)"::"r"(va):"memory");}
static int map_page(u64 va,u64 pa,u64 flags){
    if((va&4095)||!lower_canonical(va)||(pa&~ADDR))return 0;
    u64 *e=leaf(va,1);
    if(!e||(*e&P)||((flags&W)&&!(flags&NX)))return 0; /* W^X */
    *e=pa|flags|P;mapped++;flush(va);return 1;
}
static int protect_page(u64 va,u64 flags){
    u64 *e=leaf(va,0);
    if(!e||!(*e&P)||((flags&W)&&!(flags&NX)))return 0;
    *e=(*e&ADDR)|flags|P;flush(va);return 1;
}
static int unmap_page(u64 va){
    u64 *e=leaf(va,0);if(!e||!(*e&P))return 0;
    *e=0;mapped--;flush(va);return 1;
}
static int map_range(u64 base,u64 length,u64 flags){
    if(!length||(base&4095)||length>~0ULL-4095||base>~0ULL-round_page(length)||!lower_canonical(base+round_page(length)-1))return 0;
    for(u64 off=0;off<round_page(length);off+=4096)if(!map_page(base+off,base+off,flags))return 0;
    return 1;
}
static int map_image(u64 base,u64 size){
    if(!base||(base&4095)||size<4096||size>64ULL*1024*1024||base>~0ULL-size)return 0;
    const u8 *b=(const u8*)base;
    if(rd16(b)!=0x5a4d)return 0;
    u32 pe=rd32(b+0x3c);if(pe>size-24||rd32(b+pe)!=0x00004550||rd16(b+pe+4)!=0x8664)return 0;
    u16 sections=rd16(b+pe+6),opts=rd16(b+pe+20);
    u64 op=(u64)pe+24,st=op+opts;
    if(!sections||sections>96||opts<112||st+(u64)sections*40>size||rd16(b+op)!=0x20b)return 0;
    u32 section_align=rd32(b+op+32),image_size=rd32(b+op+56),headers=rd32(b+op+60);
    if(section_align!=4096||image_size>size||!headers||headers>image_size||!map_range(base,headers,NX))return 0;
    for(unsigned i=0;i<sections;i++){
        const u8 *s=b+st+i*40;
        u64 len=rd32(s+8),raw=rd32(s+16),va=rd32(s+12);u32 ch=rd32(s+36);
        if(raw>len)len=raw;
        if(!len)continue;
        if((va&4095)||va>=image_size||round_page(len)>image_size-va)return 0;
        u64 flags=(ch&S_WRITABLE?W:0)|(ch&S_EXEC?0:NX);
        if(!map_range(base+va,len,flags))return 0;
    }
    return 1;
}
static void cpuid(u32 leaf,u32*a,u32*b,u32*c,u32*d){__asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"0"(leaf),"2"(0));}
static u64 rdmsr(u32 id){u32 a,d;__asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(id));return ((u64)d<<32)|a;}
static void wrmsr(u32 id,u64 v){__asm__ volatile("wrmsr"::"c"(id),"a"((u32)v),"d"((u32)(v>>32)):"memory");}
int vm_init(const BootInfo *info){
    u32 a,b,c,d;u64 cr0,cr4;
    cpuid(0x80000000u,&a,&b,&c,&d);if(a<0x80000001u)return 0;
    cpuid(0x80000001u,&a,&b,&c,&d);if(!(d&(1u<<20)))return 0; /* NX required */
    __asm__ volatile("mov %%cr4,%0":"=r"(cr4));if(cr4&(1ULL<<12))return 0; /* no five-level paging yet */
    used=0;for(unsigned i=0;i<MAX_TABLES;i++)table_live[i]=0;mapped=0;active=0;root=(u64(*)[512])new_table();
    if(!root||!map_image(info->image_base,info->image_bytes))return 0;
    if(info->frame){
        u64 base=info->frame&~4095ULL,len=(u64)info->pitch*info->height*4+(info->frame&4095);
        if(!map_range(base,len,W|NX|PCD|PWT))return 0;
    }
    /* Ensure table storage itself is writable and non-executable in the new map. */
    u64 *pool_entry=leaf((u64)pool,0);
    if(!pool_entry||!(*pool_entry&P)||!(*pool_entry&W)||!(*pool_entry&NX))return 0;
    for(unsigned i=0;i<5+WORKER_COUNT;i++){u64 guard=i<5?gdt_guard_address(i):scheduler_guard_address(i-5);if(!guard||(guard&4095)||!unmap_page(guard))return 0;}
    /* Drop inherited global translations; enforce supervisor write protection and NX. */
    wrmsr(0xc0000080u,rdmsr(0xc0000080u)|(1ULL<<11));
    __asm__ volatile("mov %%cr0,%0":"=r"(cr0));cr0|=1ULL<<16;
    __asm__ volatile("mov %0,%%cr0"::"r"(cr0):"memory");
    cr4&=~(1ULL<<7);__asm__ volatile("mov %0,%%cr4"::"r"(cr4):"memory");
    __asm__ volatile("mov %0,%%cr3"::"r"((u64)root):"memory");active=1;
    return 1;
}
static int arm(unsigned kind,u64 addr,u64 rip,u64 resume,u64 error){
    if(armed)return 0;
    expected_addr=addr;expected_rip=rip;recover_rip=resume;expected_error=error;armed=kind;return 1;
}
int vm_handle_fault(u64 *rip,u64 error,u64 addr){
    if(!armed||addr!=expected_addr||*rip!=expected_rip||error!=expected_error)return 0;
    if(armed==1)stats.ro_faults++;else if(armed==2)stats.nx_faults++;else if(armed==3)stats.absent_faults++;else if(armed==4)stats.guard_faults++;else return 0;
    *rip=recover_rip;armed=0;return 1;
}
int vm_registers_verify(void){
    if(!active)return 0;
    u64 cr0,cr3;__asm__ volatile("mov %%cr0,%0; mov %%cr3,%1":"=r"(cr0),"=r"(cr3));
    u64*code=leaf((u64)vm_init,0),*data=leaf((u64)pool,0);
    return (cr0&(1ULL<<16))&&(cr3&ADDR)==(u64)root&&(rdmsr(0xc0000080u)&(1ULL<<11))&&
        code&&(*code&P)&&!(*code&(W|NX|4))&&data&&(*data&P)&&(*data&W)&&(*data&NX)&&!(*data&4);
}
/* Map a firmware-assigned PCI MMIO register page before user roots exist. */
int vm_map_mmio_page(u64 base){
    if(!vm_registers_verify()||!base||(base&4095)||!lower_canonical(base)||((base>>39)==(USER_CODE>>39))||((base>>39)==(ALIAS>>39)))return 0;
    return map_page(base,base,W|NX|PCD|PWT);
}
int vm_selftest(void){
    if(!active||!vm_registers_verify())return 0;
    u64 pa=phys_alloc(1);if(!pa)return 0;
    if(!map_page(ALIAS,pa,W|NX)){phys_free(pa,1);return 0;}
    volatile u8 *v=(volatile u8*)ALIAS;
    /* Real allocated page accessed through our virtual mapping, and sanitised before release. */
    for(unsigned i=0;i<4096;i++)v[i]=(u8)(i^0x5a);
    int ok=1;
    for(unsigned i=0;i<4096;i++)if(v[i]!=(u8)(i^0x5a))ok=0;
    v[0]=0xc3; /* harmless RET, used only if NX is unexpectedly ineffective */
    if(!protect_page(ALIAS,NX))ok=0;
    u64 before=stats.ro_faults;
    if(!arm(1,ALIAS,(u64)vm_write_fault,(u64)vm_write_resume,3))ok=0;
    if(!vm_probe_write((void*)ALIAS)||armed||stats.ro_faults!=before+1||v[0]!=0xc3)ok=0;
    armed=0;
    before=stats.nx_faults;
    if(v[0]==0xc3){
        if(!arm(2,ALIAS,ALIAS,(u64)vm_nx_resume,17))ok=0;
        if(!vm_probe_nx((void*)ALIAS)||armed||stats.nx_faults!=before+1)ok=0;
    }else ok=0;
    armed=0;
    if(!protect_page(ALIAS,W|NX))return 0;
    for(unsigned i=0;i<4096;i++)v[i]=0;
    if(!unmap_page(ALIAS))return 0;
    before=stats.absent_faults;
    if(!arm(3,ALIAS,(u64)vm_read_fault,(u64)vm_read_resume,0))ok=0;
    if(!vm_probe_read((void*)ALIAS)||armed||stats.absent_faults!=before+1)ok=0;
    armed=0;
    for(unsigned i=0;i<5+WORKER_COUNT;i++){
        u64 guard=i<5?gdt_guard_address(i):scheduler_guard_address(i-5);before=stats.guard_faults;
        if(!arm(4,guard,(u64)vm_read_fault,(u64)vm_read_resume,0))ok=0;
        if(!vm_probe_read((void*)guard)||armed||stats.guard_faults!=before+1)ok=0;
        armed=0;
    }
    return phys_free(pa,1)&&ok;
}
VmStats vm_stats(void){
    stats.root=active?(u64)root:0;stats.tables=used;stats.mapped_pages=mapped;return stats;
}

/* Each process has its own top-level table and a dedicated user PML4 slot.
 * Shared kernel entries retain their supervisor-only permissions. */
static int user_load(u64 pa,const u8 *src,usize n){
    if(n>4096||!map_page(ALIAS,pa,W|NX))return 0;
    volatile u8*d=(volatile u8*)ALIAS;
    for(usize i=0;i<4096;i++)d[i]=i<n?src[i]:0;
    return unmap_page(ALIAS);
}
/* Exactly four private tables per process. All user pages fit one PT.
 * Kernel mappings, including the already-built supervisor scratch path, are shared. */
int vm_user_create_image(UserSpace *out,const u8*program,usize length,const u8*initial,usize init_len){
    if(!out||out->cr3||!program||!length||length>4096||init_len>4096||(init_len&&!initial)||!vm_registers_verify())return 0;
    unsigned a=(USER_CODE>>39)&511,b=(USER_CODE>>30)&511,c=(USER_CODE>>21)&511;
    if((*root)[a]&P||!leaf(ALIAS,0)||(*leaf(ALIAS,0)&P))return 0;
    u64*t[4]={0};u64 code=0,data=0,stack=0;
    for(unsigned i=0;i<4;i++){t[i]=new_table();if(!t[i])goto fail;}
    code=phys_alloc(1);data=phys_alloc(1);stack=phys_alloc(1);
    if(!code||!data||!stack||!user_load(code,program,length)||!user_load(data,initial,init_len)||!user_load(stack,0,0))goto fail;
    for(unsigned i=0;i<512;i++)t[0][i]=(*root)[i];
    t[0][a]=(u64)t[1]|P|W|4;t[1][b]=(u64)t[2]|P|W|4;t[2][c]=(u64)t[3]|P|W|4;
    t[3][(USER_CODE>>12)&511]=code|P|4;
    t[3][(USER_DATA>>12)&511]=data|P|W|NX|4;
    t[3][(USER_STACK>>12)&511]=stack|P|W|NX|4;
    *out=(UserSpace){(u64)t[0],code,data,stack,{(u64)t[1],(u64)t[2],(u64)t[3]}};
    return 1;
fail:
    if(code){user_load(code,0,0);phys_free(code,1);}
    if(data){user_load(data,0,0);phys_free(data,1);}
    if(stack){user_load(stack,0,0);phys_free(stack,1);}
    for(unsigned i=0;i<4;i++)if(t[i])release_table(t[i]);
    return 0;
}
int vm_user_create(UserSpace *out,const u8*program,usize length){
    return vm_user_create_image(out,program,length,0,0);
}
/* Copy only a validated range of the current process's declared data segment.
 * Use a supervisor-only read-only alias of its known physical page, rather
 * than dereference a caller-provided virtual pointer. IRQs are masked by INT81. */
int vm_user_copy_data(const UserSpace *s,u64 addr,usize n,usize limit,u8 *dest){
    if(!s||!s->cr3||!dest||!n||limit>4096||addr<USER_DATA)return 0;
    u64 off=addr-USER_DATA,cr3;
    if(off>limit||n>limit-off)return 0;
    __asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    if((cr3&ADDR)!=s->cr3)return 0;
    u64 e=((u64*)s->tables[2])[(USER_DATA>>12)&511];
    if((e&ADDR)!=s->data_phys||(e&(P|W|4|NX))!=(P|W|4|NX))return 0;
    if(!map_page(ALIAS,s->data_phys,NX))return 0;
    volatile const u8 *src=(volatile const u8*)ALIAS;
    for(usize i=0;i<n;i++)dest[i]=src[off+i];
    return unmap_page(ALIAS);
}
int vm_user_destroy(UserSpace *s){
    if(!s||!s->cr3||!vm_registers_verify()||s->cr3==(u64)root)return 0;
    /* Current CR3 is the kernel root. PCID and global user mappings aren't used.
     * Never traverse or free shared supervisor tables. Unlink the private branch first. */
    u64*pr=(u64*)s->cr3;
    pr[(USER_CODE>>39)&511]=0;
    u64 pages[3]={s->code_phys,s->data_phys,s->stack_phys};
    for(unsigned i=0;i<3;i++)if(!user_load(pages[i],0,0))return 0;
    for(unsigned i=0;i<3;i++)if(!phys_free(pages[i],1))return 0;
    for(unsigned i=0;i<3;i++)release_table((u64*)s->tables[i]);
    release_table(pr);
    *s=(UserSpace){0};return 1;
}
int vm_user_read_marker(const UserSpace*space,u64*value){
    if(!space||!space->cr3||!space->data_phys||!value||!vm_registers_verify())return 0;
    if(!map_page(ALIAS,space->data_phys,NX))return 0;
    *value=*(volatile const u64*)ALIAS;
    return unmap_page(ALIAS);
}

/* One supervisor-only W/NX service page, adjacent to the existing supervisor
 * scratch path. Private CPL3 roots share only supervisor entries. */
#define SERVICE_VA (ALIAS+4096ULL)
static u64 service_pa;
void *vm_service_alloc(void){
    u64 flags;__asm__ volatile("pushfq; pop %0; cli":"=r"(flags)::"memory");
    void *result=0;
    if(!service_pa&&vm_registers_verify()&&leaf(SERVICE_VA,0)&&!(*leaf(SERVICE_VA,0)&P)){
        u64 pa=phys_alloc(1);
        if(pa){
            if(map_page(SERVICE_VA,pa,W|NX)){
                volatile u8*p=(volatile u8*)SERVICE_VA;for(unsigned i=0;i<4096;i++)p[i]=0;
                service_pa=pa;result=(void*)SERVICE_VA;
            }else (void)phys_free(pa,1);
        }
    }
    if(flags&(1ULL<<9))__asm__ volatile("sti":::"memory");
    return result;
}
int vm_service_free(void *address){
    u64 flags;__asm__ volatile("pushfq; pop %0; cli":"=r"(flags)::"memory");
    int ok=0;
    if((u64)address==SERVICE_VA&&service_pa&&vm_registers_verify()){
        u64 *e=leaf(SERVICE_VA,0);
        if(e&&(*e&P)&&(*e&ADDR)==service_pa){
            volatile u8*p=(volatile u8*)SERVICE_VA;for(unsigned i=0;i<4096;i++)p[i]=0;
            if(unmap_page(SERVICE_VA)&&phys_free(service_pa,1)){service_pa=0;ok=1;}
        }
    }
    if(flags&(1ULL<<9))__asm__ volatile("sti":::"memory");
    return ok;
}
