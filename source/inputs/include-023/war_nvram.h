#ifndef WAR_NVRAM_H
#define WAR_NVRAM_H
#include <stdbool.h>
#include <stdint.h>
#define WAR_NVRAM_BYTES 0x7ff0u
/* Preserve battery-backed bytes; live RTC/watchdog registers are excluded. */
bool war_nvram_load(const char *path,uint8_t timekeeper[0x8000]);
bool war_nvram_save(const char *path,const uint8_t timekeeper[0x8000]);
#endif
