#ifndef WAR_LIVE_VIEW_H
#define WAR_LIVE_VIEW_H
#define WAR_PC_VERSION "0.0.322"
#include "win32_input.h"
#include "voodoo_scanout.h"
#include "host_options.h"
#include "vendor/carnevil-voodoo/vegas_voodoo.h"
#include "win32_audio.h"
#include "win32_dpi_scope.h"
#include "gpu_presenter.h"
#include <stddef.h>

typedef struct {
    CabinetInput player1;
    uint16_t system;
} WarLiveSample;

/* Caller owns this object until war_live_close returns. GDI owns the bounded
   DIB allocation, released with DeleteObject. No guest RAM pointer is retained. */
typedef struct {
    HWND window;
    HBITMAP bitmap;
    uint8_t *bitmap_bits;
    HINSTANCE instance;
    unsigned width,height;
    size_t bitmap_stride;
    Win32Input input;
    WarHostOptions options;
    WarAudio audio;
    HMENU menu;
    char settings_path[900];
    bool in_menu;
    bool resume_after_menu,resume_after_resize;
    unsigned operator_polls;
    bool renderer_request_pending,renderer_hardware_active;
    WarRendererTarget renderer_requested,renderer_active;
    bool closed,registered;
    bool visible,captured,capture_requested,gameplay_allowed,initial_capture_pending;
    bool clip_owned;
    bool hide_boot_diagnostics,original_game_frames_seen;
    RECT clip_previous,clip_bounds;
    bool fullscreen_applied,placement_valid,cursor_hidden;
    WINDOWPLACEMENT windowed_placement;
    POINT saved_cursor;
    uint64_t display_frames,display_first_tick,display_last_tick,display_frequency,display_last_frames;
    uint64_t guest_instructions,display_last_guest_instructions;
    bool guest_progress_valid;
    uint64_t pace_start_tick;
    uint64_t pump_period_ticks,pump_next_tick;
    uint64_t capture_failures;
    uint64_t capture_repairs;
    unsigned capture_last_failure;
    uint64_t pointer_refresh_ms,pointer_checks,pointer_cached_checks;
    uint64_t cursor_outside,cursor_repairs,cursor_unconfirmed;
    bool pointer_refresh_valid;
    bool edge_recenter_valid;
    uint64_t edge_recenter_ms,edge_recenter_attempts;
    unsigned live_window_reports;
    WarDpiScope dpi;
    WarPresenter *presenter;
    bool presenter_requested,presenter_frame;
    unsigned host_pause_mask,host_pause_events;
    uint64_t host_pause_start,host_paused_ticks,display_last_raw_tick;
    bool host_pause_clock_valid;
    uint64_t paint_calls,paint_ticks,paint_max_ticks;
    bool paint_timing_valid;
} WarLiveView;

bool war_live_open(WarLiveView *view, bool visible);
bool war_live_configure(WarLiveView *view,const char *settings_path);
bool war_live_save_settings(WarLiveView *view);
enum { WAR_OPT_ASPECT43=4100,WAR_OPT_ASPECT169,WAR_OPT_WIDTH640=4110,
       WAR_OPT_WIDTH960,WAR_OPT_WIDTH1280,WAR_OPT_WIDTH1920,WAR_OPT_WIDTH2560,WAR_OPT_WIDTH3840,
       WAR_OPT_UPSCALE_NEAREST=4260,WAR_OPT_UPSCALE_SMOOTH,
       WAR_OPT_VOLUME0=4120,WAR_OPT_VOLUME25,WAR_OPT_VOLUME50,
       WAR_OPT_VOLUME75,WAR_OPT_VOLUME100,WAR_OPT_MUTE=4130,WAR_OPT_SAVE=4140,WAR_OPT_EXIT=4141 };
enum { WAR_OPT_WINDOWED=4150,WAR_OPT_FULLSCREEN,
       WAR_OPT_MOUSE_VERYLOW=4160,WAR_OPT_MOUSE_LOW,WAR_OPT_MOUSE_NORMAL,WAR_OPT_MOUSE_HIGH,
       WAR_OPT_MENU_VERYLOW=4170,WAR_OPT_MENU_LOW,WAR_OPT_MENU_NORMAL,WAR_OPT_MENU_HIGH,
       WAR_OPT_INVERT_Y=4180 };
enum { WAR_OPT_BOOT_DIAGNOSTICS=4190, WAR_OPT_OPERATOR_TEST=4191 };
enum { WAR_OPT_ABSOLUTE_RECENTER=4181 };
enum { WAR_OPT_LAN_SERVER_NO=4240,WAR_OPT_LAN_SERVER_YES,
       WAR_OPT_LAN_GROUP_A=4250,WAR_OPT_LAN_GROUP_B,WAR_OPT_LAN_GROUP_C,WAR_OPT_LAN_GROUP_D };
enum { WAR_OPT_RENDERER_SOFTWARE=4230,WAR_OPT_RENDERER_GPU,WAR_OPT_RENDERER_DX12 };
bool war_live_take_renderer_backend(WarLiveView *view,WarRendererTarget *target);
void war_live_renderer_backend_status(WarLiveView *view,WarRendererTarget active);
bool war_live_take_renderer_request(WarLiveView *view,bool *hardware);
void war_live_renderer_status(WarLiveView *view,bool hardware_active);
enum { WAR_OPT_SPLIT_MOUSE=4200,WAR_OPT_PDF_MOUSE=4201,WAR_OPT_RATE_MOUSE=4202,WAR_OPT_SPLIT_WINDOW20=4210,
       WAR_OPT_SPLIT_WINDOW55,WAR_OPT_SPLIT_WINDOW75,
       WAR_OPT_SPLIT_SPEED375=4220,WAR_OPT_SPLIT_SPEED2000,WAR_OPT_SPLIT_SPEED8000 };
bool war_live_input_options(WarLiveView *view,unsigned game_divisor,unsigned menu_divisor,bool inverted_y);
void war_live_gameplay(WarLiveView *view,bool allowed);
/* Presentation-only latch: original type-3 game commands have been observed.
   Never writes guest initialization state or changes captures. */
void war_live_note_game_frames(WarLiveView *view,bool seen);
/* Observation only; does not step, throttle or change the original clock. */
void war_live_note_guest_progress(WarLiveView *view,uint64_t instructions);
/* Throttle fast live execution to the existing 250 MHz model clock.
 * Headless diagnostics and guest instruction/device ordering are unchanged. */
bool war_live_pace(WarLiveView *view,uint64_t instructions);
/* Force message delivery at every original cabinet-input poll. */
void war_live_pump(WarLiveView *view);
/* Background hardware accesses may service messages at most every 4 ms. */
void war_live_pump_periodic(WarLiveView *view);
WarLiveSample war_live_sample(WarLiveView *view);
bool war_live_present(WarLiveView *view, const uint16_t *pixels, size_t available_words,
                      unsigned width, unsigned height, unsigned stride,const WarScanout *scanout);
void war_live_close(WarLiveView *view);
#endif
