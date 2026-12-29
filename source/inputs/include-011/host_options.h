#ifndef WAR_HOST_OPTIONS_H
#define WAR_HOST_OPTIONS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "look_profile.h"

typedef struct {
    unsigned aspect, width, volume;
    bool muted,fullscreen;
    bool smooth_upscale; /* Host presentation only; original pixels stay intact. */
    unsigned mouse_divisor,menu_mouse_divisor;
    WarLookProfile look;
    /* Offline preferences. These do not enable carrier or modify guest NVRAM. */
    bool lan_server;
    unsigned lan_group;
    bool absolute_recenter;
    bool split_axes;
    unsigned split_window_ms,split_full_speed;
} WarHostOptions;
enum { WAR_HOST_SETTINGS_CAPACITY = 384 };
typedef struct { int x,y,width,height; } WarViewport;
WarHostOptions war_host_defaults(void);
/* PDF tuning changes look conversion only; mappings and inversion stay owned by the player. */
bool war_host_apply_pdf_mouse(WarHostOptions *options);
bool war_host_valid(const WarHostOptions *options);
bool war_host_decode(WarHostOptions *options,const char *text,size_t bytes);
bool war_host_encode(const WarHostOptions *options,char *text,size_t capacity);
/* The original 512x256 scanout uses non-square pixels on a 4:3 screen. */
bool war_host_viewport(const WarHostOptions *options,int width,int height,
                      unsigned source_width,unsigned source_height,WarViewport *out);
bool war_host_scale_pcm(int16_t *out,size_t capacity,const int16_t *in,
                        size_t samples,unsigned volume,bool muted);
#endif
