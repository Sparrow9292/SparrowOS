#include "../src/settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static u8 disk[2][512];static int available=1,write_ok=1;static unsigned writes;
int sata_settings_open(void){return available;}
int sata_settings_read(unsigned s,u8 b[512]){if(s>1)return 0;memcpy(b,disk[s],512);return 1;}
int sata_settings_write(unsigned s,const u8 b[512]){if(s>1||!write_ok)return 0;memcpy(disk[s],b,512);writes++;return 1;}
int main(void){
    u8 b[512];SettingsStatus s;
    assert(!settings_encode(b,5,1)&&!settings_encode(b,1,0));
    assert(settings_encode(b,2,1)&&settings_decode(b,&s)&&s.theme==2&&s.sequence==1);
    for(unsigned i=0;i<512;i++){b[i]^=1;assert(!settings_decode(b,&s));b[i]^=1;}
    available=0;settings_init();assert(settings_status().state==SETTINGS_OFF&&!settings_save(2)&&!writes);
    available=1;settings_init();assert(settings_status().state==SETTINGS_EMPTY&&settings_save(2)&&writes==1);
    settings_init();assert(settings_status().state==SETTINGS_RESTORED&&settings_status().theme==2);
    assert(settings_save(2)&&writes==1&&settings_save(3)&&writes==2);
    settings_init();assert(settings_status().theme==3&&settings_status().sequence==2);
    disk[1][32]^=1;settings_init();assert(settings_status().theme==2&&settings_status().sequence==1);
    write_ok=0;assert(!settings_save(4)&&settings_status().state==SETTINGS_INVALID&&writes==2);
    settings_init();assert(settings_status().theme==2);
    disk[0][0]^=1;settings_init();assert(settings_status().state==SETTINGS_INVALID&&!settings_save(1));
    puts("PASS: fixed record, every byte corruption, absent/blank media, two slots, reboot restore, fallback, denied write, corrupt pair");
}
