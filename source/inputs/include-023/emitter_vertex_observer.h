#ifndef WAR_EMITTER_VERTEX_OBSERVER_H
#define WAR_EMITTER_VERTEX_OBSERVER_H
#include "guest_position_observer.h"

/* Original 80085AA4..80085ABC reads these source words before projection.
 * This captures hardware-input evidence, not CPU/RAM resume state. */
typedef struct {
    uint32_t source;
    uint32_t input[9]; /* source+10..30, including original reciprocal at +1C. */
    bool negative_wb;
    uint32_t loaded[7];
    bool loaded_valid;
} WarEmitterVertex;

static inline bool war_emitter_vertex_read(const uint8_t *ram,size_t size,
        uint32_t source,WarEmitterVertex *output)
{
    size_t offset;
    if (!output || !war_position_span(ram,size,source,0x34u,&offset)) return false;
    WarEmitterVertex sample={0};sample.source=source;
    for (unsigned n=0;n<9;++n) sample.input[n]=war_position_word(ram+offset+0x10u+n*4u);
    sample.negative_wb=(sample.input[3]&0x80000000u)!=0;
    *output=sample;
    return true;
}
/* At 80085AC8 all seven original operands have actually been loaded into
 * FPRs. Keep those values separate from RAM, which can change over an IRQ. */
static inline bool war_emitter_vertex_read_loaded(const uint8_t *ram,size_t size,
        uint32_t source,const uint32_t *loaded,size_t count,WarEmitterVertex *output)
{
    WarEmitterVertex sample;
    if (!output || !loaded || count!=7 || !war_emitter_vertex_read(ram,size,source,&sample)) return false;
    memcpy(sample.loaded,loaded,sizeof sample.loaded);
    sample.loaded_valid=true;
    sample.negative_wb=(loaded[2]&0x80000000u)!=0;
    *output=sample;
    return true;
}
#endif
