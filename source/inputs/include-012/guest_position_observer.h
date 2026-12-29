#ifndef WAR_GUEST_POSITION_OBSERVER_H
#define WAR_GUEST_POSITION_OBSERVER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Read-only original dispatch evidence. No guest/device reads or writes.
 * Addresses and fields follow 800123EC..80012460 in the original payload. */
typedef enum {
    WAR_POSITION_INVALID, WAR_POSITION_NO_CHILD, WAR_POSITION_NO_LINK,
    WAR_POSITION_VALID
} WarPositionStatus;

typedef struct {
    uint32_t actor, child, linked, source, fields;
    uint32_t actor_xyz[3], child_xyz[3], source_xyz[3];
    int16_t link_index;
    bool copied_xyz_equal;
} WarPositionSample;

static inline bool war_position_span(const uint8_t *ram, size_t size,
                                     uint32_t address, size_t bytes,
                                     size_t *offset)
{
    if (!ram || !offset || !size || size > 8u * 1024u * 1024u || !bytes ||
        bytes > size || (address & 3u)) return false;
    const uint32_t segment = address & 0xe0000000u;
    if (segment != 0x80000000u && segment != 0xa0000000u) return false;
    const size_t value = address & 0x1fffffffu;
    if (value > size - bytes) return false;
    *offset = value;
    return true;
}

static inline uint32_t war_position_word(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline WarPositionStatus war_position_sample(const uint8_t *ram,
        size_t size, uint32_t actor, uint32_t linked, WarPositionSample *output)
{
    size_t a, c, l, p;
    if (!output || !war_position_span(ram, size, actor, 0xe0u, &a))
        return WAR_POSITION_INVALID;
    WarPositionSample sample = {0};
    sample.actor = actor;
    sample.fields = war_position_word(ram + a + 0x14u);
    sample.child = war_position_word(ram + a + 0x10u);
    /* Retain signed original LH semantics without an out-of-range cast. */
    const uint16_t index = (uint16_t)((uint16_t)ram[a + 0xd6u] |
                                    (uint16_t)ram[a + 0xd7u] << 8);
    const int32_t signed_index = index < 0x8000u ? index : (int32_t)index - 0x10000;
    sample.link_index = (int16_t)signed_index;
    for (unsigned n = 0; n < 3; ++n)
        sample.actor_xyz[n] = war_position_word(ram + a + 0x70u + n * 4u);
    if (!sample.child) {
        *output = sample;
        return WAR_POSITION_NO_CHILD;
    }
    if (!war_position_span(ram, size, sample.child, 0x4cu, &c))
        return WAR_POSITION_INVALID;
    for (unsigned n = 0; n < 3; ++n)
        sample.child_xyz[n] = war_position_word(ram + c + 0x3cu + n * 4u);
    if (sample.link_index < 0 || !linked) {
        *output = sample;
        return WAR_POSITION_NO_LINK;
    }
    if (!war_position_span(ram, size, linked, 0xacu, &l))
        return WAR_POSITION_INVALID;
    sample.linked = linked;
    sample.source = war_position_word(ram + l + 0xa8u);
    if (!sample.source) {
        *output = sample;
        return WAR_POSITION_NO_LINK;
    }
    if (!war_position_span(ram, size, sample.source, 0x7cu, &p))
        return WAR_POSITION_INVALID;
    for (unsigned n = 0; n < 3; ++n)
        sample.source_xyz[n] = war_position_word(ram + p + 0x70u + n * 4u);
    sample.copied_xyz_equal = memcmp(sample.child_xyz, sample.source_xyz,
                                   sizeof sample.child_xyz) == 0;
    *output = sample;
    return WAR_POSITION_VALID;
}
#endif
