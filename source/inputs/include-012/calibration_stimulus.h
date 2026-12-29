/* Bounded physical ADC stimuli; never writes guest calibration or flags. */
#ifndef WAR_CALIBRATION_STIMULUS_H
#define WAR_CALIBRATION_STIMULUS_H
#include "cabinet_input.h"
#include <stdbool.h>

enum { WAR_CALIBRATION_STAGE_POLLS = 64, WAR_CALIBRATION_TOTAL_POLLS = 320 };
typedef struct {
    unsigned polls;
    bool started;
} WarCalibrationStimulus;

static inline bool war_calibration_active(const WarCalibrationStimulus *state)
{
    return state && state->started && state->polls < WAR_CALIBRATION_TOTAL_POLLS;
}

static inline bool war_calibration_start(WarCalibrationStimulus *state)
{
    if (!state || state->started) return false;
    state->polls = 0;
    state->started = true;
    return true;
}

/* Advance once per original two-axis ADC polling call. Continuing after the
   original UI's minimal range check lets both extrema and final center occur.
   Digital coin/start/player button levels are retained exactly. */
static inline bool war_calibration_sample(WarCalibrationStimulus *state, CabinetInput *sample)
{
    static const uint8_t positions[5][2] = {
        {16,128}, {240,128}, {128,16}, {128,240}, {128,128}
    };
    if (!sample || !war_calibration_active(state)) return false;
    const unsigned stage = state->polls / WAR_CALIBRATION_STAGE_POLLS;
    if (stage >= 5) return false;
    sample->x = positions[stage][0];
    sample->y = positions[stage][1];
    ++state->polls;
    return true;
}
#endif
