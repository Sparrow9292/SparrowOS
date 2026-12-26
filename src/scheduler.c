/* Original single-core timer and round-robin scheduler. Legacy PIC + PIT only. */
#include "scheduler.h"
#include "user.h"
#include "exceptions.h"
#define SLICE 2u
#define STACK_BYTES 32768
#define PIT_DIVISOR 11932u
typedef struct {u8 guard[4096];u8 stack[STACK_BYTES];} WorkerStack;
static WorkerStack stacks[WORKER_COUNT] __attribute__((aligned(4096)));
/* timer_entry.S push order, then hardware 64-bit interrupt frame. */
typedef UserFrame Context;
_Static_assert(sizeof(Context)==160,"timer context size");
volatile u64 worker_counts[WORKER_COUNT],worker_errors[WORKER_COUNT];
extern const char task_worker_entry[];
static Context *contexts[TASK_COUNT];
static volatile u64 ticks,switches,task_ticks[TASK_COUNT],dispatches[TASK_COUNT];
static volatile unsigned current,workers_enabled,started,slice;
static inline void out(u16 p,u8 v){__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p));}
static inline u8 in(u16 p){u8 v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p));return v;}
static inline void waitio(void){out(0x80,0);}
static inline void pic(u16 port,u8 val){out(port,val);waitio();}
static inline u64 irq_save(void){u64 f;__asm__ volatile("pushfq; pop %0; cli":"=r"(f)::"memory");return f;}
static inline void irq_restore(u64 f){if(f&(1ULL<<9))__asm__ volatile("sti":::"memory");}
static inline u64 rdtsc(void){u32 a,d;__asm__ volatile("rdtsc":"=a"(a),"=d"(d));return ((u64)d<<32)|a;}
u64 scheduler_guard_address(unsigned i){return i<WORKER_COUNT?(u64)stacks[i].guard:0;}
void scheduler_init(void){
    started=0;current=0;workers_enabled=0;slice=0;ticks=0;switches=0;
    for(unsigned i=0;i<TASK_COUNT;i++){contexts[i]=0;task_ticks[i]=0;dispatches[i]=0;}
    dispatches[0]=1;
    for(unsigned i=0;i<WORKER_COUNT;i++){
        worker_counts[i]=0;worker_errors[i]=0;
        u64 top=(u64)(stacks[i].stack+STACK_BYTES);
        Context *c=(Context*)(top-sizeof(Context));
        u64 *q=(u64*)c;for(unsigned j=0;j<sizeof(*c)/sizeof(u64);j++)q[j]=0;
        c->rdi=i;c->rip=(u64)task_worker_entry;c->cs=8;c->ss=16;c->rflags=0x202;c->rsp=top;
        contexts[i+1]=c;
    }
}
void scheduler_start(void){
    /* All other legacy interrupts stay masked; PS/2 and UART remain polled. */
    pic(0x21,0xff);pic(0xa1,0xff);
    pic(0x20,0x11);pic(0xa0,0x11);
    pic(0x21,0x20);pic(0xa1,0x28);
    pic(0x21,4);pic(0xa1,2);
    pic(0x21,1);pic(0xa1,1);
    pic(0x21,0xff);pic(0xa1,0xff);
    /* PIT channel 0, low/high divisor, rate generator (approximately 100 Hz). */
    out(0x43,0x34);out(0x40,(u8)PIT_DIVISOR);out(0x40,(u8)(PIT_DIVISOR>>8));
    started=1;pic(0x21,0xfe);
    __asm__ volatile("sti":::"memory");
}
/* An interrupt gate has already disabled maskable IRQs. Save and return complete frames. */
static Context *runnable(unsigned n){
    if(n<TASK_COUNT)return n==0||workers_enabled?contexts[n]:0;
    return user_bg_context(n-TASK_COUNT);
}
/* User faults / exits reach here from a non-IRQ exception or syscall gate. */
Context *scheduler_user_exit(void){
    if(current<TASK_COUNT||!contexts[0])kernel_exception(32,0,0,0);
    user_bg_leave(1);current=0;slice=0;switches++;dispatches[0]++;
    return contexts[0];
}
Context *scheduler_tick(Context *frame){
    if(!started){out(0x20,0x20);return frame;}
    ticks++;
    if(current<TASK_COUNT&&(frame->cs&3)==3){
        /* Dedicated 0.7 bounded diagnostic session. */
        task_ticks[current]++;
        Context *next=user_timer_tick(frame);out(0x20,0x20);return next;
    }
    int boundary=++slice>=SLICE;
    if(current<TASK_COUNT){
        if((frame->cs&3)!=0)kernel_exception(32,0,frame->rip,0);
        task_ticks[current]++;contexts[current]=frame;
    }else{
        if((frame->cs&3)!=3)kernel_exception(32,0,frame->rip,0);
        if(!user_bg_save(current-TASK_COUNT,frame,boundary))boundary=1;
    }
    if(boundary){
        slice=0;
        unsigned next=current;
        for(unsigned n=0;n<TASK_COUNT+BG_COUNT;n++){
            next=(next+1)%(TASK_COUNT+BG_COUNT);
            if(runnable(next))break;
        }
        if(next!=current){
            if(current>=TASK_COUNT)user_bg_leave(0);
            current=next;switches++;
            if(current<TASK_COUNT)dispatches[current]++;
            else user_bg_enter(current-TASK_COUNT);
        }
    }
    Context *next=runnable(current);
    if(!next)kernel_exception(32,0,frame->rip,0);
    out(0x20,0x20);return next;
}
void scheduler_spurious(unsigned v){
    if(v==39){out(0x20,0x0b);if(in(0x20)&0x80)out(0x20,0x20);}
    else if(v==47){out(0xa0,0x0b);if(in(0xa0)&0x80)out(0xa0,0x20);out(0x20,0x20);}
}
ScheduleStats scheduler_stats(void){
    ScheduleStats s;u64 f=irq_save();
    s.ticks=ticks;s.switches=switches;s.running=current;s.enabled=workers_enabled;s.faults=0;
    for(unsigned i=0;i<TASK_COUNT;i++){s.task_ticks[i]=task_ticks[i];s.dispatches[i]=dispatches[i];}
    for(unsigned i=0;i<WORKER_COUNT;i++){s.work[i]=worker_counts[i];s.faults+=(unsigned)worker_errors[i];}
    irq_restore(f);return s;
}
void scheduler_workers(int enabled){
    u64 f=irq_save();workers_enabled=enabled?1u:0u;irq_restore(f);
}
/* Bounded wait: if PIT does not work, do not hang forever during a boot test. */
static int wait_ticks(u64 target){
    u64 start=rdtsc();u64 i=0;
    while(ticks<target){
        if(rdtsc()-start>12000000000ULL||++i>100000000ULL)return 0;
        __asm__ volatile("pause");
    }
    return 1;
}
int scheduler_selftest(void){
    if(!started||user_bg_enabled())return 0;
    ScheduleStats before=scheduler_stats();unsigned restore=before.enabled;
    scheduler_workers(1);
    if(!wait_ticks(before.ticks+18)){scheduler_workers(restore);return 0;}
    ScheduleStats after=scheduler_stats();
    int ok=after.ticks>=before.ticks+18&&after.switches>before.switches&&
       after.task_ticks[0]>before.task_ticks[0]&&after.task_ticks[1]>before.task_ticks[1]&&after.task_ticks[2]>before.task_ticks[2]&&
       after.work[0]>before.work[0]&&after.work[1]>before.work[1]&&!after.faults;
    scheduler_workers(0);
    ScheduleStats paused=scheduler_stats();
    if(!wait_ticks(paused.ticks+6)){scheduler_workers(restore);return 0;}
    ScheduleStats stopped=scheduler_stats();
    ok=ok&&stopped.ticks>=paused.ticks+6&&stopped.work[0]==paused.work[0]&&stopped.work[1]==paused.work[1]&&
       stopped.switches==paused.switches;
    scheduler_workers(1);
    if(!wait_ticks(stopped.ticks+12)){scheduler_workers(restore);return 0;}
    ScheduleStats resumed=scheduler_stats();
    ok=ok&&resumed.work[0]>stopped.work[0]&&resumed.work[1]>stopped.work[1]&&!resumed.faults;
    scheduler_workers(restore);
    return ok;
}
