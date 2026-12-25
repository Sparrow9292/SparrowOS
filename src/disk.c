/* Original read-only block registry. Filesystems see logical 512-byte sectors;
 * SATA and NVMe supply their own transport-specific read callbacks. */
#include "disk.h"
typedef struct {DiskInfo info;unsigned unit;BlockRead read;} BlockDevice;
static BlockDevice devices[DISK_MAX];
static unsigned count,initialized;
int disk_register(const DiskInfo*info,unsigned unit,BlockRead read){
    if(!info||!read||!info->sectors||!info->ready||count>=DISK_MAX||!info->model[0]||
       (info->transport!=DISK_SATA&&info->transport!=DISK_NVME&&info->transport!=DISK_USB&&info->transport!=DISK_RAM))return 0;
    for(unsigned i=0;i<count;i++)if(devices[i].info.transport==info->transport&&devices[i].unit==unit)return 0;
    devices[count]=(BlockDevice){*info,unit,read};
    devices[count].info.reads=devices[count].info.errors=0;devices[count].info.model[40]=0;
    count++;return 1;
}
unsigned disk_init(void){
    if(!initialized){initialized=1;sata_init();nvme_init();usb_init();}
    return count;
}
unsigned disk_count(void){return count;}
DiskInfo disk_info(unsigned i){return i<count?devices[i].info:(DiskInfo){0};}
int disk_read(unsigned i,u64 lba,u8 out[BLOCK_BYTES]){
    if(i>=count||!out||!devices[i].info.ready||lba>=devices[i].info.sectors)return 0;
    BlockDevice*d=&devices[i];
    if(!d->read(d->unit,lba,out)){d->info.errors++;d->info.ready=0;return 0;}
    d->info.reads++;return 1;
}
