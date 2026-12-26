#ifndef SPARROW_ARCHIVE_H
#define SPARROW_ARCHIVE_H
#include "ramformat.h"
#define ARCHIVE_SECTORS (1u+ARCHIVE_BODY_BYTES/512u)
#define ARCHIVE_FIRST_LBA 16u
#define ARCHIVE_BODY_BYTES (RAM_FILE_LIMIT*RAM_FILE_BYTES)
enum {ARCHIVE_OFF,ARCHIVE_EMPTY,ARCHIVE_READY,ARCHIVE_SAVED,ARCHIVE_RESTORED,ARCHIVE_INVALID};
typedef struct {unsigned state,count;u32 sequence;} ArchiveStatus;
void archive_init(void);
ArchiveStatus archive_status(void);
int archive_save(void);
int archive_restore(void);
#ifdef SPARROW_SETTINGS_LAB
int sata_archive_read(unsigned bank,unsigned sector,u8 b[512]);
int sata_archive_write(unsigned bank,unsigned sector,const u8 b[512]);
#endif
#endif
