#ifndef SPARROW_RAMFORMAT_H
#define SPARROW_RAMFORMAT_H
#include "fat.h"
/* The only writable storage is an isolated volatile test object.
 * No external device or caller-supplied LBA can be a write destination. */
#define RAM_SECTORS 135168u
enum {RAM_IDLE,RAM_PLANNED,RAM_FORMATTED,RAM_CANCELLED,RAM_FAILED};
typedef struct {unsigned state,generation,sample,index;int mounted;} RamStatus;
RamStatus ram_status(void);
int ram_plan(void);
int ram_cancel(void);
int ram_confirm(void);
int ram_seed(void);
int ram_verify_sample(void);
#define RAM_FILE_LIMIT 8u
#define RAM_FILE_BYTES 32768u
#define RAM_PATH_CAP 105u
enum {RAM_NODE_EMPTY,RAM_NODE_FILE,RAM_NODE_DIR};
typedef struct {char name[13];u8 kind,parent,reserved;u32 bytes;} RamNode;
typedef struct {RamNode node[RAM_FILE_LIMIT];u8 data[RAM_FILE_LIMIT][RAM_FILE_BYTES];} RamTree;
int ram_path_canon(const char *path,char out[RAM_PATH_CAP]);
int ram_path_exists(const char *path);
int ram_file_can_create(const char *path);
int ram_dir_make(const char *path);
int ram_dir_remove(const char *path);
int ram_dir_list(const char *path,FatFile out[FAT_LIST_LIMIT],unsigned *count);
int ram_tree_validate(const RamTree *tree);
int ram_tree_export(RamTree *tree);
int ram_tree_restore(const RamTree *tree);
int ram_file_write(const char *name,const u8 *data,usize length,int replace);
int ram_file_read(const char *name,u8 *data,usize capacity,usize *length);
int ram_file_delete(const char *name);
unsigned ram_file_list(FatFile out[FAT_LIST_LIMIT]);
#endif
