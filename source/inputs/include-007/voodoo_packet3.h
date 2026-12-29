#ifndef WAR_VOODOO_PACKET3_H
#define WAR_VOODOO_PACKET3_H
#include <stdbool.h>
#include <stdint.h>
enum { WAR_TYPE3_MAX_VERTICES = 15, WAR_TYPE3_MAX_WORDS = 218 };
typedef struct {
    float x, y, r, g, b, a, z, wb, w0, s0, t0, w1, s1, t1;
} WarSetupVertex;
typedef struct {
    uint32_t mode;
    unsigned command, count, words;
    WarSetupVertex vertex[WAR_TYPE3_MAX_VERTICES];
} WarPacket3;
bool war_packet3_length(uint32_t header, unsigned *words);
bool war_packet3_decode(const uint32_t *words, unsigned count, WarPacket3 *packet);
#endif
