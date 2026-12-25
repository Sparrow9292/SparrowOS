#ifndef SPARROW_FAT_H
#define SPARROW_FAT_H
#include "disk.h"
#define FAT_LIST_LIMIT 12u
typedef struct {unsigned disk;u64 start,end,data,fat;u32 clusters,root,spc,fatsz;int mounted;} FatVolume;
typedef struct {char name[13];u32 bytes,cluster;int directory;} FatFile;
int fat_mount(unsigned disk,FatVolume *v);
unsigned fat_list(const FatVolume *v,FatFile out[FAT_LIST_LIMIT]);
int fat_analyze(const FatVolume *v,const char name[11],u32 *clusters,u32 *extents);
int fat_read(const FatVolume *v,const char name[11],u8 *out,usize capacity,usize *length);
#endif
