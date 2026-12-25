#include "../src/disk.h"
#include <assert.h>
#include <stdio.h>
static unsigned calls[2];
static int fake_read(unsigned unit,u64 L,u8 out[BLOCK_BYTES]){
    assert(unit<2);calls[unit]++;if(L==3)return 0;
    for(unsigned i=0;i<BLOCK_BYTES;i++)out[i]=(u8)(i+unit+L);
    return 1;
}
unsigned sata_init(void){DiskInfo d={.sectors=10,.port=0,.ready=1,.rotation=7200,.transport=DISK_SATA,.model="MOCK SATA"};assert(disk_register(&d,0,fake_read));assert(!disk_register(&d,0,fake_read));return 1;}
unsigned nvme_init(void){DiskInfo d={.sectors=8,.port=1,.ready=1,.rotation=1,.transport=DISK_NVME,.model="MOCK NVME"};assert(disk_register(&d,1,fake_read));return 1;}
unsigned usb_init(void){return 0;}
int main(void){
    u8 b[512];assert(disk_init()==2&&disk_init()==2&&disk_count()==2);
    assert(disk_info(0).transport==DISK_SATA&&disk_info(1).transport==DISK_NVME);
    assert(!disk_read(2,0,b)&&!disk_read(0,10,b)&&!disk_read(1,8,b)&&!disk_read(1,0,0)&&!calls[0]&&!calls[1]);
    assert(disk_read(0,1,b)&&b[0]==1&&disk_info(0).reads==1);
    assert(disk_read(1,1,b)&&b[0]==2&&disk_info(1).reads==1);
    assert(!disk_read(1,3,b)&&!disk_info(1).ready&&disk_info(1).errors==1);
    assert(!disk_read(1,2,b)&&calls[1]==2&&disk_read(0,2,b));
    assert(!disk_register(0,0,fake_read));
    puts("PASS: common registration, duplicate rejection, transport dispatch, bounds, isolated failed device, counters");
}
