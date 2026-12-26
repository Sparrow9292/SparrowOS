#include "../src/archive.h"
#include "../src/settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static u8 disk[2][ARCHIVE_SECTORS][512];static int available=1,fail_after=-1;static unsigned writes;
int sata_settings_open(void){return available;}
int sata_archive_read(unsigned b,unsigned s,u8 out[512]){if(!available||b>1||s>=ARCHIVE_SECTORS)return 0;memcpy(out,disk[b][s],512);return 1;}
int sata_archive_write(unsigned b,unsigned s,const u8 in[512]){if(!available||b>1||s>=ARCHIVE_SECTORS||fail_after==0)return 0;if(fail_after>0)fail_after--;memcpy(disk[b][s],in,512);writes++;return 1;}
unsigned sata_init(void){return 0;}
unsigned nvme_init(void){return 0;}
unsigned usb_init(void){return 0;}
static void wipe(void){assert(ram_plan()&&ram_confirm());}
int main(void){
    u8 p[4096],out[4096];usize n;for(unsigned i=0;i<4096;i++)p[i]=(u8)(i*11);
    disk_init();available=0;archive_init();assert(archive_status().state==ARCHIVE_OFF&&!archive_restore()&&!archive_save());
    available=1;archive_init();assert(archive_status().state==ARCHIVE_EMPTY&&!archive_save());
    wipe();assert(ram_file_write("FULL.BIN",p,4096,0)&&ram_file_write("ZERO.TXT",0,0,0));
    assert(archive_save()&&archive_status().sequence==1&&archive_status().count==2);
    assert(!archive_restore());wipe();archive_init();
    assert(archive_restore()&&ram_file_read("FULL.BIN",out,sizeof(out),&n)&&n==sizeof(p)&&!memcmp(p,out,n));
    assert(ram_file_read("ZERO.TXT",out,sizeof(out),&n)&&n==0);
    assert(ram_file_write("FULL.BIN",(const u8*)"new",3,1)&&archive_save()&&archive_status().sequence==2);
    wipe();archive_init();assert(archive_restore()&&ram_file_read("FULL.BIN",out,sizeof(out),&n)&&n==3&&!memcmp(out,"new",3));
    assert(ram_file_write("FULL.BIN",(const u8*)"lost",4,1));fail_after=8;assert(!archive_save()&&archive_status().state==ARCHIVE_INVALID);fail_after=-1;
    wipe();archive_init();assert(archive_status().sequence==2&&archive_restore()&&ram_file_read("FULL.BIN",out,sizeof(out),&n)&&n==3&&!memcmp(out,"new",3));
    disk[1][1][1]^=1;archive_init();assert(archive_status().state==ARCHIVE_INVALID&&!archive_restore()&&!archive_save());
    assert(writes>130);
    puts("PASS: archive 4096-byte binary and empty file, restart, nonempty restore refusal, replacement, interrupted bank commit, prior bank preserved, corrupt pair fails closed");
}
