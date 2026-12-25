/* Sparrow OS original GDT, TSS and independent exception stacks. */
#include "gdt.h"
typedef struct __attribute__((packed)) {
    u32 reserved0;u64 rsp[3];u64 reserved1;u64 ist[7];u64 reserved2;u16 reserved3,iomap;
} Tss;
typedef struct __attribute__((packed)) {u16 limit;u64 base;} Gdtr;
_Static_assert(sizeof(Tss)==104,"x86-64 TSS size");
static Tss tss __attribute__((aligned(16)));
static u64 gdt[7] __attribute__((aligned(16)));
typedef struct {u8 guard[4096];u8 stack[16384];} GuardedStack;
static GuardedStack ist1 __attribute__((aligned(4096)));
static GuardedStack ist2 __attribute__((aligned(4096)));
static GuardedStack ist3 __attribute__((aligned(4096)));
static GuardedStack user_transition __attribute__((aligned(4096)));
extern char kernel_stack_end[],kernel_stack_guard[];
extern void cpu_load_gdt(const Gdtr *);
void gdt_init(void){
    tss.rsp[0]=(u64)(user_transition.stack+sizeof(user_transition.stack));
    tss.ist[0]=(u64)(ist1.stack+sizeof(ist1.stack));tss.ist[1]=(u64)(ist2.stack+sizeof(ist2.stack));tss.ist[2]=(u64)(ist3.stack+sizeof(ist3.stack));
    tss.iomap=sizeof(tss);
    gdt[0]=0;gdt[1]=0x00af9a000000ffffULL;gdt[2]=0x00cf92000000ffffULL;
    u64 base=(u64)&tss,limit=sizeof(tss)-1;
    gdt[3]=(limit&0xffff)|((base&0xffffff)<<16)|(0x89ULL<<40)|((limit&0xf0000)<<32)|((base&0xff000000ULL)<<32);
    gdt[4]=base>>32;
    gdt[5]=0x00cff2000000ffffULL; /* user data, selector 0x2b */
    gdt[6]=0x00affa000000ffffULL; /* user code, selector 0x33 */
    Gdtr p={sizeof(gdt)-1,(u64)gdt};cpu_load_gdt(&p);
}
int gdt_verify(void){
    Gdtr p;u16 cs,ss,tr;
    __asm__ volatile("sgdt %0":"=m"(p));
    __asm__ volatile("mov %%cs,%0; mov %%ss,%1; str %2":"=r"(cs),"=r"(ss),"=r"(tr));
    return p.base==(u64)gdt&&p.limit==sizeof(gdt)-1&&cs==8&&ss==16&&tr==24;
}
int gdt_on_ist1(const void*p){return (u64)p>=(u64)ist1.stack&&(u64)p<(u64)(ist1.stack+sizeof(ist1.stack));}
u64 gdt_guard_address(unsigned i){
    switch(i){case 0:return (u64)kernel_stack_guard;case 1:return (u64)ist1.guard;case 2:return (u64)ist2.guard;case 3:return (u64)ist3.guard;case 4:return (u64)user_transition.guard;default:return 0;}
}
