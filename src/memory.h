#ifndef SPARROW_MEMORY_H
#define SPARROW_MEMORY_H
#include "boot.h"
#define PAGE_SIZE 4096ULL
typedef struct { u32 type,pad; u64 physical,virtual_address,pages,attributes; } MemoryDesc;
typedef struct { u64 total_pages,free_pages,live_allocations; } PhysStats;
/* Single-core early physical allocator. Zero signals failure. No virtual mapper. */
int phys_init(const void *map,usize bytes,usize stride,u64 frame,u64 frame_bytes);
u64 phys_alloc(u64 pages);
int phys_free(u64 address,u64 pages);
PhysStats phys_stats(void);
#endif
