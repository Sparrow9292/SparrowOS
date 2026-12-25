#ifndef SPARROW_APP_H
#define SPARROW_APP_H
#include "boot.h"
#define APP_HEADER 32u
#define APP_PAGE 4096u
#define APP_MAX_OUTPUT 64u
typedef struct {const u8 *code,*data;u32 code_len,data_len,data_mem,entry;} AppImage;
int app_parse(const u8 *file,usize length,AppImage *out);
#endif
