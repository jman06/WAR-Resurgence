#include "voodoo_scanout.h"
#include <string.h>

static unsigned expand5(unsigned c) { return (c<<3)|(c>>2); }
static unsigned expand6(unsigned c) { return (c<<2)|(c>>4); }

uint32_t war_scanout_raw(uint16_t pixel)
{
    return (expand5(pixel>>11)<<16)|(expand6((pixel>>5)&63)<<8)|expand5(pixel&31);
}
static unsigned interpolate(const uint32_t *clut,unsigned color,unsigned shift)
{
    const unsigned point=color>>3, fraction=color&7;
    const unsigned a=(clut[point]>>shift)&255, b=(clut[point+1]>>shift)&255;
    return (a*(8-fraction)+b*fraction)>>3;
}
bool war_scanout_update(WarScanout *out,const uint32_t *clut,size_t entries,bool gamma)
{
    if (!out || !clut || entries!=33) return false;
    for (unsigned n=0;n<33;++n) if (clut[n]&0xff000000u) return false;
    if (out->ready && out->gamma==gamma && !memcmp(out->clut,clut,sizeof out->clut)) return true;
    unsigned red[32],green[64],blue[32];
    for (unsigned n=0;n<32;++n) {
        red[n]=gamma ? interpolate(clut,expand5(n),16) : expand5(n);
        blue[n]=gamma ? interpolate(clut,expand5(n),0) : expand5(n);
    }
    for (unsigned n=0;n<64;++n)
        green[n]=gamma ? interpolate(clut,expand6(n),8) : expand6(n);
    for (unsigned n=0;n<65536;++n)
        out->pens[n]=(red[n>>11]<<16)|(green[(n>>5)&63]<<8)|blue[n&31];
    memcpy(out->clut,clut,sizeof out->clut);
    out->gamma=gamma; out->ready=true;
    return true;
}
