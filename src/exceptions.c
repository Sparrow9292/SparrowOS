/* Original x86-64 early interrupt descriptor table. Own GDT/TSS and paging from 0.3. */
#include "exceptions.h"
#include "paging.h"
#include "gdt.h"
#include "scheduler.h"
#include "user.h"
typedef struct __attribute__((packed)) {
    u16 offset_lo,selector;u8 ist,type;u16 offset_mid;u32 offset_hi,reserved;
} Gate;
typedef struct __attribute__((packed)) {u16 limit;u64 base;} Idtr;
typedef struct {u64 vector,error,rip,cs,rflags;} ExceptionFrame;
static Gate idt[256] __attribute__((aligned(16)));
static volatile u64 break_count,ist_count;
extern const int isr_offsets[32];
extern const char isr_base[],isr_unexpected[],isr_ist_test[],timer_irq_entry[],isr_spurious7[],isr_spurious15[],user_syscall_entry[];
static void gate(unsigned i,u64 ptr,u16 cs,unsigned ist){
    idt[i]=(Gate){(u16)ptr,cs,(u8)ist,0x8e,(u16)(ptr>>16),(u32)(ptr>>32),0};
}
void exceptions_init(void){
    u16 cs;__asm__ volatile("mov %%cs,%0":"=r"(cs));
    for(unsigned i=0;i<256;i++)gate(i,(u64)isr_unexpected,cs,0);
    for(unsigned i=0;i<32;i++)gate(i,(u64)isr_base+(long)isr_offsets[i],cs,i==8?1:i==2?2:i==18?3:0);
    gate(128,(u64)isr_ist_test,cs,1);
    gate(32,(u64)timer_irq_entry,cs,0);
    gate(39,(u64)isr_spurious7,cs,0);
    gate(47,(u64)isr_spurious15,cs,0);
    gate(129,(u64)user_syscall_entry,cs,0);idt[129].type=0xee; /* callable from CPL3 */
    Idtr ptr={sizeof(idt)-1,(u64)idt};
    __asm__ volatile("lidt %0"::"m"(ptr):"memory");
}
int exception_dispatch(ExceptionFrame *f){
    if((f->cs&3)==3){u64 addr=0;if(f->vector==14)__asm__ volatile("mov %%cr2,%0":"=r"(addr));return user_exception(f->vector,f->error,&f->rip,f->cs,addr);}
    if(f->vector==39||f->vector==47){scheduler_spurious((unsigned)f->vector);return 0;}
    if(f->vector==3){break_count++;return 0;}
    if(f->vector==128&&gdt_on_ist1(f)){ist_count++;return 0;}
    u64 cr2=0;
    if(f->vector==14)__asm__ volatile("mov %%cr2,%0":"=r"(cr2));
    if(f->vector==14&&vm_handle_fault(&f->rip,f->error,cr2))return 0;
    kernel_exception(f->vector,f->error,f->rip,cr2);
}
void exceptions_break_test(void){__asm__ volatile("int3":::"memory");}
u64 exceptions_break_count(void){return break_count;}
void exceptions_fatal_test(void){__asm__ volatile("ud2");for(;;)__asm__ volatile("cli; hlt");}
/* Invalid GDT selector deliberately produces a #GP with a hardware error code. */
void exceptions_gp_test(void){
    __asm__ volatile("mov $0xfff8,%%ax; mov %%ax,%%ds":::"rax","memory");
    for(;;)__asm__ volatile("cli; hlt");
}

int exceptions_ist_test(void){u64 before=ist_count;__asm__ volatile("int $0x80":::"memory");return ist_count==before+1;}
u64 exceptions_ist_count(void){return ist_count;}
