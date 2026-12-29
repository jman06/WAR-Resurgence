/* Read-only classification of original progress; never writes guest state. */
#ifndef WAR_MANUAL_SESSION_H
#define WAR_MANUAL_SESSION_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct { bool world_seen, gameplay; } WarManualSession;

static inline bool war_manual_trace_take(unsigned *reports)
{
    if (!reports || *reports >= 4096u) return false;
    ++*reports;
    return true;
}

static inline bool war_manual_world(WarManualSession *s, const uint8_t *path, size_t size)
{
    /* Accept only the observed original eNmN/worlds.rom naming convention. */
    if (!s || !path || size != 15 || path[0] != 'e' || path[1] < '1' || path[1] > '9' ||
        path[2] != 'm' || path[3] < '1' || path[3] > '9' ||
        memcmp(path + 4, "/worlds.rom", 11)) return false;
    s->world_seen = true;
    s->gameplay = false;
    return true;
}

static inline bool war_manual_scene(WarManualSession *s, uint32_t mode)
{
    if (!s || !(mode == 3 || mode == 6 || (mode >= 0x2b75 && mode <= 0x2b7a))) return false;
    s->world_seen = s->gameplay = false;
    return true;
}

static inline bool war_manual_actor(WarManualSession *s, uint32_t fields)
{
    if (!s || !s->world_seen || s->gameplay || ((fields >> 16) & 255u) != 5u || fields >> 24) return false;
    s->gameplay = true;
    return true;
}
#endif
