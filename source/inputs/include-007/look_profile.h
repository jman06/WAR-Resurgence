#ifndef WAR_LOOK_PROFILE_H
#define WAR_LOOK_PROFILE_H
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    WAR_LOOK_PC_DEFAULT, WAR_LOOK_PC_ARCADE_FEEL, WAR_LOOK_GAMEPAD,
    WAR_LOOK_ARCADE_STICK, WAR_LOOK_PRESET_COUNT
} WarLookPreset;

typedef struct {
    bool invert_y,explicit_invert_y;
    unsigned preset,seen_presets;
} WarLookProfile;

static inline WarLookProfile war_look_defaults(void)
{ return (WarLookProfile){.preset=WAR_LOOK_PC_DEFAULT,.seen_presets=1u}; }

static inline bool war_look_profile_valid(const WarLookProfile *p)
{
    return p && p->preset<WAR_LOOK_PRESET_COUNT && p->seen_presets<16u &&
        (p->seen_presets&(1u<<p->preset));
}

static inline bool war_look_select_preset(WarLookProfile *p,WarLookPreset preset)
{
    if (!war_look_profile_valid(p) || (unsigned)preset>=WAR_LOOK_PRESET_COUNT) return false;
    const unsigned bit=1u<<(unsigned)preset;
    if (!(p->seen_presets&bit) && !p->explicit_invert_y)
        p->invert_y=preset==WAR_LOOK_ARCADE_STICK;
    p->seen_presets|=bit;p->preset=(unsigned)preset;
    return true;
}

static inline bool war_look_set_invert_y(WarLookProfile *p,bool invert_y)
{
    if (!war_look_profile_valid(p)) return false;
    p->invert_y=invert_y;p->explicit_invert_y=true;
    return true;
}

/* Shared post-processing boundary. Negate after widening, including INT32_MIN. */
static inline int64_t war_look_pitch_final(int32_t pitch,bool invert_y)
{ return invert_y?-(int64_t)pitch:(int64_t)pitch; }

/* Original ADC bridge; no camera address, angle, movement or yaw is modified. */
static inline uint8_t war_look_encode_pitch(int32_t pitch,bool invert_y,bool reserve_deadzone)
{
    int64_t final=war_look_pitch_final(pitch,invert_y);
    const int minimum=reserve_deadzone?-118:-128,maximum=reserve_deadzone?117:127;
    if (final<minimum) final=minimum;
    if (final>maximum) final=maximum;
    const int offset=reserve_deadzone?(final<0?-10:final>0?10:0):0;
    return (uint8_t)(128+final+offset);
}
#endif
