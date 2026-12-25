#ifndef SPARROW_DISK_H
#define SPARROW_DISK_H
#include "boot.h"
#define DISK_MAX 4
#define BLOCK_BYTES 512u
typedef struct {u64 sectors,reads,errors;unsigned port,rotation,ready;char model[41];} DiskInfo;
unsigned disk_init(void);
unsigned disk_count(void);
DiskInfo disk_info(unsigned index);
int disk_read(unsigned index,u64 lba,u8 out[BLOCK_BYTES]);
#endif
