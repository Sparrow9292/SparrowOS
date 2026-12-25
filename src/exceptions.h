#ifndef SPARROW_EXCEPTIONS_H
#define SPARROW_EXCEPTIONS_H
#include "boot.h"
void exceptions_init(void);
void exceptions_break_test(void);
int exceptions_ist_test(void);
u64 exceptions_ist_count(void);
u64 exceptions_break_count(void);
void exceptions_gp_test(void) __attribute__((noreturn));
void exceptions_fatal_test(void) __attribute__((noreturn));
void kernel_exception(u64 vector,u64 error,u64 rip,u64 cr2) __attribute__((noreturn));
#endif
