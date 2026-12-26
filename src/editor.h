#ifndef SPARROW_EDITOR_H
#define SPARROW_EDITOR_H
#include "ramformat.h"
enum {EDIT_LEFT,EDIT_RIGHT,EDIT_UP,EDIT_DOWN,EDIT_HOME,EDIT_END,EDIT_BACKSPACE,EDIT_DELETE};
typedef struct {unsigned open,dirty,length,cursor,line,column,generation;char name[RAM_PATH_CAP];const u8*data;} EditorStatus;
EditorStatus editor_status(void);
int editor_open(const char*name,int create);
int editor_insert(u8 ch);
int editor_tab(void);
int editor_key(unsigned key);
int editor_save(void);
int editor_close(int discard);
#endif
