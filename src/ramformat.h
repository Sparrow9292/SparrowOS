#ifndef SPARROW_RAMFORMAT_H
#define SPARROW_RAMFORMAT_H
#include "fat.h"
/* The only writable storage is an isolated volatile test object.
 * No external device or caller-supplied LBA can be a write destination. */
#define RAM_SECTORS 135168u
enum {RAM_IDLE,RAM_PLANNED,RAM_FORMATTED,RAM_CANCELLED,RAM_FAILED};
typedef struct {unsigned state,generation,sample,index;int mounted;} RamStatus;
RamStatus ram_status(void);
int ram_plan(void);
int ram_cancel(void);
int ram_confirm(void);
int ram_seed(void);
int ram_verify_sample(void);
#endif
