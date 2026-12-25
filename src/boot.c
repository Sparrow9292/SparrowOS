/* Sparrow OS: original UEFI handoff implementation. No UEFI SDK or runtime library. */
#include "boot.h"
#include "memory.h"
#define EFI_ABI __attribute__((ms_abi))
typedef u64 Status;
typedef struct { u32 a; u16 b,c; u8 d[8]; } Guid;
typedef struct { u64 signature; u32 revision,size,crc,reserved; } TableHeader;
typedef struct { TableHeader header; void *fn[44]; } BootServices;
typedef struct {
    TableHeader header;
    u16 *vendor; u32 revision;
    void *in_handle, *in, *out_handle, *out, *err_handle, *err;
    void *runtime; BootServices *boot;
    usize config_count; void *config;
} SystemTable;
typedef struct {
    u32 version, width, height, pixel_format;
    ColorMasks masks;
    u32 pitch;
} GraphicsInfo;
typedef struct {
    u32 max_mode, mode;
    GraphicsInfo *info;
    usize info_size;
    u64 framebuffer;
    usize framebuffer_size;
} GraphicsMode;
typedef struct { void *query,*set,*blt; GraphicsMode *mode; } Graphics;
typedef struct {
    u32 revision;void *parent,*system_table,*device,*file_path,*reserved;
    u32 options_size;void *options,*image_base;u64 image_size;
    u32 code_type,data_type;void *unload;
} LoadedImage;
typedef Status (EFI_ABI *HandleProtocol)(void*,const Guid*,void**);
typedef Status (EFI_ABI *LocateProtocol)(const Guid*,void*,void**);
typedef Status (EFI_ABI *MemoryMap)(usize*,void*,usize*,usize*,u32*);
typedef Status (EFI_ABI *ExitBoot)(void*,usize);
typedef Status (EFI_ABI *Watchdog)(usize,u64,usize,u16*);
typedef Status (EFI_ABI *PrintString)(void*,const u16*);
static const Guid loaded_guid = {0x5b1b31a1,0x9562,0x11d2,{0x8e,0x3f,0x00,0xa0,0xc9,0x69,0x72,0x3b}};
static const Guid graphics_guid = {0x9042a9de,0x23dc,0x4a38,{0x96,0xfb,0x7a,0xde,0xd0,0x80,0x51,0x6a}};
static u8 map_buffer[256*1024] __attribute__((aligned(16)));
static BootInfo handoff;
static const u16 boot_error[]={'S','p','a','r','r','o','w',' ','b','o','o','t',' ','e','r','r','o','r','\r','\n',0};
/* Emit a real 64-bit base relocation even if other references are RIP-relative. */
static void (*volatile kernel_entry)(BootInfo *) = enter_kernel;
static void diag(SystemTable *st) {
    if(st && st->out) {
        void **methods=(void**)st->out;
        ((PrintString)methods[1])(st->out,boot_error);
    }
}
EFI_ABI Status efi_main(void *image,SystemTable *st) {
    if(!st || !st->boot) return 1;
    BootServices *bs=st->boot;
    LoadedImage *li=0;
    if(((HandleProtocol)bs->fn[16])(image,&loaded_guid,(void**)&li)||!li||!li->image_base||!li->image_size){
        diag(st);return 1;
    }
    handoff.image_base=(u64)li->image_base;handoff.image_bytes=li->image_size;
    Graphics *g=0;
    (void)((Watchdog)bs->fn[29])(0,0,0,0);
    if(((LocateProtocol)bs->fn[37])(&graphics_guid,0,(void**)&g)==0 && g && g->mode && g->mode->info) {
        GraphicsMode *m=g->mode; GraphicsInfo *i=m->info;
        if(i->pixel_format <= 2 && i->width && i->height && i->pitch>=i->width &&
           i->pitch<16384 && i->height<16384 && (u64)i->pitch*i->height*4 <= m->framebuffer_size) {
            handoff.frame=m->framebuffer; handoff.frame_bytes=m->framebuffer_size;
            handoff.width=i->width; handoff.height=i->height; handoff.pitch=i->pitch;
            handoff.pixel_format=i->pixel_format; handoff.masks=i->masks;
        }
    }
    for(unsigned attempt=0;attempt<8;attempt++) {
        usize len=sizeof(map_buffer),key=0,desc_size=0; u32 version=0;
        Status s=((MemoryMap)bs->fn[4])(&len,map_buffer,&key,&desc_size,&version);
        if(s || desc_size<sizeof(MemoryDesc) || len>sizeof(map_buffer)) {
            if(attempt==0) diag(st);
            return s?s:1;
        }
        handoff.memory_map=map_buffer;handoff.memory_map_bytes=len;handoff.memory_desc_size=desc_size;
        handoff.ram_bytes=0; handoff.conventional_bytes=0; handoff.map_entries=0;
        for(usize pos=0;pos+sizeof(MemoryDesc)<=len;pos+=desc_size) {
            MemoryDesc *d=(MemoryDesc*)(map_buffer+pos);
            /* Count RAM-backed memory types; do not mistake MMIO for RAM. */
            if(d->type>=1 && d->type<=7) handoff.ram_bytes+=d->pages*4096ULL;
            if(d->type==7) handoff.conventional_bytes+=d->pages*4096ULL;
            handoff.map_entries++;
        }
        /* No firmware calls between obtaining the map and exiting. */
        s=((ExitBoot)bs->fn[26])(image,key);
        if(!s) kernel_entry(&handoff);
    }
    return 1;
}
