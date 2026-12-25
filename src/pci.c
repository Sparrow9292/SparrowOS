#include "pci.h"
static inline void out32(u16 p,u32 v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p));}
static inline u32 in32(u16 p){u32 v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p));return v;}
static inline void out16(u16 p,u16 v){__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p));}
u32 pci_read(unsigned d,unsigned f,unsigned reg){
    if(d>=32||f>=8||reg>=256)return ~0u;
    out32(0xcf8,0x80000000u|(d<<11)|(f<<8)|(reg&0xfc));return in32(0xcfc);
}
void pci_write(unsigned d,unsigned f,unsigned reg,u32 v){
    if(d>=32||f>=8||reg>=256||(reg&3))return;
    out32(0xcf8,0x80000000u|(d<<11)|(f<<8)|reg);out32(0xcfc,v);
}
void pci_enable_dma(unsigned d,unsigned f){
    if(d>=32||f>=8)return;
    u16 v=(u16)pci_read(d,f,4);
    out32(0xcf8,0x80000000u|(d<<11)|(f<<8)|4);out16(0xcfc,(u16)(v|6u));
}
