#include "../src/service.h"
#include "../src/paging.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static u8 page[4096] __attribute__((aligned(4096)));
static unsigned allocs,frees,live,mounted,plan;
void *vm_service_alloc(void){if(live)return 0;allocs++;live=1;memset(page,0,sizeof(page));return page;}
int vm_service_free(void*p){assert(p==page&&live);live=0;frees++;memset(page,0,sizeof(page));return 1;}
RamStatus ram_status(void){return (RamStatus){.mounted=mounted,.state=plan?RAM_PLANNED:RAM_FORMATTED};}
unsigned ram_file_list(FatFile out[FAT_LIST_LIMIT]){out[0]=(FatFile){.bytes=123};out[1]=(FatFile){.bytes=456};return 2;}
int main(void){
 assert(service_status(0).state==SVC_STOPPED&&!service_index(0)&&!allocs);
 assert(!service_set_timeout(2)&&!service_set_timeout(601)&&service_set_timeout(3));
 mounted=1;plan=1;assert(!service_index(1)&&!allocs);plan=0;
 assert(service_index(10)&&allocs==1&&live&&service_status(10).files==2&&service_status(10).bytes==579);
 assert(!service_set_timeout(10));service_tick(309);assert(live);
 assert(service_index(309)&&allocs==1);service_tick(608);assert(live);
 assert(service_hold(608)&&!service_hold(608)&&!service_stop());
 service_tick(99999);assert(live&&service_status(99999).clients==1);
 assert(service_release(99999)&&!service_release(99999));service_tick(100298);assert(live);service_tick(100299);assert(!live&&frees==1);
 assert(service_index(100300)&&allocs==2&&service_stop()&&!live&&frees==2&&!service_stop());
 assert(service_status(100300).starts==2&&service_status(100300).stops==2);
 puts("PASS: no autostart, invalid/format-pending denial, cache hit, lease prevents idle/stop, release timeout, page reclaim and restart");
}
