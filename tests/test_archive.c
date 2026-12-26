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
static u32 crc32(const u8*p,unsigned n){u32 c=~0u;for(unsigned i=0;i<n;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}return ~c;}
static void put32(u8*p,u32 n){for(unsigned i=0;i<4;i++)p[i]=(u8)(n>>(8*i));}
static void recalc(unsigned b){put32(disk[b][0]+20,crc32(disk[b][1],ARCHIVE_BODY_BYTES));put32(disk[b][0]+508,crc32(disk[b][0],508));}
static void wipe(void){assert(ram_plan()&&ram_confirm());}
int main(void){
    u8 p[32768],out[32768];usize n;for(unsigned i=0;i<32768;i++)p[i]=(u8)(i*11);
    disk_init();available=0;archive_init();assert(archive_status().state==ARCHIVE_OFF&&!archive_restore()&&!archive_save());
    available=1;archive_init();assert(archive_status().state==ARCHIVE_EMPTY&&!archive_save());
    wipe();assert(ram_file_write("FULL.BIN",p,32768,0)&&ram_file_write("ZERO.TXT",0,0,0));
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
    /* Re-create an independently encoded V1 bank; reject it. */
    memset(disk,0,sizeof(disk));memcpy(disk[0][0],"SPRFIL01",8);
    put32(disk[0][0]+8,1);put32(disk[0][0]+12,7);put32(disk[0][0]+16,1);
    memcpy(disk[0][0]+32,"OLD.TXT",7);put32(disk[0][0]+48,3);memcpy(disk[0][1],"old",3);recalc(0);
    wipe();archive_init();assert(!archive_restore()&&!archive_save());
    memset(disk,0,sizeof(disk));archive_init();assert(ram_file_write("OLD.TXT",(const u8*)"old",3,0)&&archive_save());
    assert(ram_dir_make("/docs")&&ram_dir_make("/docs/sub")&&ram_dir_make("/empty"));
    assert(ram_file_write("/docs/sub/data.txt",(const u8*)"first",5,0)&&archive_save()&&archive_status().count==5&&archive_status().sequence==2);
    assert(!memcmp(disk[1][0],"SPRFIL03",8));
    assert(ram_file_write("/docs/sub/data.txt",(const u8*)"second",6,1)&&ram_dir_remove("/empty")&&archive_save()&&archive_status().sequence==3);
    wipe();archive_init();assert(archive_restore()&&ram_file_read("/docs/sub/data.txt",out,sizeof(out),&n)&&n==6&&!memcmp(out,"second",6)&&!ram_path_exists("/empty"));
    /* Latest bank has a internally checksummed invalid parent; reject and fall back. */
    disk[0][0][32+20+14]=2;recalc(0);wipe();archive_init();assert(archive_status().sequence==2&&archive_restore());
    assert(ram_file_read("/docs/sub/data.txt",out,sizeof(out),&n)&&n==5&&!memcmp(out,"first",5)&&ram_path_exists("/empty"));
    wipe();assert(ram_dir_make("/refuse")&&!archive_restore());
    puts("PASS: V1 rejected, V3; nested tree, empty folder, fallback from checksum-valid invalid forest and nonempty-directory restore refusal");
    puts("PASS: archive 32768-byte binary and empty file, restart, nonempty restore refusal, replacement, interrupted bank commit, prior bank preserved, corrupt pair fails closed");
}
