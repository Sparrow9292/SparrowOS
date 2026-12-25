#include "../src/ramformat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned external_reads;
static int external(unsigned unit,u64 lba,u8 out[512]){(void)unit;(void)lba;external_reads++;memset(out,0xa5,512);return 1;}
unsigned sata_init(void){DiskInfo d={.sectors=RAM_SECTORS,.ready=1,.transport=DISK_SATA,.model="EXTERNAL MOCK"};assert(disk_register(&d,0,external));return 1;}
unsigned nvme_init(void){return 0;}
unsigned usb_init(void){return 0;}
static unsigned r32(const u8*b){return b[0]|(unsigned)b[1]<<8|(unsigned)b[2]<<16|(unsigned)b[3]<<24;}
static unsigned crc(unsigned c,const u8*b,unsigned n){for(unsigned i=0;i<n;i++){c^=b[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}return c;}
int main(void){
    assert(disk_init()==1&&!ram_confirm()&&!ram_seed()&&!ram_cancel());
    assert(ram_plan()&&ram_status().state==RAM_PLANNED&&disk_count()==2&&!ram_seed()&&ram_cancel()&&!ram_confirm());
    assert(ram_plan()&&ram_confirm()&&ram_status().generation==1&&ram_status().mounted&&!ram_confirm());
    unsigned i=ram_status().index; assert(i==1&&disk_info(i).transport==DISK_RAM&&!external_reads);
    u8 b[512],v[512];unsigned c=~0u;FatVolume f;FatFile files[FAT_LIST_LIMIT];
    assert(fat_mount(i,&f)&&fat_list(&f,files)==0);
    for(unsigned k=0;k<32;k++){
        assert(disk_read(i,2+k,b)&&disk_read(i,RAM_SECTORS-33+k,v)&&!memcmp(b,v,512));c=crc(c,b,512);
    }
    assert(disk_read(i,1,b)&&r32(b+88)==~c);
    assert(disk_read(i,RAM_SECTORS-1,b)&&r32(b+88)==~c);
    unsigned h=r32(b+16);memset(b+16,0,4);assert(~crc(~0u,b,92)==h);
    for(unsigned k=0;k<f.fatsz;k++){
        assert(disk_read(i,f.fat+k,b)&&disk_read(i,f.fat+f.fatsz+k,v)&&!memcmp(b,v,512));
        if(k)for(unsigned j=0;j<512;j++)assert(!b[j]);
    }
    assert(ram_seed()&&ram_verify_sample()&&!ram_seed()&&fat_list(&f,files)==1&&!strcmp(files[0].name,"SAMPLE.TXT"));
    assert(ram_plan()&&ram_cancel()&&ram_verify_sample()&&!ram_confirm());
    assert(ram_plan()&&ram_confirm()&&ram_status().generation==2&&!ram_verify_sample());
    assert(fat_mount(i,&f)&&fat_list(&f,files)==0&&disk_read(i,f.data+1,b));
    for(unsigned j=0;j<512;j++)assert(!b[j]);
    assert(!disk_read(i,RAM_SECTORS,b)&&!external_reads);
    puts("PASS: explicit plan/confirm, cancellation, repeat format, GPT CRC/backup, mirrored FAT, sample write/read/erase, no external I/O");
}
