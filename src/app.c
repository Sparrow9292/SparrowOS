/* Independent bounded SPX1 binary parser. No pointer casts or unaligned reads. */
#include "app.h"
static u16 r16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 r32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static u32 crc32(const u8*p,usize n){
    u32 c=~0u;
    for(usize i=0;i<n;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}
    return ~c;
}
int app_parse(const u8 *f,usize n,AppImage *out){
    if(!out)return 0;
    *out=(AppImage){0};
    if(!f||n<APP_HEADER||n>APP_HEADER+2*APP_PAGE)return 0;
    if(f[0]!='S'||f[1]!='P'||f[2]!='X'||f[3]!='1'||r16(f+4)!=1||r16(f+6)!=0x8664||r32(f+8)!=APP_HEADER)return 0;
    u32 code=r32(f+12),data=r32(f+16),mem=r32(f+20),entry=r32(f+24);
    if(!code||code>APP_PAGE||mem>APP_PAGE||data>mem||entry>=code)return 0;
    if(n!=APP_HEADER+(usize)code+data||crc32(f+APP_HEADER,(usize)code+data)!=r32(f+28))return 0;
    *out=(AppImage){f+APP_HEADER,f+APP_HEADER+code,code,data,mem,entry};return 1;
}
