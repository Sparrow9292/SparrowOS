/* Original bounded user-mode tests with separate address spaces and scalar system calls. */
#include "user.h"
#include "paging.h"
#include "exceptions.h"
#include "memory.h"
#include "scheduler.h"
#include "app.h"
#include "disk.h"
typedef struct {u64 root,ip,stack,pid,previous,probe,next,mode;} RunArgs;
typedef UserFrame CallFrame;
_Static_assert(sizeof(CallFrame)==160,"user interrupt frame");
typedef struct {UserSpace space;u64 marker,status,pid;u32 code_len,data_mem;} Process;
extern const u8 user_program_start[],user_program_end[],user_kernel_fault[],user_kernel_resume[],user_spin_loop[],user_spin_end[];
extern u64 cpu_enter_user(const RunArgs *);
u64 user_saved_rsp,user_saved_cr3;
volatile u64 user_status;
static volatile u64 supervisor_probe=0x53504152524f5705ULL;
static volatile unsigned active;
static unsigned ready,current;
static u64 runs,syscalls,denied,contained,unknown;
static Process p[USER_PROCESS_COUNT];
static u64 next_pid=3,created,reaped,cancelled,live,peak,last_pid,last_exit,cycles;
static int lifecycle_ok,broken;
#define PREEMPT_BUDGET 20u
#define PREEMPT_SLICE 2u
static volatile unsigned preempt_active;
static unsigned preempt_slots[2],preempt_index,preempt_elapsed;
static UserFrame preempt_frames[2];
static u64 preempt_passes,preempt_ticks,preempt_switches,preempt_work[2],preempt_advances[2],preempt_samples[2],preempt_cpu[2];
static int preempt_ok;
volatile unsigned user_background_in_cpu;
static volatile unsigned bg_enabled;
static unsigned bg_slots[2],bg_index,bg_alive[2],bg_entered[2],bg_fault_test;
static UserFrame bg_frames[2];
static u64 bg_root,bg_ticks[2],bg_dispatch[2],bg_work[2],bg_slices[2],bg_faults,bg_passes,bg_main_ticks,bg_kernel_work[2];
static int bg_ok;
static volatile unsigned app_active;
static u64 app_loaded,app_finished,app_rejected,app_bad_pointers,app_timeouts,app_faults,app_last_pid,app_last_status,app_passes,app_ticks;
static int app_ok;
static char app_output[APP_MAX_OUTPUT+1],app_name[16];
extern const u8 app_hello_start[],app_hello_end[],app_calc_start[],app_calc_end[],app_spin_start[],app_spin_end[],app_fault_start[],app_fault_end[];

static PhysStats bg_phys;
static VmStats bg_vm;
static ScheduleStats bg_baseline;

