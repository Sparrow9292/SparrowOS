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
/* Read-only VFAT names and bounded absolute paths. Existing 8.3 API stays independent. */
#define FAT_NAME_CAP 766u
#define FAT_PATH_CAP 1024u
#define FAT_PATH_DEPTH 8u
typedef struct {FatFile file; char display[FAT_NAME_CAP];int long_name;} FatPathEntry;
int fat_path_list(const FatVolume *v,const char *path,FatPathEntry out[FAT_LIST_LIMIT],unsigned *count,int *more);
int fat_path_read(const FatVolume *v,const char *path,u8 *out,usize capacity,usize *length);
#endif
