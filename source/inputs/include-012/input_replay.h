#ifndef WAR_INPUT_REPLAY_H
#define WAR_INPUT_REPLAY_H
#include "cabinet_input.h"
#include <stdbool.h>

enum { WAR_INPUT_REPLAY_LIMIT = 4096 };
typedef struct { uint64_t instructions; CabinetInput input; } WarInputEvent;
typedef struct {
    WarInputEvent events[WAR_INPUT_REPLAY_LIMIT];
    unsigned count, next;
    CabinetInput current;
} WarInputReplay;

/* Bounded text: decimal instruction threshold, hex pressed IN1/SYSTEM masks,
   decimal ADC X/Y. Strictly increasing thresholds; comments begin with #. */
bool war_input_replay_load(WarInputReplay *replay, const char *path);
/* Called once per original digital poll. At most one transition per poll.
   Replay durations must span the game's original two-poll debounce. */
bool war_input_replay_sample(WarInputReplay *replay, uint64_t instructions, CabinetInput *input);
#endif
