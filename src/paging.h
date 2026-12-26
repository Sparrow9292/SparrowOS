#ifndef SPARROW_PAGING_H
#define SPARROW_PAGING_H
#include "boot.h"
typedef struct {u64 root,tables,mapped_pages,ro_faults,nx_faults,absent_faults,guard_faults;} VmStats;
int vm_init(const BootInfo *info);
int vm_selftest(void);
int vm_registers_verify(void);
int vm_map_mmio_page(u64 base);
int vm_handle_fault(u64 *rip,u64 error,u64 addr);
VmStats vm_stats(void);
#define USER_CODE 0x0000200000200000ULL
#define USER_DATA (USER_CODE+4096ULL)
#define USER_STACK (USER_CODE+4*4096ULL)
#define USER_STACK_TOP (USER_STACK+4096ULL)
typedef struct {u64 cr3,code_phys,data_phys,stack_phys,tables[3];} UserSpace;
int vm_user_create(UserSpace *out,const u8 *program,usize length);
int vm_user_create_image(UserSpace *out,const u8 *program,usize length,const u8 *initial,usize init_len);
int vm_user_copy_data(const UserSpace *space,u64 addr,usize n,usize limit,u8 *dest);
int vm_user_destroy(UserSpace *space);
int vm_user_read_marker(const UserSpace *space,u64 *value);

void *vm_service_alloc(void);
int vm_service_free(void *address);
#endif
