#ifndef SPARROW_GDT_H
#define SPARROW_GDT_H
#include "boot.h"
void gdt_init(void);
int gdt_verify(void);
int gdt_on_ist1(const void *p);
u64 gdt_guard_address(unsigned index);
#endif
