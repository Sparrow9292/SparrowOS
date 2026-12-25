#ifndef SPARROW_PCI_H
#define SPARROW_PCI_H
#include "boot.h"
/* PCI configuration mechanism 1, bus zero in this preview. */
u32 pci_read(unsigned device,unsigned function,unsigned reg);
void pci_write(unsigned device,unsigned function,unsigned reg,u32 value);
void pci_enable_dma(unsigned device,unsigned function);
#endif
