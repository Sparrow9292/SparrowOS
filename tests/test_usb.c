#include "../src/usb.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
    u8 d[]={9,2,32,0,1,1,0,0x80,50, 9,4,0,0,2,8,6,0x50,0, 7,5,0x81,2,0,2,0, 7,5,2,2,0,2,0};
    UsbMsc m;assert(usb_parse_msc(d,sizeof(d),&m)&&m.config==1&&m.bulk_in==0x81&&m.bulk_out==2);
    assert(!usb_parse_msc(d,sizeof(d)-1,&m));
    d[9]=0;assert(!usb_parse_msc(d,sizeof(d),&m));d[9]=9;
    d[25]=0;assert(!usb_parse_msc(d,sizeof(d),&m));d[25]=7;
    /* invalid endpoint direction, invalid packet length */
    d[27]=0x81;assert(!usb_parse_msc(d,sizeof(d),&m));d[27]=2;
    d[23]=1;assert(!usb_parse_msc(d,sizeof(d),&m));d[23]=2;
    u8 c[]={0x55,0x53,0x42,0x53,7,0,0,0,0,0,0,0,0};
    assert(usb_csw(c,13,7,512)==1&&usb_csw(c,13,6,512)==-1&&usb_csw(c,12,7,512)==-1);
    c[8]=1;assert(usb_csw(c,13,7,512)==-1);c[12]=1;assert(usb_csw(c,13,7,512)==0);c[12]=2;assert(usb_csw(c,13,7,512)==-1);
    puts("PASS: bounded USB MSC descriptor parsing, malformed interface/endpoint and BOT tag/signature/residue/status validation");
}
