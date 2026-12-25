#ifndef SPARROW_USER_H
#define SPARROW_USER_H
#include "boot.h"
#define USER_PROCESS_COUNT 2
typedef struct {u64 runs,syscalls,denied_reads,contained_faults,unknown_calls,markers[2],roots[2],last_status[2];int ready;} UserStats;
int user_init(void);
int user_selftest(void);
UserStats user_stats(void);
/* Return 1 to terminate a user process, 0 to resume only an expected probe. */
int user_exception(u64 vector,u64 error,u64 *rip,u64 cs,u64 address);
#endif
