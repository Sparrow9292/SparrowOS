/* Original bounded read-only GPT and FAT32 reader. */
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
static int read_file(const FatVolume*v,FatFile f,u8*out,usize cap,usize*length){
    if(f.directory||f.bytes>cap)return 0;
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

int fat_read(const FatVolume*v,const char name[11],u8*out,usize cap,usize*length){
    if(!length)return 0;
    *length=0;
    if(!out||!name||cap>65536)return 0;
    FatFile f={0};unsigned count;
    return scan(v,0,&count,name,&f)&&read_file(v,f,out,cap,length);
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

/* VFAT entries carry 13 UTF-16 code units, in reverse ordinal order
 * immediately before the short entry. A broken chain never becomes a name. */
typedef struct {u16 units[260];unsigned slots,expected;u8 checksum;int active;} Lfn;
static void lfn_reset(Lfn *l){l->active=0;l->expected=0;l->slots=0;}
static int forbidden(u32 c){
    return c<32||c==127||c=='"'||c=='*'||c=='/'||c==':'||c=='<'||c=='>'||c=='?'||c=='\\'||c=='|';
}
static u8 short_checksum(const u8 *e){
    u8 sum=0;for(unsigned i=0;i<11;i++)sum=(u8)(((sum&1u)?128u:0u)+(sum>>1)+e[i]);
    return sum;
}
static void lfn_feed(Lfn*l,const u8*e){
    unsigned order=e[0]&31u;
    if(!order||order>20||(e[0]&0xa0u)||e[12]||r16(e+26)){lfn_reset(l);return;}
    if(e[0]&0x40u){l->active=1;l->slots=order;l->expected=order;l->checksum=e[13];}
    if(!l->active||l->expected!=order||l->checksum!=e[13]){lfn_reset(l);return;}
    static const u8 offsets[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};
    for(unsigned i=0;i<13;i++)l->units[(order-1)*13+i]=r16(e+offsets[i]);
    l->expected--;
}
static int lfn_name(const Lfn*l,const u8*e,char*out){
    if(!l->active||l->expected||l->checksum!=short_checksum(e))return 0;
    unsigned end=l->slots*13,n=0;
    while(n<end&&l->units[n]){if(l->units[n]==0xffffu)return 0;n++;}
    if(!n||n>255||(n<end&&n<=(l->slots-1)*13))return 0;
    if(n<end)for(unsigned j=n+1;j<end;j++)if(l->units[j]!=0xffffu)return 0;
    if(l->units[n-1]=='.'||l->units[n-1]==' ')return 0;
    unsigned k=0;
    for(unsigned i=0;i<n;i++){
        u32 c=l->units[i];
        if(c>=0xd800u&&c<=0xdbffu){
            if(i+1>=n||l->units[i+1]<0xdc00u||l->units[i+1]>0xdfffu)return 0;
            c=0x10000u+((c-0xd800u)<<10)+(l->units[++i]-0xdc00u);
        }else if(c>=0xdc00u&&c<=0xdfffu)return 0;
        if(forbidden(c)||c==0xfffeu||c==0xffffu)return 0;
        if(c<128)out[k++]=(char)c;
        else if(c<0x800){out[k++]=(char)(0xc0|(c>>6));out[k++]=(char)(0x80|(c&63));}
        else if(c<0x10000){out[k++]=(char)(0xe0|(c>>12));out[k++]=(char)(0x80|((c>>6)&63));out[k++]=(char)(0x80|(c&63));}
        else{out[k++]=(char)(0xf0|(c>>18));out[k++]=(char)(0x80|((c>>12)&63));out[k++]=(char)(0x80|((c>>6)&63));out[k++]=(char)(0x80|(c&63));}
    }
    out[k]=0;return 1;
}
static u8 ascii_fold(u8 c){return c>='A'&&c<='Z'?(u8)(c+32):c;}
static int name_match(const char*a,const char*b,unsigned len){
    unsigned i=0;for(;i<len&&a[i];i++)if(ascii_fold((u8)a[i])!=ascii_fold((u8)b[i]))return 0;
    return i==len&&!a[i];
}
static int path_entry(FatPathEntry*f,const u8*e,const Lfn*l){
    if(e[0]==' '||e[0]=='.'||(e[11]&0xc8u))return 0;
    for(unsigned i=0;i<11;i++)if(e[i]<32||e[i]>126||forbidden(e[i])||e[i]=='.')return 0;
    *f=(FatPathEntry){0};entry(&f->file,e);
    f->long_name=lfn_name(l,e,f->display);
    if(!f->long_name){unsigned i=0;do{f->display[i]=f->file.name[i];}while(f->file.name[i++]);}
    return 1;
}
/* Scan to the end even for a match: duplicate aliases/long names are ambiguous.
 * Limit chains to 16 clusters; output is not valid if the scan fails. */
static int path_scan(const FatVolume*v,u32 start,const char*name,unsigned len,FatPathEntry*match,FatPathEntry out[FAT_LIST_LIMIT],unsigned*count,int*more){
    u32 c=start,seen[16];u8 b[512];Lfn l={0};unsigned matches=0;
    for(unsigned chain=0;chain<16;chain++){
        if(!valid_cluster(v,c))return 0;
        for(unsigned j=0;j<chain;j++)if(seen[j]==c)return 0;
        seen[chain]=c;
        for(unsigned s=0;s<v->spc;s++){
            if(!read_cluster_sector(v,c,s,b))return 0;
            for(unsigned k=0;k<512;k+=32){
                const u8*e=b+k;
                if(!e[0])return name?matches==1:1;
                if(e[0]==0xe5){lfn_reset(&l);continue;}
                if(e[11]==0xf){lfn_feed(&l,e);continue;}
                FatPathEntry f;int ok=path_entry(&f,e,&l);lfn_reset(&l);
                if(!ok)continue;
                if(name){
                    if(name_match(f.display,name,len)||name_match(f.file.name,name,len)){
                        if(++matches>1)return 0;
                        *match=f;
                    }
                }else if(*count<FAT_LIST_LIMIT)out[(*count)++]=f;
                else *more=1;
            }
        }
        u32 n;if(!next_cluster(v,c,&n))return 0;
        if(n>=0x0ffffff8u)return name?matches==1:1;
        c=n;
    }
    return 0;
}
static int path_resolve(const FatVolume*v,const char*path,FatFile*out){
    if(!v||!v->mounted||!path||path[0]!='/')return 0;
    unsigned total=0;while(total<FAT_PATH_CAP&&path[total])total++;
    if(total==FAT_PATH_CAP)return 0;
    *out=(FatFile){.cluster=v->root,.directory=1};
    if(total==1)return 1;
    u32 visited[FAT_PATH_DEPTH+1];visited[0]=v->root;
    for(unsigned depth=0,pos=1;depth<FAT_PATH_DEPTH;depth++){
        unsigned start=pos;
        while(pos<total&&path[pos]!='/'){
            if(forbidden((u8)path[pos]))return 0;
            pos++;
        }
        unsigned len=pos-start;
        if(!len||len>=FAT_NAME_CAP||path[pos-1]=='.'||path[pos-1]==' ')return 0;
        FatPathEntry f;
        if(!out->directory||!path_scan(v,out->cluster,path+start,len,&f,0,0,0))return 0;
        *out=f.file;
        if(out->directory){
            if(out->bytes||!valid_cluster(v,out->cluster))return 0;
            for(unsigned j=0;j<=depth;j++)if(out->cluster==visited[j])return 0;
            visited[depth+1]=out->cluster;
        }
        if(pos==total)return 1;
        if(++pos==total)return 0;
    }
    return 0;
}
int fat_path_list(const FatVolume*v,const char*path,FatPathEntry out[FAT_LIST_LIMIT],unsigned*count,int*more){
    if(!count||!more)return 0;
    *count=0;*more=0;
    FatFile f;
    if(!out||!path_resolve(v,path,&f)||!f.directory||!path_scan(v,f.cluster,0,0,0,out,count,more)){
        *count=0;*more=0;return 0;
    }
    return 1;
}
int fat_path_read(const FatVolume*v,const char*path,u8*out,usize cap,usize*length){
    if(!length)return 0;
    *length=0;FatFile f;
    return out&&cap<=65536&&path_resolve(v,path,&f)&&read_file(v,f,out,cap,length);
}
