/* Original bounded read-only GPT and FAT32 short-name reader. */
#include "fat.h"
static u16 r16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static u32 r32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static u64 r64(const u8*p){return (u64)r32(p)|((u64)r32(p+4)<<32);}
static u32 crc_step(u32 c,const u8*p,usize n){for(usize i=0;i<n;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}return c;}
static int same(const u8*a,const u8*b,usize n){for(usize i=0;i<n;i++)if(a[i]!=b[i])return 0;return 1;}
static int valid_cluster(const FatVolume*v,u32 c){return c>=2&&c-2<v->clusters;}
static int read_part(const FatVolume*v,u64 lba,u8 b[512]){
    return lba>=v->start&&lba<=v->end&&disk_read(v->disk,lba,b);
}
int fat_mount(unsigned d,FatVolume*v){
    if(!v)return 0;
    *v=(FatVolume){0};
    DiskInfo info=disk_info(d);u8 b[512],first[512];
    if(!info.ready||info.sectors<100||!disk_read(d,0,b)||b[510]!=0x55||b[511]!=0xaa||b[450]!=0xee||
       !disk_read(d,1,b)||!same(b,(const u8*)"EFI PART",8))return 0;
    u32 hsize=r32(b+12),stored=r32(b+16);
    if(r32(b+8)!=0x10000||hsize<92||hsize>512||r64(b+24)!=1||r64(b+32)!=info.sectors-1)return 0;
    for(unsigned i=16;i<20;i++)b[i]=0;
    if(~crc_step(~0u,b,hsize)!=stored)return 0;
    u64 usable_start=r64(b+40),usable_end=r64(b+48),table=r64(b+72);
    u32 num=r32(b+80),esize=r32(b+84),table_crc=r32(b+88);
    /* This preview accepts standard 128-byte entries, max 128 partitions. */
    if(usable_start<34||usable_end>=info.sectors-1||usable_end<usable_start||
       !num||num>128||esize!=128||table<2||table>=usable_start)return 0;
    u32 bytes=num*esize,sectors=(bytes+511)/512,crc=~0u;
    if(sectors>usable_start-table)return 0;
    for(unsigned i=0;i<sectors;i++){
        if(!disk_read(d,table+i,b))return 0;
        if(!i)for(unsigned j=0;j<512;j++)first[j]=b[j];
        unsigned n=bytes-i*512;if(n>512)n=512;crc=crc_step(crc,b,n);
    }
    if(~crc!=table_crc)return 0;
    static const u8 esp[16]={0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b};
    if(!same(first,esp,16))return 0;
    u64 start=r64(first+32),end=r64(first+40);
    if(start<usable_start||end>usable_end||start>end||!disk_read(d,start,b)||b[510]!=0x55||b[511]!=0xaa)return 0;
    u32 spc=b[13],reserved=r16(b+14),nf=b[16],total=r32(b+32),fatsz=r32(b+36),root=r32(b+44)&0x0fffffffu;
    u64 overhead=(u64)reserved+(u64)nf*fatsz;
    if(r16(b+11)!=512||!spc||spc>128||(spc&(spc-1))||!reserved||(nf!=1&&nf!=2)||
       r16(b+17)||r16(b+19)||r16(b+22)||!fatsz||r16(b+42)||r16(b+40)||total>end-start+1||overhead>=total)return 0;
    u32 clusters=(u32)((total-overhead)/spc);
    if(clusters<65525||clusters>=0x0ffffff5u||((u64)clusters+2)*4>(u64)fatsz*512||root<2||root-2>=clusters)return 0;
    *v=(FatVolume){d,start,start+total-1,start+overhead,start+reserved,clusters,root,spc,fatsz,1};return 1;
}
static int next_cluster(const FatVolume*v,u32 c,u32*out){
    if(!valid_cluster(v,c)||!out)return 0;
    u8 b[512];u64 off=(u64)c*4;
    if(off/512>=v->fatsz||!read_part(v,v->fat+off/512,b))return 0;
    *out=r32(b+(off%512))&0x0fffffffu;
    return *out>=0x0ffffff8u||valid_cluster(v,*out);
}
static int read_cluster_sector(const FatVolume*v,u32 c,unsigned s,u8 b[512]){
    return valid_cluster(v,c)&&s<v->spc&&read_part(v,v->data+(u64)(c-2)*v->spc+s,b);
}
static void entry(FatFile*out,const u8*e){
    unsigned k=0;for(unsigned i=0;i<8&&e[i]!=' ';i++)out->name[k++]=(char)e[i];
    if(e[8]!=' '){out->name[k++]='.';for(unsigned i=8;i<11&&e[i]!=' ';i++)out->name[k++]=(char)e[i];}
    out->name[k]=0;out->cluster=((u32)r16(e+20)<<16)|r16(e+26);out->cluster&=0x0fffffffu;
    out->bytes=r32(e+28);out->directory=(e[11]&16)!=0;
}
/* Scan bounded root directory, ignoring long-name, volume and deleted records. */
static int scan(const FatVolume*v,FatFile*out,unsigned*count,const char*name,FatFile*match){
    if(!v||!v->mounted||!count)return 0;
    *count=0;u32 c=v->root,seen[16];u8 b[512];
    for(unsigned chain=0;chain<16;chain++){
        if(!valid_cluster(v,c))return 0;
        for(unsigned j=0;j<chain;j++)if(seen[j]==c)return 0;
        seen[chain]=c;
        for(unsigned s=0;s<v->spc;s++){
            if(!read_cluster_sector(v,c,s,b))return 0;
            for(unsigned k=0;k<512;k+=32){
                const u8*e=b+k;if(!e[0])return name?0:1;
                if(e[0]==0xe5||e[0]=='.'||(e[11]&8)||e[11]==0xf)continue;
                int printable=1;for(unsigned z=0;z<11;z++)if(e[z]<32||e[z]>126)printable=0;
                if(!printable)continue;
                if(name){if(same(e,(const u8*)name,11)&&!(e[11]&16)){entry(match,e);return 1;}}
                else if(*count<FAT_LIST_LIMIT){entry(out+*count,e);(*count)++;}
            }
        }
        u32 n;if(!next_cluster(v,c,&n))return 0;if(n>=0x0ffffff8u)return name?0:1;c=n;
    }
    return 0;
}
unsigned fat_list(const FatVolume*v,FatFile out[FAT_LIST_LIMIT]){
    unsigned count=0;if(!out||!scan(v,out,&count,0,0))return 0;return count;
}
int fat_read(const FatVolume*v,const char name[11],u8*out,usize cap,usize*length){
    if(!out||!length||!name||cap>65536)return 0;
    *length=0;FatFile f={0};unsigned count;
    if(!scan(v,0,&count,name,&f)||f.bytes>cap)return 0;
    if(!f.bytes)return f.cluster==0;
    u32 c=f.cluster,remain=f.bytes;u8 b[512];usize used=0;
    /* At most 128 clusters for a 64 KiB file, strict terminal EOC. */
    for(unsigned chain=0;remain&&chain<128;chain++){
        for(unsigned s=0;s<v->spc&&remain;s++){
            if(!read_cluster_sector(v,c,s,b))return 0;
            unsigned n=remain>512?512:remain;
            for(unsigned j=0;j<n;j++)out[used+j]=b[j];
            used+=n;remain-=n;
        }
        u32 n;if(!next_cluster(v,c,&n))return 0;
        if(!remain){if(n<0x0ffffff8u)return 0;*length=used;return 1;}
        if(n>=0x0ffffff8u)return 0;
        c=n;
    }
    return 0;
}

/* Read-only fragmentation measurement for a bounded root file.
 * No relocation or modification of any FAT entry. */
int fat_analyze(const FatVolume*v,const char name[11],u32*clusters,u32*extents){
    if(!name||!clusters||!extents)return 0;
    *clusters=*extents=0;FatFile f={0};unsigned count;
    if(!scan(v,0,&count,name,&f)||f.bytes>65536)return 0;
    if(!f.bytes)return f.cluster==0;
    u32 need=(u32)(((u64)f.bytes+(u64)v->spc*512-1)/((u64)v->spc*512));
    if(!need||need>128)return 0;
    u32 c=f.cluster,previous=0,parts=0;
    for(unsigned i=0;i<need;i++){
        if(!valid_cluster(v,c))return 0;
        if(!i||c!=previous+1)parts++;
        u32 n;if(!next_cluster(v,c,&n))return 0;
        if(i+1==need){if(n<0x0ffffff8u)return 0;*clusters=need;*extents=parts;return 1;}
        if(n>=0x0ffffff8u)return 0;
        previous=c;c=n;
    }
    return 0;
}
