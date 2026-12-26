#include "../src/fat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static FILE *image;
static u64 capacity,report_a_lba,report_b_lba,fat_lba;
static u32 report_a,report_b;
static unsigned mutation;
DiskInfo disk_info(unsigned i){
    DiskInfo d={0};if(!i){d.ready=1;d.sectors=capacity;}return d;
}
int disk_read(unsigned i,u64 lba,u8 out[512]){
    if(i||lba>=capacity||fseek(image,(long)(lba*512),SEEK_SET)||fread(out,1,512,image)!=512)return 0;
    if(mutation==1&&lba==report_b_lba)out[13]^=1; /* checksum */
    if(mutation==2&&lba==report_b_lba)out[0]=2; /* bad ordinal */
    if(mutation==3&&lba==report_b_lba){out[1]=0;out[2]=0xd8;} /* lone high surrogate */
    if(mutation==4&&lba==report_b_lba)out[1]='/'; /* illegal path separator */
    if(mutation==5&&lba==report_b_lba){
        /* Add duplicate short alias before the directory terminator. */
        memcpy(out+8*32,out+32,32);
    }
    if(mutation==6&&lba==fat_lba){
        unsigned off=(report_a%128)*4;
        out[off]=report_a&255;out[off+1]=(report_a>>8)&255;
        out[off+2]=(report_a>>16)&255;out[off+3]=0; /* cycle */
    }
    if(mutation==7&&lba==report_b_lba)out[12]=1; /* LFN type must be zero */
    if(mutation==8&&lba==report_a_lba)out[15*32+26]=1; /* invalid LFN first cluster */
    return 1;
}
static FatPathEntry list[FAT_LIST_LIMIT];
static const char *notes="/work files/monthly reports/quarterly notes.txt";
static const char *alias="/workfile/reports/notes.txt";
static const char *rus="/Work files/Monthly reports/Отчёт за месяц.txt";
static const char *dir="/work files/monthly reports";
int main(int argc,char**argv){
    assert(argc==2);image=fopen(argv[1],"rb");assert(image);
    assert(!fseek(image,0,SEEK_END));capacity=(u64)ftell(image)/512;
    FatVolume v;assert(fat_mount(0,&v));
    unsigned n=0;int more=0;u8 data[128];usize len;
    assert(fat_path_list(&v,"/",list,&n,&more)&&n==3&&!more);
    assert(!strcmp(list[2].display,"Work files")&&list[2].long_name&&list[2].file.directory);
    assert(fat_path_list(&v,"/WORKFILE",list,&n,&more)&&n==1&&!more);
    report_a=list[0].file.cluster;
    report_b=report_a+3;report_a_lba=v.data+report_a-2;report_b_lba=v.data+report_b-2;
    fat_lba=v.fat+report_a/128;
    assert(fat_path_list(&v,dir,list,&n,&more)&&n==3&&!more);
    assert(!strcmp(list[0].display,"Quarterly notes.txt")&&list[0].long_name);
    assert(!strcmp(list[1].display,"Отчёт за месяц.txt")&&list[1].long_name);
    assert(!strcmp(list[2].display,"Example source.c")&&list[2].long_name);
    assert(fat_path_read(&v,notes,data,sizeof(data),&len)&&len==strlen("QUARTERLY NOTES: 42 HOURS\n")&&!memcmp(data,"QUARTERLY NOTES: 42 HOURS\n",len));
    assert(fat_path_read(&v,alias,data,sizeof(data),&len));
    assert(fat_path_read(&v,rus,data,sizeof(data),&len)&&len==strlen("MONTHLY TOTAL: 12345\n")&&!memcmp(data,"MONTHLY TOTAL: 12345\n",len));
    assert(fat_path_read(&v,"/WORKFILE/REPORTS/RUSREP.TXT",data,sizeof(data),&len));
    assert(fat_path_read(&v,"/workfile/reports/example source.c",data,sizeof(data),&len)&&len==strlen("int main(){return 6*7;}\n")&&!memcmp(data,"int main(){return 6*7;}\n",len));
    const char*bad[]={"","workfile","/../workfile","/workfile/./reports","//workfile","/workfile/","/workfile//reports","/workfile/reports/notes.txt/extra","/workfile/reports/","/workfile /reports","/workfile/reports/notes.txt.","/workfile/reports/notes?.txt","/workfile/reports/missing.txt"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){assert(!fat_path_read(&v,bad[i],data,sizeof(data),&len)&&!len);assert(!fat_path_list(&v,bad[i],list,&n,&more)&&!n&&!more);}
    char over[FAT_PATH_CAP+1];memset(over,'a',sizeof(over));over[0]='/';over[FAT_PATH_CAP]=0;
    assert(!fat_path_read(&v,over,data,sizeof(data),&len)&&!len);
    assert(!fat_path_read(&v,dir,data,sizeof(data),&len)&&!len);
    assert(!fat_path_read(&v,notes,data,1,&len)&&!len);
    assert(!fat_path_list(&v,notes,list,&n,&more)&&!n);
    for(mutation=1;mutation<=8;mutation++){
        if(mutation!=5)assert(!fat_path_read(&v,notes,data,sizeof(data),&len)&&!len);
        if(mutation==5||mutation==6)assert(!fat_path_read(&v,alias,data,sizeof(data),&len)&&!len);
        else{
            assert(fat_path_read(&v,alias,data,sizeof(data),&len));
            assert(fat_path_list(&v,dir,list,&n,&more)&&n==3&&!list[0].long_name&&!strcmp(list[0].display,"NOTES.TXT"));
        }
    }
    mutation=0;assert(fat_path_read(&v,notes,data,sizeof(data),&len));
    fclose(image);
    puts("PASS: nested directories, noncontiguous LFN chain across sectors, ASCII case fold, Cyrillic UTF-8, alias, exact bytes, strict paths and cap, corrupted LFN fallback, duplicate match and cyclic directory rejection");
}
