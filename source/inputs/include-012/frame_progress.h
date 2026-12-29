/* Read-only framebuffer comparison with caller-owned bounded storage. */
#ifndef WAR_FRAME_PROGRESS_H
#define WAR_FRAME_PROGRESS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef struct {
    uint16_t *pixels;
    size_t capacity;
    unsigned width,height;
    bool initialized;
} WarFrameProgress;
static inline bool war_frame_progress_compare(WarFrameProgress *state,
    const uint16_t *pixels,size_t available,unsigned width,unsigned height,
    unsigned stride,bool *changed)
{
    if (!state || !state->pixels || !pixels || !changed || !width || !height ||
        width>1024 || height>1024 || stride<width || stride>1024 ||
        (size_t)width*height>state->capacity ||
        (size_t)(height-1)*stride+width>available) return false;
    bool different=!state->initialized || state->width!=width || state->height!=height;
    for(unsigned y=0;y<height;++y) {
        uint16_t *previous=state->pixels+(size_t)y*width;
        const uint16_t *current=pixels+(size_t)y*stride;
        if (different || memcmp(previous,current,(size_t)width*sizeof(*pixels))) {
            different=true;
            memcpy(previous,current,(size_t)width*sizeof(*pixels));
        }
    }
    state->width=width;state->height=height;state->initialized=true;
    *changed=different;return true;
}
#endif