static inline u64 irq_save(void){u64 f;__asm__ volatile("pushfq; pop %0; cli":"=r"(f)::"memory");return f;}
static inline void irq_restore(u64 f){if(f&(1ULL<<9))__asm__ volatile("sti":::"memory");}
int user_init(void){
    usize n=(usize)(user_program_end-user_program_start);
    if(!vm_user_create(&p[0].space,user_program_start,n))return 0;
    if(!vm_user_create(&p[1].space,user_program_start,n)){vm_user_destroy(&p[0].space);return 0;}
    p[0].pid=1;p[1].pid=2;
    if(p[0].space.cr3==p[1].space.cr3||p[0].space.data_phys==p[1].space.data_phys||
       p[0].space.stack_phys==p[1].space.stack_phys||p[0].space.code_phys==p[1].space.code_phys)return 0;
    ready=1;return 1;
}
static int run(unsigned i,u64 marker,unsigned mode){
    if(!ready||active||i>=USER_PROCESS_COUNT||!p[i].pid)return 0;
    u64 observed=0;
    if(!vm_user_read_marker(&p[i].space,&observed)||observed!=p[i].marker)return 0;
    RunArgs a={p[i].space.cr3,USER_CODE,USER_STACK_TOP,p[i].pid,p[i].marker,(u64)&supervisor_probe,marker,mode};
    current=i;user_status=255;active=1;runs++;
    u64 status=cpu_enter_user(&a);active=0;p[i].status=status;
    if(!vm_registers_verify()||!vm_user_read_marker(&p[i].space,&observed))return 0;
    if(mode)return status==(mode==1?134:142)&&observed==p[i].marker;
    if(status||observed!=marker)return 0;
    p[i].marker=marker;return 1;
}
int user_selftest(void){
    if(!ready||bg_enabled)return 0;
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
       f->rip<USER_CODE||f->rip>=USER_CODE+(app_active?p[current].code_len:(u64)(user_program_end-user_program_start))){
        user_status=255;return 1;
    }
    syscalls++;
    if(f->rax==0)f->rax=p[current].pid;
    else if(f->rax==1)f->rax=f->rdi+f->rsi;
    else if(f->rax==2){user_status=f->rdi;return 1;}
    else if(f->rax==3&&app_active){
        u8 buf[APP_MAX_OUTPUT];u64 n=f->rsi;
        if(!n||n>sizeof(buf)){app_bad_pointers++;f->rax=(u64)-22LL;return 0;}
        if(!vm_user_copy_data(&p[current].space,f->rdi,(usize)n,p[current].data_mem,buf)){
            app_bad_pointers++;f->rax=(u64)-14LL;return 0;
        }
        for(usize i=0;i<n;i++)if(buf[i]<32||buf[i]>126){f->rax=(u64)-22LL;return 0;}
        for(usize i=0;i<n;i++)app_output[i]=(char)buf[i];
        app_output[n]=0;f->rax=n;
    }else{unknown++;f->rax=(u64)-38LL;}
    return 0;
}
int user_exception(u64 vector,u64 error,u64*rip,u64 cs,u64 address){
    if(!active||(cs&3)!=3)kernel_exception(vector,error,*rip,address);
    if(!app_active&&vector==14&&error==5&&address==(u64)&supervisor_probe&&*rip==USER_CODE+(u64)(user_kernel_fault-user_program_start)){
        denied++;*rip=USER_CODE+(u64)(user_kernel_resume-user_program_start);return 0;
    }
    contained++;if(app_active)app_faults++;user_status=128+vector;return 1;
}
/* The first two slots are persistent diagnostic address spaces. The remaining
 * six hold separately allocated, finite user jobs with monotonic process IDs.
 * Calls below run with IRQs masked; no arbitrary process executes in this build. */
static unsigned spawn(void){
    if(!ready||broken||active||next_pid==~0ULL)return USER_PROCESS_COUNT;
    for(unsigned i=2;i<USER_PROCESS_COUNT;i++)if(!p[i].pid){
        if(!vm_user_create(&p[i].space,user_program_start,(usize)(user_program_end-user_program_start)))break;
        p[i].pid=next_pid++;created++;live++;if(live>peak)peak=live;
        return i;
    }
    return USER_PROCESS_COUNT;
}
static int reap(unsigned i,int cancel){
    if(i<2||i>=USER_PROCESS_COUNT||!p[i].pid||active||broken)return 0;
    u64 pid=p[i].pid,status=p[i].status;
    if(!vm_user_destroy(&p[i].space)){broken=1;return 0;}
    p[i]=(Process){0};live--;reaped++;if(cancel)cancelled++;
    last_pid=pid;last_exit=cancel?125:status;return 1;
}
static unsigned first_job(void){
    for(unsigned i=2;i<USER_PROCESS_COUNT;i++)if(p[i].pid)return i;
    return USER_PROCESS_COUNT;
}
u64 user_spawn(void){
    u64 irq=irq_save();unsigned i=bg_enabled?USER_PROCESS_COUNT:spawn();u64 pid=i<USER_PROCESS_COUNT?p[i].pid:0;
    irq_restore(irq);return pid;
}
u64 user_run_next(void){
    u64 irq=irq_save();unsigned i=bg_enabled?USER_PROCESS_COUNT:first_job();u64 pid=0;
    if(i<USER_PROCESS_COUNT&&!broken){
        pid=p[i].pid;int ok=run(i,pid^0x5151,0);if(!reap(i,0)||!ok)pid=0;
    }
    irq_restore(irq);return pid;
}
u64 user_stop_next(void){
    u64 irq=irq_save();unsigned i=bg_enabled?USER_PROCESS_COUNT:first_job();u64 pid=i<USER_PROCESS_COUNT?p[i].pid:0;
    if(pid&&!reap(i,1))pid=0;
    irq_restore(irq);return pid;
}
/* Only explicit ready diagnostic user jobs; never PID 1/2 or running
 * background sessions. PID is monotonic, so a stale ID cannot hit a new job. */
