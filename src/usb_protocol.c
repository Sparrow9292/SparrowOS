/* Original USB descriptor/Bulk-Only Transport validation shared with host tests. */
#include "usb.h"
static u16 r16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 r32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
int usb_parse_msc(const u8*d,usize n,UsbMsc*out){
    if(!out)return 0;
    *out=(UsbMsc){0};
    if(!d||n<9||n>1024||d[0]!=9||d[1]!=2||r16(d+2)!=n||!d[5])return 0;
    UsbMsc m={0};m.config=d[5];unsigned matching=0;
    for(usize pos=9;pos<n;){
        if(n-pos<2)return 0;
        unsigned len=d[pos],type=d[pos+1];if(len<2||len>n-pos)return 0;
        const u8*e=d+pos;
        if(type==4){
            if(len<9)return 0;
            if(matching&&m.bulk_in&&m.bulk_out){*out=m;return 1;}
            matching=e[3]==0&&e[4]==2&&e[5]==8&&e[6]==6&&e[7]==0x50;
            m.interface=e[2];m.bulk_in=m.bulk_out=0;m.in_packet=m.out_packet=0;
        }else if(type==5&&matching){
            if(len<7)return 0;
            if((e[3]&3)==2){
                u8 ep=e[2];u16 max=r16(e+4);
                if(!(ep&15)||(ep&0x70)||max!=512)return 0; /* high-speed bulk only */
                if(ep&0x80){if(m.bulk_in)return 0;m.bulk_in=ep;m.in_packet=max;}
                else{if(m.bulk_out)return 0;m.bulk_out=ep;m.out_packet=max;}
            }
        }
        pos+=len;
    }
    if(!matching||!m.bulk_in||!m.bulk_out)return 0;
    *out=m;return 1;
}
/* Returns 1 for full valid success, 0 for valid SCSI failure, -1 for
 * malformed or transport/phase failure. Every successful read is exact. */
int usb_csw(const u8*d,usize n,u32 tag,u32 requested){
    if(!d||n!=13||r32(d)!=0x53425355u||r32(d+4)!=tag||r32(d+8)>requested)return -1;
    if(d[12]==1)return 0;
    if(d[12]!=0||r32(d+8))return -1;
    return 1;
}
