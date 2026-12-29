#ifndef CABINET_INPUT_H
#define CABINET_INPUT_H

#include <stdint.h>

typedef struct {
    int forward, back, left, right, fire, discard, jump, view;
    int32_t mouse_dx, mouse_dy;
    int coin, start, service;
} WarInput;

typedef struct {
    uint16_t digital;
    uint8_t x, y;
    uint16_t system;
} CabinetInput;

enum { WAR_PLAYER1_MASK = 0x0ff0, WAR_SYSTEM_MASK = 0x0015,
       WAR_MOUSE_SENSITIVITY_DEFAULT = 4, WAR_MOUSE_SENSITIVITY_MAX = 32 };

static inline uint8_t war_mouse_axis_scaled(int32_t delta, unsigned sensitivity)
{
    const int64_t value = 128 + (int64_t)delta * sensitivity;
    return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

/* Cabinet bits are active low. Sensitivity is bounded before multiplication. */
static inline CabinetInput war_input_scaled(WarInput input, unsigned sensitivity)
{
    CabinetInput out = {UINT16_MAX, 128, 128, UINT16_MAX};
    if (!sensitivity || sensitivity > WAR_MOUSE_SENSITIVITY_MAX) return out;
    if (input.fire)    out.digital &= (uint16_t)~0x0010;
    if (input.discard) out.digital &= (uint16_t)~0x0020;
    if (input.jump)    out.digital &= (uint16_t)~0x0040;
    if (input.view)    out.digital &= (uint16_t)~0x0080;
    if (input.forward) out.digital &= (uint16_t)~0x0100;
    if (input.back)    out.digital &= (uint16_t)~0x0200;
    if (input.left)    out.digital &= (uint16_t)~0x0400;
    if (input.right)   out.digital &= (uint16_t)~0x0800;
    if (input.coin)  out.system &= (uint16_t)~0x0001;
    if (input.start) out.system &= (uint16_t)~0x0004;
    if (input.service) out.system &= (uint16_t)~0x0010;
    out.x = war_mouse_axis_scaled(input.mouse_dx, sensitivity);
    out.y = war_mouse_axis_scaled(input.mouse_dy, sensitivity);
    return out;
}

static inline CabinetInput war_input(WarInput input)
{
    return war_input_scaled(input, WAR_MOUSE_SENSITIVITY_DEFAULT);
}

#endif
