#ifndef WIN32_INPUT_H
#define WIN32_INPUT_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include "cabinet_input.h"

typedef struct {
    uint64_t clock_frequency,clock_last_ms,clock_failures;
    bool clock_initialized;
    /* Known echo locations outlive the one-packet pending warp. */
    bool warp_echo_valid,legacy_warp_echo_valid;
    WarInput pending;
    bool character_selection;
    int menu_left,menu_right,menu_up,menu_down;
    uint16_t pulse_menu,pulse_menu_second;
    bool focused,discard_capture_motion,discard_legacy_capture_motion;
    unsigned suppressed_buttons;
    uint16_t pulse_player, pulse_system;
    uint16_t pulse_player_second, pulse_system_second;
    unsigned mouse_sensitivity;
    unsigned gameplay_sensitivity;
    bool gameplay_y_inverted;
    bool positional_mouse;
    bool rate_mouse,rate_window_valid;
    int32_t rate_dx,rate_dy;
    uint64_t rate_window_tick,rate_motion_tick;
    bool split_axes,split_valid;
    unsigned split_window_ms,split_full_speed;
    uint64_t split_tick;
    int64_t split_sum;
    int32_t split_bins[128];
    int32_t mouse_x, mouse_y;
    unsigned menu_divisor, gameplay_divisor;
    int64_t menu_x_remainder, menu_y_remainder;
    int64_t gameplay_x_remainder, gameplay_y_remainder;
    bool absolute_pointer;
    bool absolute_recenter;
    bool absolute_valid, legacy_valid, warp_valid, legacy_warp_valid;
    bool edge_warp_valid;
    int32_t absolute_x,absolute_y,absolute_width,absolute_height,absolute_flags;
    int32_t absolute_origin_x,absolute_origin_y;
    int32_t legacy_x,legacy_y,legacy_dx,legacy_dy,warp_x,warp_y;
    int32_t legacy_warp_x,legacy_warp_y;
    uint64_t raw_motion_tick,raw_packets,absolute_packets,relative_packets,raw_failures;
    uint64_t legacy_packets,fallback_samples;
} Win32Input;

/* One monotonic clock for raw timestamps and input sampling. */
uint64_t win32_input_clock_ms(Win32Input *input);
BOOL win32_input_register_mouse(HWND window);
void win32_input_set_focus(Win32Input *input, bool focused);
bool win32_input_set_sensitivity(Win32Input *input, unsigned sensitivity);
/* The original gameplay reads absolute cabinet axes. Menus use pulses. */
void win32_input_set_positional_mouse(Win32Input *input, bool enabled);
enum { WAR_GAMEPLAY_MOUSE_SENSITIVITY_DEFAULT = 1 };
bool win32_input_set_gameplay_sensitivity(Win32Input *input, unsigned sensitivity);
/* Fixed rational gains retain sub-count motion; zero fields retain legacy 1. */
enum { WAR_MOUSE_DIVISOR_MAX = 1024 };
bool win32_input_set_divisors(Win32Input *input, unsigned menu, unsigned gameplay);
void win32_input_set_character_selection(Win32Input *input,bool enabled);
void win32_input_key(Win32Input *input, WPARAM key, bool down);
void win32_input_mouse(Win32Input *input, const RAWMOUSE *mouse);
void win32_input_read_mouse(Win32Input *input, HRAWINPUT handle);
CabinetInput win32_input_sample(Win32Input *input);
/* Relative PC motion drives a transient original cabinet turn-rate input.
 * Tick injection keeps bucket/idle/reversal behavior deterministic in tests. */
void win32_input_set_rate_mouse(Win32Input *input,bool enabled);
/* Optional host experiment: bounded speed-window X and accumulated Y.
 * No camera memory is changed. Settings are session-only. */
void win32_input_set_split_axes(Win32Input *input,bool enabled);
bool win32_input_set_split_tuning(Win32Input *input,unsigned window_ms,unsigned full_speed);
void win32_input_reset_split(Win32Input *input);
void win32_input_set_invert_y(Win32Input *input,bool inverted);
CabinetInput win32_input_sample_at(Win32Input *input,uint64_t tick_ms);
/* Remote/KVM absolute motion and legacy window motion share one delta path.
 * Recent raw motion takes precedence so the same movement is never doubled. */
void win32_input_legacy_move(Win32Input *input,int32_t x,int32_t y);
void win32_input_note_warp(Win32Input *input,int32_t screen_x,int32_t screen_y,
                          int32_t client_x,int32_t client_y);
/* A bounded horizontal edge warp keeps both the remote-client and center
 * baselines until the next real packet identifies the nearer position. */
void win32_input_note_edge_warp(Win32Input *input,int32_t screen_x,int32_t screen_y,
                               int32_t client_x,int32_t client_y);

#endif
