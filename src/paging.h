#ifndef SPARROW_PAGING_H
#define SPARROW_PAGING_H
#include "boot.h"
typedef struct {u64 root,tables,mapped_pages,ro_faults,nx_faults,absent_faults,guard_faults;} VmStats;
int vm_init(const BootInfo *info);
int vm_selftest(void);
int vm_registers_verify(void);
int vm_handle_fault(u64 *rip,u64 error,u64 addr);
VmStats vm_stats(void);
#endif
