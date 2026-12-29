#ifndef WAR_FRAME_AUX_CAPTURE_H
#define WAR_FRAME_AUX_CAPTURE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Copy physical scanout-aligned auxiliary words into caller-owned, disjoint
   capture storage. Validate complete spans before any writes. No pointer persists. */
static inline bool war_frame_aux_copy(uint16_t *out,size_t capacity,const uint16_t *ram,
    size_t words,unsigned plane,unsigned width,unsigned height,unsigned stride)
{
    if (!out || !ram || !width || !height || width>1024 || height>1024 ||
        stride<width || !plane || words>1048576 || plane>words/3 ||
        (uint64_t)(height-1)*stride+width>plane || (uint64_t)width*height>capacity) return false;
    for (unsigned y=0;y<height;++y)
        memcpy(out+(size_t)y*width,ram+2u*plane+(size_t)y*stride,(size_t)width*sizeof(*out));
    return true;
}
#endif
