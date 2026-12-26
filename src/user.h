#ifndef SPARROW_USER_H
#define SPARROW_USER_H
#include "boot.h"
#define USER_PROCESS_COUNT 8
/* Shared full integer hardware frame used by IRQ0 and INT 81. */
typedef struct {u64 r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax,rip,cs,rflags,rsp,ss;} UserFrame;
typedef struct {u64 runs,syscalls,denied_reads,contained_faults,unknown_calls,markers[2],roots[2],last_status[2];int ready;u64 created,reaped,cancelled,live,peak,last_pid,last_exit,pid[6],cycles;int lifecycle_ok;u64 preempt_passes,preempt_ticks,preempt_switches,preempt_work[2],preempt_advances[2];int preempt_ok;u64 bg_ticks[2],bg_dispatch[2],bg_work[2],bg_slices[2],bg_faults,bg_passes,bg_main_ticks,bg_kernel_work[2];int bg_enabled,bg_ok,bg_alive[2];} UserStats;
int user_init(void);
int user_selftest(void);
int user_lifecycle_test(void);
int user_preempt_test(void);
/* Called by IRQ0 with CPL3 interrupted; 0 means return to saved kernel context. */
UserFrame *user_timer_tick(UserFrame *frame);
#define BG_COUNT 2u
int user_bg_start(int fault_test);
int user_bg_stop(void);
int user_bg_enabled(void);
UserFrame *user_bg_context(unsigned index);
void user_bg_enter(unsigned index);
void user_bg_leave(int ended);
int user_bg_save(unsigned index,UserFrame *frame,int slice_boundary);
extern volatile unsigned user_background_in_cpu;
u64 user_spawn(void);
u64 user_run_next(void);
u64 user_stop_next(void);
int user_stop_pid(u64 pid);
UserStats user_stats(void);
typedef struct {u64 loaded,finished,rejected,bad_pointers,timeouts,faults,last_pid,last_status,test_passes,last_ticks;int ok;char output[65],name[16];} AppStats;
int user_app_launch(unsigned index);
int user_app_disk(const u8 *file,usize length,unsigned transport);
int user_app_compiled(const u8 *file,usize length,const char *name,u32 expected);
int user_app_selftest(void);
AppStats user_app_stats(void);
/* Return 1 to terminate a user process, 0 to resume only an expected probe. */
int user_exception(u64 vector,u64 error,u64 *rip,u64 cs,u64 address);
#endif