int user_stop_pid(u64 pid){
    u64 irq=irq_save();int ok=0;
    if(pid>=3&&!bg_enabled&&!active&&!broken)for(unsigned i=2;i<USER_PROCESS_COUNT;i++)
        if(p[i].pid==pid){ok=reap(i,1);break;}
    irq_restore(irq);return ok;
}
static int same_usage(PhysStats ph,VmStats vm){
    PhysStats now=phys_stats();VmStats v=vm_stats();
    return now.free_pages==ph.free_pages&&now.live_allocations==ph.live_allocations&&v.tables==vm.tables&&v.mapped_pages==vm.mapped_pages;
}
int user_lifecycle_test(void){
    u64 irq=irq_save();int ok=0;
    if(!ready||broken||active||live)goto done;
    PhysStats ph=phys_stats();VmStats vm=vm_stats();
    u64 before=created,old_reaped=reaped,old_cancel=cancelled,old_denied=denied,old_fault=contained;
    u64 a=p[0].marker,b=p[1].marker,previous=0;
    unsigned slots[6];
    for(unsigned j=0;j<6;j++){
        slots[j]=spawn();if(slots[j]>=USER_PROCESS_COUNT)goto cleanup;
        unsigned i=slots[j];
        if(p[i].pid<=previous)goto cleanup;
        previous=p[i].pid;
        for(unsigned k=0;k<j;k++){
            Process *x=&p[i],*y=&p[slots[k]];
            if(x->space.cr3==y->space.cr3||x->space.data_phys==y->space.data_phys||x->space.code_phys==y->space.code_phys||x->space.stack_phys==y->space.stack_phys)goto cleanup;
        }
    }
    if(spawn()!=USER_PROCESS_COUNT||live!=6||phys_stats().live_allocations!=ph.live_allocations+18||vm_stats().tables!=vm.tables+24)goto cleanup;
    unsigned i=slots[2];u64 old_root=p[i].space.cr3;
    if(!run(i,0xdeadbeef,0)||!reap(i,0))goto cleanup;
    unsigned fresh=spawn();
    if(fresh!=i||p[fresh].pid<=previous||p[fresh].space.cr3!=old_root)goto cleanup;
    u64 marker=1;
    if(!vm_user_read_marker(&p[fresh].space,&marker)||marker)goto cleanup;
    /* Non-LIFO release of all jobs; this exercises reuse of table holes. */
    for(unsigned j=0;j<6;j++)if(!reap(slots[(j*5+2)%6],1))goto cleanup;
    if(!same_usage(ph,vm))goto cleanup;
    for(unsigned j=0;j<128;j++){
        unsigned k=spawn();
        if(k>=USER_PROCESS_COUNT||!run(k,j+1,j%3)||!reap(k,0)||!same_usage(ph,vm))goto cleanup;
    }
    if(created-before!=135||reaped-old_reaped!=135||cancelled-old_cancel!=6||denied-old_denied!=44||contained-old_fault!=85)goto cleanup;
    u64 x=0,y=0;
    if(!vm_user_read_marker(&p[0].space,&x)||!vm_user_read_marker(&p[1].space,&y)||x!=a||y!=b)goto cleanup;
    cycles++;ok=1;
cleanup:
    if(!ok&&!broken)for(unsigned j=2;j<USER_PROCESS_COUNT;j++)if(p[j].pid&&!reap(j,1))break;
done:
    lifecycle_ok=ok;irq_restore(irq);return ok;
}
/* A bounded, real CPL3 round-robin session. IRQ0 interrupt gates leave IF=0
 * while kernel code runs. The transition stack is shared only because no
 * interrupt handler or syscall is suspended: the full frame is copied out
 * before CR3 changes. No floating-point/SIMD state is supported yet. */
