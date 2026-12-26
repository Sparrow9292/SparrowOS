/* Original two-slot preference record: fixed 512-byte schema, CRC32,
 * monotonically increasing sequence. Integrity, not authentication. */
#include "settings.h"
static SettingsStatus status;
static unsigned selected;
static u32 get(const u8*b){return (u32)b[0]|(u32)b[1]<<8|(u32)b[2]<<16|(u32)b[3]<<24;}
static void put(u8*b,u32 n){for(unsigned i=0;i<4;i++)b[i]=(u8)(n>>(8*i));}
static u32 crc(const u8*b){u32 n=~0u;for(unsigned i=0;i<508;i++){n^=b[i];for(unsigned j=0;j<8;j++)n=(n>>1)^(0xedb88320u&(0u-(n&1u)));}return ~n;}
static const char magic[]="SPRPREF1";
int settings_encode(u8 b[512],unsigned theme,u32 sequence){
    if(!b||theme>=SETTINGS_THEME_COUNT||!sequence)return 0;
    for(unsigned i=0;i<512;i++)b[i]=0;
    for(unsigned i=0;i<8;i++)b[i]=(u8)magic[i];
    put(b+8,1);put(b+12,sequence);put(b+16,theme);put(b+508,crc(b));return 1;
}
int settings_decode(const u8 b[512],SettingsStatus *out){
    if(!b||!out)return 0;
    for(unsigned i=0;i<8;i++)if(b[i]!=(u8)magic[i])return 0;
    u32 sequence=get(b+12),theme=get(b+16);
    if(get(b+8)!=1||!sequence||theme>=SETTINGS_THEME_COUNT||get(b+508)!=crc(b))return 0;
    for(unsigned i=20;i<508;i++)if(b[i])return 0;
    *out=(SettingsStatus){SETTINGS_RESTORED,theme,sequence};return 1;
}
#ifdef SPARROW_SETTINGS_LAB
static int empty(const u8*b){for(unsigned j=0;j<512;j++)if(b[j])return 0;return 1;}
#endif
void settings_init(void){
    status=(SettingsStatus){SETTINGS_OFF,0,0};selected=0;
#ifdef SPARROW_SETTINGS_LAB
    u8 a[512],b[512];SettingsStatus x={0},y={0};
    if(!sata_settings_open())return;
    if(!sata_settings_read(0,a)||!sata_settings_read(1,b)){status.state=SETTINGS_INVALID;return;}
    int vx=settings_decode(a,&x),vy=settings_decode(b,&y);
    if(!vx&&!vy){status.state=empty(a)&&empty(b)?SETTINGS_EMPTY:SETTINGS_INVALID;return;}
    if(vx&&vy&&x.sequence==y.sequence&&x.theme!=y.theme){status.state=SETTINGS_INVALID;return;}
    if(vy&&(!vx||y.sequence>x.sequence)){status=y;selected=1;}else status=x;
#endif
}
SettingsStatus settings_status(void){return status;}
int settings_save(unsigned theme){
#ifdef SPARROW_SETTINGS_LAB
    if(theme>=SETTINGS_THEME_COUNT||status.state==SETTINGS_OFF||status.state==SETTINGS_INVALID||status.sequence==~0u)return 0;
    if(status.sequence&&status.theme==theme)return 1;
    unsigned target=status.sequence?1-selected:0;u8 b[512],r[512];SettingsStatus check;
    if(!settings_encode(b,theme,status.sequence+1)||!sata_settings_write(target,b)||
       !sata_settings_read(target,r)||!settings_decode(r,&check)||check.sequence!=status.sequence+1||check.theme!=theme){
        status.state=SETTINGS_INVALID;return 0;
    }
    selected=target;status=check;status.state=SETTINGS_SAVED;return 1;
#else
    (void)theme;return 0;
#endif
}
