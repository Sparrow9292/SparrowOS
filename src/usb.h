#ifndef SPARROW_USB_H
#define SPARROW_USB_H
#include "boot.h"
typedef struct {u8 config,interface,bulk_in,bulk_out;u16 in_packet,out_packet;} UsbMsc;
int usb_parse_msc(const u8 *data,usize length,UsbMsc *out);
unsigned usb_stage(void);
int usb_csw(const u8 *data,usize length,u32 tag,u32 requested);
#endif
