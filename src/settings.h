#ifndef SPARROW_SETTINGS_H
#define SPARROW_SETTINGS_H
#include "boot.h"
#define SETTINGS_SECTORS 2048u
#define SETTINGS_THEME_COUNT 5u
enum {SETTINGS_OFF, SETTINGS_EMPTY, SETTINGS_RESTORED, SETTINGS_SAVED, SETTINGS_INVALID};
typedef struct {unsigned state,theme;u32 sequence;} SettingsStatus;
int settings_decode(const u8 b[512],SettingsStatus *out);
int settings_encode(u8 b[512],unsigned theme,u32 sequence);
void settings_init(void);
SettingsStatus settings_status(void);
int settings_save(unsigned theme);
#ifdef SPARROW_SETTINGS_LAB
int sata_settings_open(void);
int sata_settings_read(unsigned slot,u8 b[512]);
int sata_settings_write(unsigned slot,const u8 b[512]);
#endif
#endif
