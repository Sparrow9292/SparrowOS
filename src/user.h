#ifndef SPARROW_USER_H
#define SPARROW_USER_H
#include "boot.h"
#define USER_PROCESS_COUNT 8
typedef struct {u64 runs,syscalls,denied_reads,contained_faults,unknown_calls,markers[2],roots[2],last_status[2];int ready;u64 created,reaped,cancelled,live,peak,last_pid,last_exit,pid[6],cycles;int lifecycle_ok;} UserStats;
int user_init(void);
int user_selftest(void);
int user_lifecycle_test(void);
u64 user_spawn(void);
u64 user_run_next(void);
u64 user_stop_next(void);
UserStats user_stats(void);
/* Return 1 to terminate a user process, 0 to resume only an expected probe. */
int user_exception(u64 vector,u64 error,u64 *rip,u64 cs,u64 address);
#endif