UserFrame *user_timer_tick(UserFrame *f){
    if(app_active&&active){
        u64 cr3;__asm__ volatile("mov %%cr3,%0":"=r"(cr3));
        if((cr3&0x000ffffffffff000ULL)!=p[current].space.cr3||f->cs!=0x33||f->ss!=0x2b||
           !(f->rflags&0x200)||(f->rflags&0x3000)||f->rsp<USER_STACK||f->rsp>USER_STACK_TOP||
           f->rip<USER_CODE||f->rip>=USER_CODE+p[current].code_len){user_status=254;return 0;}
        if(++app_ticks>=10){user_status=124;app_timeouts++;return 0;}
        return f;
    }
    if(!preempt_active||!active||(f->cs&3)!=3){
        kernel_exception(32,0,f->rip,0);
    }
    unsigned j=preempt_index;
    u64 cr3;__asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    if((cr3&0x000ffffffffff000ULL)!=p[current].space.cr3||current!=preempt_slots[j]||
       f->cs!=0x33||f->ss!=0x2b||!(f->rflags&0x200)||(f->rflags&0x3000)||
       f->rsp<USER_STACK||f->rsp>USER_STACK_TOP||f->rip<USER_CODE||
       f->rip>=USER_CODE+(u64)(user_program_end-user_program_start)){
        user_status=254;return 0;
    }
    preempt_elapsed++;preempt_ticks++;preempt_cpu[j]++;
    u64 lo=USER_CODE+(u64)(user_spin_loop-user_program_start),hi=USER_CODE+(u64)(user_spin_end-user_program_start);
    if(!(preempt_elapsed%PREEMPT_SLICE)&&f->rip>=lo&&f->rip<hi&&f->r8>preempt_samples[j]){
        preempt_samples[j]=f->r8;preempt_advances[j]++;
    }
    preempt_frames[j]=*f;
    if(preempt_elapsed>=PREEMPT_BUDGET){
        user_status=0;return 0; /* timer entry restores the saved CPL0 CR3/stack */
    }
    if(preempt_elapsed%PREEMPT_SLICE)return f;
    j^=1;preempt_index=j;current=preempt_slots[j];
    preempt_switches++;
    u64 root=p[current].space.cr3;
    __asm__ volatile("mov %0,%%cr3"::"r"(root):"memory");
    *f=preempt_frames[j];
    return f;
}
int user_preempt_test(void){
    if(!ready||broken||active||live||!(scheduler_stats().ticks))return 0;
    u64 irq=irq_save();PhysStats ph=phys_stats();VmStats vm=vm_stats();int ok=0;
    unsigned a=spawn(),b=USER_PROCESS_COUNT;
    if(a>=USER_PROCESS_COUNT)goto done;
    b=spawn();if(b>=USER_PROCESS_COUNT)goto done;
    if(p[a].space.cr3==p[b].space.cr3||p[a].space.data_phys==p[b].space.data_phys)goto done;
    u64 old_calls=syscalls,old_fault=contained;
    preempt_slots[0]=a;preempt_slots[1]=b;preempt_index=0;preempt_elapsed=0;
    preempt_ticks=0;preempt_switches=0;
    for(unsigned j=0;j<2;j++){
        preempt_frames[j]=(UserFrame){0};
        preempt_cpu[j]=preempt_work[j]=preempt_advances[j]=preempt_samples[j]=0;
        UserFrame *f=&preempt_frames[j];f->rip=USER_CODE;f->cs=0x33;f->ss=0x2b;f->rflags=0x202;f->rsp=USER_STACK_TOP;
        f->rdi=p[preempt_slots[j]].pid;f->r8=3; /* select non-yielding loop */
    }
    RunArgs args={p[a].space.cr3,USER_CODE,USER_STACK_TOP,p[a].pid,0,0,0,3};
    current=a;user_status=255;active=1;preempt_active=1;runs+=2;
    u64 status=cpu_enter_user(&args);
    preempt_active=0;active=0;
    p[a].status=p[b].status=status==0?124:status; /* stopped by bounded timer, not voluntary EXIT */
    ok=status==0&&vm_registers_verify()&&preempt_ticks==PREEMPT_BUDGET&&
       preempt_switches==9&&preempt_cpu[0]==10&&preempt_cpu[1]==10&&
       preempt_advances[0]>=3&&preempt_advances[1]>=3&&syscalls==old_calls+2&&contained==old_fault;
    ok=vm_user_read_marker(&p[a].space,&preempt_work[0])&&ok;
    ok=vm_user_read_marker(&p[b].space,&preempt_work[1])&&ok;
    ok=ok&&preempt_work[0]>0&&preempt_work[1]>0&&
       preempt_work[0]>=preempt_samples[0]-1&&preempt_work[1]>=preempt_samples[1]-1;
done:
    if(a<USER_PROCESS_COUNT&&!reap(a,0))ok=0;
    if(b<USER_PROCESS_COUNT&&!reap(b,0))ok=0;
    ok=ok&&same_usage(ph,vm);
    preempt_ok=ok;if(ok)preempt_passes++;
    irq_restore(irq);return ok;
}
/* Unified scheduler: background frames live in supervisor-only static memory,
 * kernel task frames live on their original stacks. IRQ/syscall/fault handlers
 * are never suspended; the TSS transition stack can therefore be shared. */
