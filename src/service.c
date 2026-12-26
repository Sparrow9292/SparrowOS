/* On-demand native RAM file index service. It has no runnable background
 * thread; a supervisor-only mapped page is retained while clients need it,
 * then scrubbed/unmapped/freed. No work occurs on inactive tick checks. */
#include "service.h"
#include "paging.h"
typedef struct {FatFile files[FAT_LIST_LIMIT];unsigned count;u64 bytes;} Index;
_Static_assert(sizeof(Index)<=4096,"index page");
static Index *cache;
static u64 started,stopped,requests,last,timeout=SERVICE_DEFAULT_TICKS;
static unsigned clients,failed;
static int release_cache(void){
    if(!cache||clients||failed)return 0;
    if(!vm_service_free(cache)){failed=1;return 0;}
    cache=0;stopped++;return 1;
}
void service_tick(u64 now){
    if(cache&&!clients&&!failed&&now-last>=timeout)(void)release_cache();
}
ServiceStatus service_status(u64 now){
    ServiceStatus s={0};
    s.state=failed?SVC_ERROR:clients?SVC_HELD:cache?SVC_READY:SVC_STOPPED;
    s.clients=clients;s.starts=started;s.stops=stopped;s.requests=requests;s.timeout=timeout;
    if(cache&&!failed){s.files=cache->count;s.bytes=cache->bytes;
        if(!clients&&now-last<timeout)s.remaining=timeout-(now-last);
    }
    return s;
}
int service_index(u64 now){
    service_tick(now);
    RamStatus r=ram_status();if(failed||!r.mounted||r.state==RAM_PLANNED)return 0;
    if(!cache){cache=(Index*)vm_service_alloc();if(!cache)return 0;started++;}
    unsigned listed=ram_file_list(cache->files);cache->count=0;cache->bytes=0;
    for(unsigned i=0;i<listed;i++)if(!cache->files[i].directory){cache->count++;cache->bytes+=cache->files[i].bytes;}
    requests++;last=now;return 1;
}
int service_hold(u64 now){
    if(clients||!service_index(now))return 0;
    clients=1;return 1;
}
int service_release(u64 now){
    if(!cache||!clients||failed)return 0;
    clients=0;last=now;return 1;
}
int service_stop(void){return release_cache();}
int service_set_timeout(unsigned seconds){
    if(cache||failed||seconds<3||seconds>600)return 0;
    timeout=(u64)seconds*100;return 1;
}
