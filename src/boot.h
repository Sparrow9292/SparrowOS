#ifndef SPARROW_BOOT_H
#define SPARROW_BOOT_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned long usize;
typedef struct { u32 red,green,blue,reserved; } ColorMasks;
typedef struct {
    u64 frame, frame_bytes, ram_bytes, conventional_bytes;
    u64 image_base,image_bytes;
    u32 width, height, pitch, pixel_format;
    ColorMasks masks;
    u32 map_entries;
    const void *memory_map;
    usize memory_map_bytes, memory_desc_size;
} BootInfo;
void enter_kernel(BootInfo *info) __attribute__((noreturn));
void kernel_main(const BootInfo *info) __attribute__((noreturn));
#endif