int user_bg_enabled(void){return bg_enabled!=0;}
UserFrame *user_bg_context(unsigned j){
    return bg_enabled&&j<BG_COUNT&&bg_alive[j]?&bg_frames[j]:0;
}
void user_bg_enter(unsigned j){
    if(!user_bg_context(j))kernel_exception(32,0,0,0);
    bg_index=j;current=bg_slots[j];active=1;user_background_in_cpu=1;
    if(!bg_entered[j]){bg_entered[j]=1;runs++;}
    bg_dispatch[j]++;
    u64 root=p[current].space.cr3;
    __asm__ volatile("mov %0,%%cr3"::"r"(root):"memory");
}
void user_bg_leave(int ended){
    if(!user_background_in_cpu)return;
    if(ended){
        p[current].status=user_status;bg_alive[bg_index]=0;bg_faults++;
    }
    __asm__ volatile("mov %0,%%cr3"::"r"(bg_root):"memory");
    user_background_in_cpu=0;active=0;
}
int user_bg_save(unsigned j,UserFrame *f,int boundary){
    if(!bg_enabled||!user_background_in_cpu||j>=BG_COUNT||bg_index!=j||current!=bg_slots[j])kernel_exception(32,0,f->rip,0);
    u64 cr3;__asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    if((cr3&0x000ffffffffff000ULL)!=p[current].space.cr3||f->cs!=0x33||f->ss!=0x2b||
       !(f->rflags&0x200)||(f->rflags&0x3000)||f->rsp<USER_STACK||f->rsp>USER_STACK_TOP||
       f->rip<USER_CODE||f->rip>=USER_CODE+(u64)(user_program_end-user_program_start)){
        user_status=254;user_bg_leave(1);return 0;
    }
    bg_ticks[j]++;bg_frames[j]=*f;
    u64 lo=USER_CODE+(u64)(user_spin_loop-user_program_start),hi=USER_CODE+(u64)(user_spin_end-user_program_start);
    if(boundary&&f->rip>=lo&&f->rip<hi&&f->r8>bg_work[j]){
        bg_work[j]=f->r8;bg_slices[j]++;
    }
    return 1;
}
int user_bg_start(int fault_test){
    u64 irq=irq_save();int ok=0;
    if(!ready||broken||active||live||bg_enabled||!scheduler_stats().ticks)goto done;
    bg_phys=phys_stats();bg_vm=vm_stats();bg_baseline=scheduler_stats();bg_root=bg_vm.root;
    unsigned a=spawn(),b=USER_PROCESS_COUNT;
    if(a>=USER_PROCESS_COUNT)goto done;
    b=spawn();if(b>=USER_PROCESS_COUNT){reap(a,1);goto done;}
    bg_slots[0]=a;bg_slots[1]=b;bg_fault_test=fault_test!=0;
    bg_faults=bg_main_ticks=0;bg_ok=0;
    for(unsigned j=0;j<2;j++){
        bg_alive[j]=1;bg_entered[j]=0;bg_ticks[j]=bg_dispatch[j]=bg_work[j]=bg_slices[j]=bg_kernel_work[j]=0;
        bg_frames[j]=(UserFrame){0};UserFrame *f=&bg_frames[j];
        f->rip=USER_CODE;f->cs=0x33;f->ss=0x2b;f->rflags=0x202;f->rsp=USER_STACK_TOP;
        f->rdi=p[bg_slots[j]].pid;f->r8=(fault_test&&j==0)?4:3;
    }
    bg_enabled=1;ok=1;
done:
    irq_restore(irq);return ok;
}
int user_bg_stop(void){
    u64 irq=irq_save();int ok=0;
    if(!bg_enabled||active||user_background_in_cpu||!vm_registers_verify())goto done;
    bg_enabled=0; /* remove both from scheduler before reclaiming pages */
    ScheduleStats now=scheduler_stats();
    bg_main_ticks=now.task_ticks[0]-bg_baseline.task_ticks[0];
    for(unsigned j=0;j<2;j++)bg_kernel_work[j]=now.work[j]-bg_baseline.work[j];
    ok=bg_main_ticks>0&&bg_kernel_work[0]>0&&bg_kernel_work[1]>0&&bg_slices[1]>=2&&bg_work[1]>0;
    if(bg_fault_test)ok=ok&&bg_faults==1&&!bg_alive[0]&&p[bg_slots[0]].status==134&&bg_alive[1];
    else ok=ok&&!bg_faults&&bg_alive[0]&&bg_alive[1]&&bg_slices[0]>=2&&bg_work[0]>0;
    for(unsigned j=0;j<2;j++){
        u64 marker=0;unsigned i=bg_slots[j];
        if(!vm_user_read_marker(&p[i].space,&marker)||marker<bg_work[j]-!!bg_work[j])ok=0;
        if(bg_alive[j])p[i].status=124;
        if(!reap(i,0))ok=0;
        bg_alive[j]=0;bg_frames[j]=(UserFrame){0};
    }
    ok=ok&&same_usage(bg_phys,bg_vm);
    bg_ok=ok;if(ok)bg_passes++;
done:
    irq_restore(irq);return ok;
}
static void app_set_name(const char *n){
    unsigned i=0;for(;i<sizeof(app_name)-1&&n[i];i++)app_name[i]=n[i];
    for(;i<sizeof(app_name);i++)app_name[i]=0;
}
static void app_catalog(unsigned index,const u8 **file,usize *len,const char **name){
    const u8 *start=0,*end=0;
    switch(index){
    case 0:start=app_hello_start;end=app_hello_end;*name="HELLO.SPX";break;
    case 1:start=app_calc_start;end=app_calc_end;*name="CALC.SPX";break;
    case 2:start=app_spin_start;end=app_spin_end;*name="SPIN.SPX";break;
    case 3:start=app_fault_start;end=app_fault_end;*name="FAULT.SPX";break;
    default:*name="UNKNOWN";break;
    }
    *file=start;*len=start?(usize)(end-start):0;
}
static int app_run_blob(const u8 *file,usize len,const char *name,u64 expected){
    AppImage img;
    if(!app_parse(file,len,&img)){app_rejected++;return 0;}
    if(!ready||broken||active||live||bg_enabled||next_pid==~0ULL)return 0;
    unsigned i=2;PhysStats ph=phys_stats();VmStats vm=vm_stats();
    if(!vm_user_create_image(&p[i].space,img.code,img.code_len,img.data,img.data_len))return 0;
    p[i].pid=next_pid++;p[i].code_len=img.code_len;p[i].data_mem=img.data_mem;
    created++;live++;if(live>peak)peak=live;
    app_loaded++;app_last_pid=p[i].pid;app_set_name(name);
    for(unsigned j=0;j<sizeof(app_output);j++)app_output[j]=0;
    app_ticks=0;RunArgs a={p[i].space.cr3,USER_CODE+img.entry,USER_STACK_TOP,p[i].pid,0,0,0,5};
    current=i;active=1;app_active=1;runs++;user_status=255;
    u64 status=cpu_enter_user(&a);app_active=0;active=0;
    p[i].status=status;app_last_status=status;
    int ok=status==expected&&vm_registers_verify();
    if(!reap(i,0))ok=0;else app_finished++;
    return ok&&same_usage(ph,vm);
}
static int output_is(const char*s){
    unsigned i=0;for(;s[i]&&i<APP_MAX_OUTPUT;i++)if(app_output[i]!=s[i])return 0;
    return app_output[i]==s[i];
}
int user_app_launch(unsigned index){
    if(index>3||!scheduler_stats().ticks)return 0;
    u64 irq=irq_save();const u8 *file;usize len;const char *name;
    app_catalog(index,&file,&len,&name);
    u64 bad=app_bad_pointers,fault=app_faults,timeout=app_timeouts;
    int ok=app_run_blob(file,len,name,index==2?124:index==3?134:0);
    if(index==0)ok=ok&&output_is("HELLO FROM SPARROW APP");
    if(index==1)ok=ok&&output_is("CALC RESULT: 42")&&app_bad_pointers==bad+3;
    if(index==2)ok=ok&&app_timeouts==timeout+1&&app_ticks==10;
    if(index==3)ok=ok&&app_faults==fault+1;
    irq_restore(irq);return ok;
}
int user_app_disk(const u8 *file,usize length,unsigned transport){
    if(!scheduler_stats().ticks)return 0;
    u64 irq=irq_save();
    int ok=app_run_blob(file,length,transport==DISK_USB?"USBAPP.SPX":transport==DISK_NVME?"NVMEAPP.SPX":"DISKAPP.SPX",0)&&output_is(transport==DISK_USB?"LOADED FROM USB MEDIA":transport==DISK_NVME?"LOADED FROM NVME SSD":"LOADED FROM SATA DISK");
    irq_restore(irq);return ok;
}
/* Only called after kernel compiler output matches a fresh compilation.
 * Check actual exit value and ensure it was neither timeout nor fault. */
