/* Voodoo 2 FIFO type 3, following bundled voodoo2-reference.txt:219,401.
 * The reference is BSD-3-Clause, copyright Aaron Giles. */
#include "voodoo_packet3.h"
#include <math.h>
#include <string.h>

bool war_packet3_length(uint32_t header, unsigned *words)
{
    const unsigned code = (header >> 3) & 7u, vertices = (header >> 6) & 15u;
    /* Reserved bits, unknown commands and incomplete independent triangles. */
    if (!words || (header & 7u) != 3 || (header & 0x0c3c0000u) || code > 2 ||
        !vertices || (!code && vertices % 3)) return false;
    unsigned per = 2;
    if (header & (1u << 28)) per += ((header >> 10) & 3u) != 0;
    else per += 3u * ((header >> 10) & 1u) + ((header >> 11) & 1u);
    per += ((header >> 12) & 1u) + ((header >> 13) & 1u) + ((header >> 14) & 1u) +
           2u * ((header >> 15) & 1u) + ((header >> 16) & 1u) + 2u * ((header >> 17) & 1u);
    *words = 1u + vertices * per + (header >> 29);
    return *words <= WAR_TYPE3_MAX_WORDS;
}

static float as_float(uint32_t word)
{
    float value;
    memcpy(&value, &word, sizeof value);
    return value;
}

bool war_packet3_decode(const uint32_t *words, unsigned count, WarPacket3 *packet)
{
    unsigned required;
    if (!words || !packet || !count || !war_packet3_length(words[0], &required) || count != required)
        return false;
    WarPacket3 decoded = {0};
    const uint32_t header = words[0];
    decoded.mode = ((header >> 10) & 255u) | (((header >> 22) & 15u) << 16);
    decoded.command = (header >> 3) & 7u;
    decoded.count = (header >> 6) & 15u;
    decoded.words = required;
    unsigned cursor = 1;
    for (unsigned i = 0; i < decoded.count; ++i) {
        WarSetupVertex *v = &decoded.vertex[i];
        v->x = as_float(words[cursor++]); v->y = as_float(words[cursor++]);
        if (header & (1u << 28)) {
            if (decoded.mode & 3u) {
                const uint32_t argb = words[cursor++];
                if (decoded.mode & 1u) { v->r = (argb >> 16) & 255u; v->g = (argb >> 8) & 255u; v->b = argb & 255u; }
                if (decoded.mode & 2u) v->a = argb >> 24;
            }
        } else {
            if (decoded.mode & 1u) {
                v->r = as_float(words[cursor++]); v->g = as_float(words[cursor++]); v->b = as_float(words[cursor++]);
            }
            if (decoded.mode & 2u) v->a = as_float(words[cursor++]);
        }
        if (decoded.mode & 4u) v->z = as_float(words[cursor++]);
        if (decoded.mode & 8u) v->wb = v->w0 = v->w1 = as_float(words[cursor++]);
        if (decoded.mode & 16u) v->w0 = v->w1 = as_float(words[cursor++]);
        if (decoded.mode & 32u) {
            v->s0 = v->s1 = as_float(words[cursor++]); v->t0 = v->t1 = as_float(words[cursor++]);
        }
        if (decoded.mode & 64u) v->w1 = as_float(words[cursor++]);
        if (decoded.mode & 128u) { v->s1 = as_float(words[cursor++]); v->t1 = as_float(words[cursor++]); }
        const float fields[] = {v->x,v->y,v->r,v->g,v->b,v->a,v->z,v->wb,v->w0,v->s0,v->t0,v->w1,v->s1,v->t1};
        for (unsigned field = 0; field < sizeof fields / sizeof fields[0]; ++field)
            if (!isfinite(fields[field])) return false;
    }
    if (cursor + (header >> 29) != count) return false;
    *packet = decoded;
    return true;
}
