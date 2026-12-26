#ifndef SPARROW_SERVICE_H
#define SPARROW_SERVICE_H
#include "ramformat.h"
#define SERVICE_DEFAULT_TICKS 30000ULL
enum {SVC_STOPPED,SVC_READY,SVC_HELD,SVC_ERROR};
typedef struct {unsigned state,files,clients;u64 bytes,starts,stops,requests,timeout,remaining;} ServiceStatus;
ServiceStatus service_status(u64 now);
int service_index(u64 now);
int service_hold(u64 now);
int service_release(u64 now);
int service_stop(void);
void service_tick(u64 now);
int service_set_timeout(unsigned seconds);
#endif
