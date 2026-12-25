/* Host-side tests of the exact freestanding allocator. Synthetic maps only. */
#include <assert.h>
#include <stdio.h>
#include "../src/memory.h"
#define D(t,b,p) {t,0,b,0,p,0}
int main(void){
    MemoryDesc map[]={D(7,0,512),D(7,0x500000,8),D(2,0x300000,128),D(7,0x400000,256),D(7,0x100000000ULL,4)};
    assert(phys_init(map,sizeof(map),sizeof(map[0]),0x180123,4096));
    PhysStats s=phys_stats();
    assert(s.total_pages==522&&s.free_pages==522);
    u64 a=phys_alloc(128), b=phys_alloc(126),c=phys_alloc(264),d=phys_alloc(4);
    assert(a==0x100000&&b==0x182000&&c==0x400000&&d==0x100000000ULL);
    assert(!phys_alloc(1)&&!phys_alloc(0));
    assert(!phys_free(a,127)&&!phys_free(a+4096,128)&&!phys_free(0x300000,128));
    assert(phys_free(b,126)&&phys_free(a,128)&&phys_free(d,4)&&phys_free(c,264));
    assert(!phys_free(a,128));s=phys_stats();assert(s.free_pages==s.total_pages&&!s.live_allocations);
    printf("PASS: exclusion of low RAM, framebuffer, reserved descriptors; >4 GiB; exhaustion; rejected invalid/double free\n");
    MemoryDesc merged[]={D(7,0x200000,4),D(7,0x204000,4)};
    assert(phys_init(merged,sizeof(merged),sizeof(merged[0]),0,0));
    a=phys_alloc(2);b=phys_alloc(3);c=phys_alloc(3);
    assert(a&&b&&c&&phys_free(c,3)&&phys_free(a,2)&&phys_free(b,3));
    assert(phys_alloc(8)==0x200000);
    printf("PASS: adjacent range merging and coalescing after out-of-order frees\n");
    MemoryDesc overlap[]={D(7,0x100000,8),D(2,0x104000,1)};
    assert(!phys_init(overlap,sizeof(overlap),sizeof(overlap[0]),0,0)&&!phys_alloc(1));
    MemoryDesc invalid[]={D(7,0xfffffffffffff000ULL,2)};
    assert(!phys_init(invalid,sizeof(invalid),sizeof(invalid[0]),0,0));
    assert(!phys_init(merged,sizeof(merged)-1,sizeof(merged[0]),0,0));
    assert(!phys_init(merged,sizeof(merged),sizeof(merged[0]),~0ULL-1,4));
    printf("PASS: rejected overlapping, overflowing, truncated maps and overflowing framebuffer\n");
    MemoryDesc lots[]={D(7,0x100000,2048)};
    assert(phys_init(lots,sizeof(lots),sizeof(lots[0]),0,0));
    u64 addresses[1024];
    for(unsigned i=0;i<1024;i++){addresses[i]=phys_alloc(1);assert(addresses[i]);}
    assert(!phys_alloc(1)&&phys_stats().free_pages==1024);
    for(unsigned i=0;i<1024;i++)assert(phys_free(addresses[i],1));
    assert(phys_alloc(2048)==0x100000&&phys_stats().free_pages==0);
    printf("PASS: allocation ledger capacity and recovery of all pages\n");
    return 0;
}
