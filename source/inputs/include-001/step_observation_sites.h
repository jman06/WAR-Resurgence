/* Read-only PC membership for original observations. Non-code/alias PCs
 * always take the original complete path. Timers and IRQ checks remain on
 * every instruction; only irrelevant observation predicates are avoided. */
#ifndef WAR_STEP_OBSERVATION_SITES_H
#define WAR_STEP_OBSERVATION_SITES_H
#include <stdbool.h>
#include <stdint.h>
static const uint8_t war_step_observation_sites[32768] = {
    [2056] = 0x20,
    [2058] = 0x08,
    [2178] = 0x10,
    [2324] = 0x02,
    [2339] = 0x01,
    [7307] = 0x01, /* Original input update has completed both aim stores. */
    [7409] = 0x40,
    [7410] = 0x04,
    [10785] = 0x10,
    [11196] = 0x20,
    [11206] = 0x80,
    [15179] = 0x80,
    [15181] = 0x40,
    [16648] = 0xc0,
    [16649] = 0xff,
    [16650] = 0xff,
    [16651] = 0xff,
    [16652] = 0xff,
    [16653] = 0xff,
    [16654] = 0xff,
    [16655] = 0xff,
    [16656] = 0xff,
    [16657] = 0xff,
    [16658] = 0xff,
    [16659] = 0xff,
    [16660] = 0xff,
    [16661] = 0xff,
    [16662] = 0xff,
    [16663] = 0x07,
    [17110] = 0x04,
    [17653] = 0x04,
    [17654] = 0x10,
    [17657] = 0x02,
    [20595] = 0x01,
    [20597] = 0x40,
    [20626] = 0x02,
    [20633] = 0x80,
    [21967] = 0x80,
    [23071] = 0x08,
    [23077] = 0x08,
    [23197] = 0x80,
    [24099] = 0x08,
    [27553] = 0x20,
    [27601] = 0x02,
    [27607] = 0x11,
    [27608] = 0x80,
    [27610] = 0x10,
    [27658] = 0x24,
};
static inline bool war_step_has_observation(uint32_t pc)
{
    if (pc<UINT32_C(0x80000000) || pc>=UINT32_C(0x80100000)) return true;
    const uint32_t index=(pc-UINT32_C(0x80000000))>>2;
    return (war_step_observation_sites[index>>3] & (1u<<(index&7))) != 0;
}
#endif
