#ifndef WAR_SOURCE_STORE_OBSERVER_H
#define WAR_SOURCE_STORE_OBSERVER_H
#include "guest_position_observer.h"

typedef struct {
    uint32_t linked, source, fields, offset, xyz[3];
    uint16_t identity;
    unsigned axis_mask, width;
} WarSourceStoreSample;

/* Follow the actual original lookup record, without interpreting class bytes
   as ownership. The original 8005EDE8 lookup requires a nonzero record+2C and
   reads source+D4. Observe only complete aligned XYZ word stores in guest RAM. */
static inline bool war_source_store_sample(const uint8_t *ram, size_t size,
        uint32_t linked, uint32_t offset, unsigned width,
        WarSourceStoreSample *output)
{
    size_t l, p;
    if (!output || (width != 4 && width != 8) || (offset & (width - 1u)) ||
        !war_position_span(ram, size, linked, 0xacu, &l) || !ram[l + 0x2cu])
        return false;
    WarSourceStoreSample sample = {0};
    sample.source = war_position_word(ram + l + 0xa8u);
    if (!war_position_span(ram, size, sample.source, 0xd8u, &p)) return false;
    if (offset > size - width) return false;
    for (unsigned n = 0; n < 3; ++n) {
        const size_t target = p + 0x70u + n * 4u;
        if (target >= offset && target + 4u <= offset + width)
            sample.axis_mask |= 1u << n;
    }
    if (!sample.axis_mask) return false;
    sample.width = width;
    sample.linked = linked; sample.offset = offset;
    sample.fields = war_position_word(ram + p + 0x14u);
    sample.identity = (uint16_t)((uint16_t)ram[p + 0xd4u] |
                                (uint16_t)ram[p + 0xd5u] << 8);
    for (unsigned n = 0; n < 3; ++n)
        sample.xyz[n] = war_position_word(ram + p + 0x70u + n * 4u);
    *output = sample;
    return true;
}
#endif
