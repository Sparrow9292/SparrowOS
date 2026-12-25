/* Original x86-64 early interrupt descriptor table. Firmware paging/GDT retained. */
#include "exceptions.h"
typedef struct __attribute__((packed)) {
    u16 offset_lo,selector;u8 ist,type;u16 offset_mid;u32 offset_hi,reserved;
} Gate;
typedef struct __attribute__((packed)) {u16 limit;u64 base;} Idtr;
typedef struct {u64 vector,error,rip,cs,rflags;} ExceptionFrame;
static Gate idt[256] __attribute__((aligned(16)));
static volatile u64 break_count;
extern const int isr_offsets[32];
extern const char isr_base[],isr_unexpected[];
static void gate(unsigned i,u64 ptr,u16 cs){
    idt[i]=(Gate){(u16)ptr,cs,0,0x8e,(u16)(ptr>>16),(u32)(ptr>>32),0};
}
void exceptions_init(void){
    u16 cs;__asm__ volatile("mov %%cs,%0":"=r"(cs));
    for(unsigned i=0;i<256;i++)gate(i,(u64)isr_unexpected,cs);
    for(unsigned i=0;i<32;i++)gate(i,(u64)isr_base+(long)isr_offsets[i],cs);
    Idtr ptr={sizeof(idt)-1,(u64)idt};
    __asm__ volatile("lidt %0"::"m"(ptr):"memory");
}
void exception_dispatch(const ExceptionFrame *f){
    if(f->vector==3){break_count++;return;}
    u64 cr2=0;
    if(f->vector==14)__asm__ volatile("mov %%cr2,%0":"=r"(cr2));
    kernel_exception(f->vector,f->error,f->rip,cr2);
}
void exceptions_break_test(void){__asm__ volatile("int3":::"memory");}
u64 exceptions_break_count(void){return break_count;}
void exceptions_fatal_test(void){__asm__ volatile("ud2");for(;;)__asm__ volatile("cli; hlt");}
/* Invalid GDT selector deliberately produces a #GP with a hardware error code. */
void exceptions_gp_test(void){
    __asm__ volatile("mov $0xffff,%%ax; mov %%ax,%%ds":::"rax","memory");
    for(;;)__asm__ volatile("cli; hlt");
}
