#ifndef WAR_VOODOO_SCANOUT_H
#define WAR_VOODOO_SCANOUT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Caller owns bounded storage. No framebuffer or CLUT pointer is retained.
   Colors are 0x00RRGGBB for the Windows 32-bit DIB and scanout BMP. */
typedef struct {
    uint32_t pens[65536];
    uint32_t clut[33];
    bool ready, gamma;
} WarScanout;

uint32_t war_scanout_raw(uint16_t pixel);
bool war_scanout_update(WarScanout *out,const uint32_t *clut,size_t entries,bool gamma);
#endif
