/* Original Sparrow OS physical page allocator. Only UEFI conventional RAM is eligible. */
#include "memory.h"
#define MAX_EXTENTS 8192u
#define MAX_LIVE 1024u
typedef struct { u64 base,pages; } Extent;
static Extent free_list[MAX_EXTENTS],live[MAX_LIVE];
static usize count;
static PhysStats stats;
static int ready;
static u64 end(Extent e){return e.base+e.pages*PAGE_SIZE;}
static int insert(Extent e){
    if(!e.pages)return 1;
    usize i=0;
    while(i<count&&free_list[i].base<e.base)i++;
    if(i&&end(free_list[i-1])>e.base)return 0;
    if(i<count&&end(e)>free_list[i].base)return 0;
    if(i&&end(free_list[i-1])==e.base){
        free_list[i-1].pages+=e.pages;
        if(i<count&&end(free_list[i-1])==free_list[i].base){
            free_list[i-1].pages+=free_list[i].pages;
            for(usize j=i+1;j<count;j++)free_list[j-1]=free_list[j];
            count--;
        }
        return 1;
    }
    if(i<count&&end(e)==free_list[i].base){
        free_list[i].base=e.base;free_list[i].pages+=e.pages;return 1;
    }
    if(count==MAX_EXTENTS)return 0;
    for(usize j=count;j>i;j--)free_list[j]=free_list[j-1];
    free_list[i]=e;count++;return 1;
}
static int add_range(u64 lo,u64 hi,u64 f_lo,u64 f_hi){
    if(lo<0x100000ULL)lo=0x100000ULL;
    if(hi<=lo)return 1;
    /* Framebuffer exclusion is conservative even if firmware marks it incorrectly. */
    if(f_hi>f_lo&&lo<f_hi&&hi>f_lo){
        if(lo<f_lo&&!add_range(lo,f_lo,0,0))return 0;
        if(hi>f_hi&&!add_range(f_hi,hi,0,0))return 0;
        return 1;
    }
    Extent e={lo,(hi-lo)/PAGE_SIZE};
    if(!insert(e))return 0;
    stats.total_pages+=e.pages;stats.free_pages+=e.pages;return 1;
}
int phys_init(const void *map,usize bytes,usize stride,u64 frame,u64 frame_bytes){
    count=0;stats=(PhysStats){0,0,0};ready=0;
    for(usize i=0;i<MAX_LIVE;i++)live[i]=(Extent){0,0};
    if(!map||stride<sizeof(MemoryDesc)||!bytes||bytes%stride)return 0;
    u64 f_lo=frame&~(PAGE_SIZE-1),f_hi=0;
    if(frame_bytes){
        if(frame>~0ULL-frame_bytes||frame+frame_bytes>~0ULL-(PAGE_SIZE-1))return 0;
        f_hi=(frame+frame_bytes+PAGE_SIZE-1)&~(PAGE_SIZE-1);
    }
    /* Reject invalid or overlapping physical descriptors, including reserved ones. */
    for(usize i=0;i<bytes;i+=stride){
        const MemoryDesc *d=(const MemoryDesc*)((const u8*)map+i);
        if(d->pages&&(d->physical%PAGE_SIZE||d->pages>(~0ULL-d->physical)/PAGE_SIZE))return 0;
        if(!d->pages)continue;
        u64 de=d->physical+d->pages*PAGE_SIZE;
        for(usize j=0;j<i;j+=stride){
            const MemoryDesc *p=(const MemoryDesc*)((const u8*)map+j);
            if(p->pages&&d->physical<p->physical+p->pages*PAGE_SIZE&&p->physical<de)return 0;
        }
        if(d->type==7&&!add_range(d->physical,de,f_lo,f_hi))return 0;
    }
    ready=stats.total_pages!=0;return ready;
}
u64 phys_alloc(u64 pages){
    if(!ready||!pages||pages>stats.free_pages)return 0;
    usize slot=0;
    while(slot<MAX_LIVE&&live[slot].pages)slot++;
    if(slot==MAX_LIVE)return 0;
    for(usize i=0;i<count;i++)if(free_list[i].pages>=pages){
        u64 address=free_list[i].base;
        live[slot]=(Extent){address,pages};
        free_list[i].base+=pages*PAGE_SIZE;free_list[i].pages-=pages;
        if(!free_list[i].pages){for(usize j=i+1;j<count;j++)free_list[j-1]=free_list[j];count--;}
        stats.free_pages-=pages;stats.live_allocations++;return address;
    }
    return 0;
}
int phys_free(u64 address,u64 pages){
    if(!ready||!address||!pages)return 0;
    for(usize i=0;i<MAX_LIVE;i++)if(live[i].base==address&&live[i].pages==pages){
        if(!insert(live[i]))return 0;
        live[i]=(Extent){0,0};stats.free_pages+=pages;stats.live_allocations--;return 1;
    }
    return 0;
}
PhysStats phys_stats(void){return ready?stats:(PhysStats){0,0,0};}