int user_app_compiled(const u8 *file,usize length,const char *name,u32 expected){
    if(!name||!scheduler_stats().ticks)return 0;
    u64 irq=irq_save(),fault=app_faults,timeout=app_timeouts,bad=app_bad_pointers;
    int ok=app_run_blob(file,length,name,expected)&&app_faults==fault&&app_timeouts==timeout&&app_bad_pointers==bad;
    irq_restore(irq);return ok;
}
/* Real in-kernel format rejection tests before any allocation or execution. */
int user_app_selftest(void){
    if(!ready||active||live||bg_enabled)return 0;
    u64 irq=irq_save(),rejected=app_rejected,loaded=app_loaded,finished=app_finished;
    PhysStats ph=phys_stats();VmStats vm=vm_stats();const u8 *file;usize len;const char *name;
    app_catalog(0,&file,&len,&name);
    u8 copy[256];if(len+1>sizeof(copy)){irq_restore(irq);return 0;}
    unsigned offsets[]={0,4,6,8,12,16,20,24,28,32};
    int ok=1;
    for(unsigned k=0;k<sizeof(offsets)/sizeof(offsets[0]);k++){
        for(usize j=0;j<len;j++)copy[j]=file[j];
        unsigned at=offsets[k];
        if(at==20)copy[22]=0xff;else copy[at]^=at==24?0x80:at==16?0x80:0xff;
        AppImage bad;
        if(app_parse(copy,len,&bad)){ok=0;continue;}
        if(app_run_blob(copy,len,"BAD",0)||!same_usage(ph,vm))ok=0;
    }
    if(app_run_blob(file,len-1,"SHORT",0))ok=0;
    for(usize j=0;j<len;j++)copy[j]=file[j];
    copy[len]=0;
    if(app_run_blob(copy,len+1,"EXTRA",0))ok=0;
    ok=ok&&app_rejected==rejected+12&&app_loaded==loaded&&same_usage(ph,vm);
    irq_restore(irq);
    /* Run independent binaries; timeout and fault must not interrupt next app. */
    ok=ok&&user_app_launch(2)&&user_app_launch(3)&&user_app_launch(0)&&user_app_launch(1);
    irq=irq_save();ok=ok&&app_loaded==loaded+4&&app_finished==finished+4&&same_usage(ph,vm);
    app_ok=ok;if(ok)app_passes++;
    irq_restore(irq);return ok;
}
AppStats user_app_stats(void){
    u64 irq=irq_save();AppStats s={0};
    s.loaded=app_loaded;s.finished=app_finished;s.rejected=app_rejected;s.bad_pointers=app_bad_pointers;
    s.timeouts=app_timeouts;s.faults=app_faults;s.last_pid=app_last_pid;s.last_status=app_last_status;s.test_passes=app_passes;s.last_ticks=app_ticks;s.ok=app_ok;
    for(unsigned i=0;i<sizeof(s.output);i++)s.output[i]=app_output[i];
    for(unsigned i=0;i<sizeof(s.name);i++)s.name[i]=app_name[i];
    irq_restore(irq);return s;
}
UserStats user_stats(void){
    u64 irq=irq_save();UserStats s={0};
    s.runs=runs;s.syscalls=syscalls;s.denied_reads=denied;s.contained_faults=contained;s.unknown_calls=unknown;s.ready=ready;
    for(unsigned i=0;i<2;i++){s.markers[i]=p[i].marker;s.roots[i]=p[i].space.cr3;s.last_status[i]=p[i].status;}
    s.created=created;s.reaped=reaped;s.cancelled=cancelled;s.live=live;s.peak=peak;s.last_pid=last_pid;s.last_exit=last_exit;s.cycles=cycles;s.lifecycle_ok=lifecycle_ok;
    for(unsigned i=2;i<USER_PROCESS_COUNT;i++)s.pid[i-2]=p[i].pid;
    s.preempt_passes=preempt_passes;s.preempt_ticks=preempt_ticks;s.preempt_switches=preempt_switches;s.preempt_ok=preempt_ok;
    for(unsigned j=0;j<2;j++){s.preempt_work[j]=preempt_work[j];s.preempt_advances[j]=preempt_advances[j];}
    s.bg_enabled=bg_enabled;s.bg_ok=bg_ok;s.bg_faults=bg_faults;s.bg_passes=bg_passes;s.bg_main_ticks=bg_main_ticks;
    for(unsigned j=0;j<2;j++){s.bg_alive[j]=bg_alive[j];s.bg_ticks[j]=bg_ticks[j];s.bg_dispatch[j]=bg_dispatch[j];s.bg_work[j]=bg_work[j];s.bg_slices[j]=bg_slices[j];s.bg_kernel_work[j]=bg_kernel_work[j];}
    irq_restore(irq);return s;
}
