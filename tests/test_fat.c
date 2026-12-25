#include "../src/fat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static FILE *image;
static u64 capacity;
static unsigned mutation;
static u64 corrupt_fat;
DiskInfo disk_info(unsigned i){
    DiskInfo d={0};if(!i){d.ready=1;d.sectors=capacity;}return d;
}
int disk_read(unsigned i,u64 lba,u8 out[512]){
    if(i||lba>=capacity||fseek(image,(long)(lba*512),SEEK_SET)||fread(out,1,512,image)!=512)return 0;
    if(mutation==1&&lba==1)out[16]^=1; /* GPT header CRC */
    if(mutation==2&&lba==2)out[0]^=1; /* GPT entries CRC */
    if(mutation==3&&lba==2048)out[11]^=1; /* bytes per sector */
    if(mutation==4&&lba==corrupt_fat){ /* first file begins at cluster 5, cycle */
        out[20]=5;out[21]=out[22]=out[23]=0;
    }
    return 1;
}
int main(int argc,char**argv){
    assert(argc==2);image=fopen(argv[1],"rb");assert(image);
    assert(!fseek(image,0,SEEK_END));capacity=(u64)ftell(image)/512;
    FatVolume v;FatFile list[FAT_LIST_LIMIT];
    assert(fat_mount(0,&v));assert(fat_list(&v,list)==2);
    u8 data[8192];usize length=0;
    assert(fat_read(&v,"MEDIA   TXT",data,sizeof(data),&length));
    u32 clusters=0,extents=0;assert(fat_analyze(&v,"MEDIA   TXT",&clusters,&extents)&&clusters==2&&extents==2);
    assert(length>640&&!memcmp(data,"SPARROW SATA DATA MEDIA",23));
    assert(!fat_read(&v,"INVALID TXT",data,sizeof(data),&length));
    assert(!fat_read(&v,"MEDIA   TXT",data,511,&length));
    assert(fat_read(&v,"DISKAPP SPX",data,sizeof(data),&length)&&length>32&&!memcmp(data,"SPX1",4));
    corrupt_fat=v.fat;
    for(mutation=1;mutation<=3;mutation++)assert(!fat_mount(0,&v));
    mutation=0;assert(fat_mount(0,&v));mutation=4;
    assert(!fat_read(&v,"MEDIA   TXT",data,sizeof(data),&length));
    assert(!fat_analyze(&v,"MEDIA   TXT",&clusters,&extents));
    fclose(image);puts("PASS: FAT32 real fixture, root listing, fragmented chain, capacity, missing file, CRC/geometry failures, cyclic chain rejection");
}
