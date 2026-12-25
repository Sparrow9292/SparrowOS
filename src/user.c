/* Original bounded user-mode tests with separate address spaces and scalar system calls. */
#include "user.h"
#include "paging.h"
#include "exceptions.h"
typedef struct {u64 root,ip,stack,pid,previous,probe,next,mode;} RunArgs;
typedef struct {u64 r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax,rip,cs,rflags,rsp,ss;} CallFrame;
_Static_assert(sizeof(CallFrame)==160,"user interrupt frame");
typedef struct {UserSpace space;u64 marker,status;} Process;
extern const u8 user_program_start[],user_program_end[],user_kernel_fault[],user_kernel_resume[];
extern u64 cpu_enter_user(const RunArgs *);
u64 user_saved_rsp,user_saved_cr3;
volatile u64 user_status;
static volatile u64 supervisor_probe=0x53504152524f5705ULL;
static volatile unsigned active;
static unsigned ready,current;
static u64 runs,syscalls,denied,contained,unknown;
static Process p[2];
static inline u64 irq_save(void){u64 f;__asm__ volatile("pushfq; pop %0; cli":"=r"(f)::"memory");return f;}
static inline void irq_restore(u64 f){if(f&(1ULL<<9))__asm__ volatile("sti":::"memory");}
int user_init(void){
    usize n=(usize)(user_program_end-user_program_start);
    if(!vm_user_create(&p[0].space,user_program_start,n)||!vm_user_create(&p[1].space,user_program_start,n))return 0;
    if(p[0].space.cr3==p[1].space.cr3||p[0].space.data_phys==p[1].space.data_phys||
       p[0].space.stack_phys==p[1].space.stack_phys||p[0].space.code_phys==p[1].space.code_phys)return 0;
    ready=1;return 1;
}
static int run(unsigned i,u64 marker,unsigned mode){
    if(!ready||active||i>=2)return 0;
    u64 observed=0;
    if(!vm_user_read_marker(&p[i].space,&observed)||observed!=p[i].marker)return 0;
    RunArgs a={p[i].space.cr3,USER_CODE,USER_STACK_TOP,i+1,p[i].marker,(u64)&supervisor_probe,marker,mode};
    current=i;user_status=255;active=1;runs++;
    u64 status=cpu_enter_user(&a);active=0;p[i].status=status;
    if(!vm_registers_verify()||!vm_user_read_marker(&p[i].space,&observed))return 0;
    if(mode)return status==(mode==1?134:142)&&observed==p[i].marker;
    if(status||observed!=marker)return 0;
    p[i].marker=marker;return 1;
}
int user_selftest(void){
    if(!ready)return 0;
    u64 irq=irq_save(),d=denied,c=contained,s=syscalls,u=unknown;
    u64 a=p[0].marker+0x101,b=p[1].marker+0x201;
    int ok=run(0,a,0)&&run(1,b,0)&&run(0,a,1)&&run(0,a,2)&&run(1,b+0x201,0);
    u64 x=0,y=0;
    ok=ok&&vm_user_read_marker(&p[0].space,&x)&&vm_user_read_marker(&p[1].space,&y)&&x==a&&y==b+0x201&&x!=y;
    ok=ok&&denied==d+3&&contained==c+2&&syscalls==s+14&&unknown==u+3&&supervisor_probe==0x53504152524f5705ULL;
    irq_restore(irq);
    return ok;
}
int user_syscall_dispatch(CallFrame*f){
    if(!active||(f->cs&3)!=3){f->rax=(u64)-38LL;return 0;}
    u64 cr3;__asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    if((cr3&0x000ffffffffff000ULL)!=p[current].space.cr3||f->cs!=0x33||f->ss!=0x2b||
       (f->rflags&0x3000)||f->rsp<USER_STACK||f->rsp>USER_STACK_TOP||
       f->rip<USER_CODE||f->rip>=USER_CODE+(u64)(user_program_end-user_program_start)){
        user_status=255;return 1;
    }
    syscalls++;
    if(f->rax==0)f->rax=current+1;
    else if(f->rax==1)f->rax=f->rdi+f->rsi;
    else if(f->rax==2){user_status=f->rdi;return 1;}
    else{unknown++;f->rax=(u64)-38LL;}
    return 0;
}
int user_exception(u64 vector,u64 error,u64*rip,u64 cs,u64 address){
    if(!active||(cs&3)!=3)kernel_exception(vector,error,*rip,address);
    if(vector==14&&error==5&&address==(u64)&supervisor_probe&&*rip==USER_CODE+(u64)(user_kernel_fault-user_program_start)){
        denied++;*rip=USER_CODE+(u64)(user_kernel_resume-user_program_start);return 0;
    }
    contained++;user_status=128+vector;return 1;
}
UserStats user_stats(void){
    UserStats s={runs,syscalls,denied,contained,unknown,{p[0].marker,p[1].marker},{p[0].space.cr3,p[1].space.cr3},{p[0].status,p[1].status},(int)ready};
    return s;
}
