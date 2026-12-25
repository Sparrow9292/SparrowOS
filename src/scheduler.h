#ifndef SPARROW_SCHEDULER_H
#define SPARROW_SCHEDULER_H
#include "boot.h"
#define TASK_COUNT 3
#define WORKER_COUNT 2
typedef struct {
    u64 ticks,switches,task_ticks[TASK_COUNT],dispatches[TASK_COUNT],work[WORKER_COUNT];
    unsigned running,faults,enabled;
} ScheduleStats;
u64 scheduler_guard_address(unsigned index);
void scheduler_init(void);
void scheduler_start(void);
ScheduleStats scheduler_stats(void);
void scheduler_workers(int enabled);
int scheduler_selftest(void);
void scheduler_spurious(unsigned vector);
#endif
