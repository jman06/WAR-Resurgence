#ifndef WAR_PLAYER_MOTION_OBSERVER_H
#define WAR_PLAYER_MOTION_OBSERVER_H
#include "guest_position_observer.h"

enum { WAR_MOTION_NAME_BYTES = 32 };
typedef struct {
    uint32_t actor, command, stack, fields, command_index;
    uint16_t identity;
    int16_t link_index;
    uint32_t xyz[3], forward[3], left[3], delta[3];
    char name[WAR_MOTION_NAME_BYTES];
} WarMotionSample;

/* Read-only original 8007681C/8007697C operands. No floating point arithmetic,
 * device access, guest writes or native resume state. The original classifier
 * at 800765A8 selects class bytes 1..4; owner metadata is retained separately. */
static inline bool war_motion_sample(const uint8_t *ram, size_t size,
        uint32_t actor, uint32_t command, uint32_t stack, WarMotionSample *output)
{
    size_t a, s;
    if (!output || !war_position_span(ram, size, actor, 0xe8u, &a) ||
        !war_position_span(ram, size, stack, 0x38u, &s)) return false;
    WarMotionSample sample = {0};
    sample.fields = war_position_word(ram + a + 0x14u);
    const uint32_t category = (sample.fields >> 16) & 255u;
    if (category < 1u || category > 4u) return false;
    const uint32_t segment = command & 0xe0000000u;
    const size_t offset = command & 0x1fffffffu;
    if ((segment != 0x80000000u && segment != 0xa0000000u) || offset >= size)
        return false;
    bool terminated = false;
    for (size_t n = 0; n < WAR_MOTION_NAME_BYTES; ++n) {
        if (n >= size - offset) return false;
        const uint8_t value = ram[offset + n];
        if (!value) { terminated = true; break; }
        if (!((value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
              (value >= '0' && value <= '9') || value == '_' || value == '-' ||
              value == '.' || value == '/')) return false;
        sample.name[n] = (char)value;
    }
    if (!terminated) return false;
    sample.actor = actor; sample.command = command; sample.stack = stack;
    sample.identity = (uint16_t)((uint16_t)ram[a + 0xd4u] |
                               (uint16_t)ram[a + 0xd5u] << 8);
    const uint16_t index = (uint16_t)((uint16_t)ram[a + 0xd6u] |
                                    (uint16_t)ram[a + 0xd7u] << 8);
    sample.link_index = (int16_t)(index < 0x8000u ? (int32_t)index : (int32_t)index - 0x10000);
    sample.command_index = war_position_word(ram + a + 0xe4u);
    for (unsigned n = 0; n < 3; ++n) {
        sample.xyz[n] = war_position_word(ram + a + 0x70u + n * 4u);
        sample.forward[n] = war_position_word(ram + a + 0x64u + n * 4u);
        sample.left[n] = war_position_word(ram + a + 0x4cu + n * 4u);
        sample.delta[n] = war_position_word(ram + s + 0x10u + n * 4u);
    }
    *output = sample;
    return true;
}
#endif
