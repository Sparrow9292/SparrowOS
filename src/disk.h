#ifndef SPARROW_DISK_H
#define SPARROW_DISK_H
#include "boot.h"
#define DISK_MAX 5
#define BLOCK_BYTES 512u
enum {DISK_SATA=1,DISK_NVME=2,DISK_USB=3,DISK_RAM=4};
typedef struct {u64 sectors,reads,errors;unsigned port,rotation,ready,transport;char model[41];} DiskInfo;
typedef int (*BlockRead)(unsigned unit,u64 lba,u8 out[BLOCK_BYTES]);
int disk_register(const DiskInfo *info,unsigned unit,BlockRead read);
unsigned disk_init(void);
unsigned disk_count(void);
DiskInfo disk_info(unsigned index);
int disk_read(unsigned index,u64 lba,u8 out[BLOCK_BYTES]);
unsigned sata_init(void);
unsigned nvme_init(void);
unsigned usb_init(void);
#endif
