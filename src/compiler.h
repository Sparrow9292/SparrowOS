#ifndef SPARROW_COMPILER_H
#define SPARROW_COMPILER_H
#include "app.h"
#define COMPILER_SOURCE_MAX 32768u
#define COMPILER_FILE_MAX 4096u
typedef struct {usize length,error;u32 expected,variables;} CompileResult;
/* Bounded Sparrow C-like subset. Result arithmetic is defined as u32 modulo
 * 2^32, not a conforming C compiler. Output is native x86-64 SPX1. */
int compiler_build(const u8*source,usize length,u8*out,usize capacity,CompileResult*result);
#endif
