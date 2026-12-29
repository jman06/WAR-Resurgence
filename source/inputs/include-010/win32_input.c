#include "win32_input.h"
#include "input_clock.h"
#include "look_profile.h"
#include <stddef.h>
#include <string.h>


#include <stdio.h>
enum { WAR_INPUT_TAIL_CAPACITY756=4096 };
typedef struct {
    uint64_t tick;
    int32_t raw_dx,raw_dy,legacy_dx,legacy_dy,chosen_dx,chosen_dy;
    uint16_t digital,system;
    uint8_t x,y,absolute,raw_edge,look_keys,raw_y_edge;
} WarInputTail756;
static WarInputTail756 input_tail756[WAR_INPUT_TAIL_CAPACITY756];
static unsigned input_tail_next756,input_tail_count756;
static void input_tail_record756(const Win32Input *input,uint64_t tick,CabinetInput sample,
                                int32_t raw_dx,int32_t raw_dy,int32_t legacy_dx,int32_t legacy_dy)
{
    if(!input->focused || !input->positional_mouse)return;
    WarInputTail756 *row=&input_tail756[input_tail_next756];
    *row=(WarInputTail756){.tick=tick,.raw_dx=raw_dx,.raw_dy=raw_dy,
        .legacy_dx=legacy_dx,.legacy_dy=legacy_dy,
        .chosen_dx=input->pending.mouse_dx,.chosen_dy=input->pending.mouse_dy,
        .digital=sample.digital,.system=sample.system,.x=sample.x,.y=sample.y,
        .absolute=input->absolute_pointer,
        .look_keys=(input->menu_left?1u:0u)|(input->menu_right?2u:0u)|
            (input->menu_up?4u:0u)|(input->menu_down?8u:0u),
        .raw_y_edge=input->absolute_valid && input->absolute_height>0 &&
            (input->absolute_y<=input->absolute_origin_y+1 ||
             input->absolute_y>=input->absolute_origin_y+input->absolute_height-2),
        .raw_edge=input->absolute_valid && input->absolute_width>0 &&
            (input->absolute_x<=1 || input->absolute_x>=input->absolute_width-2)};
    input_tail_next756=(input_tail_next756+1u)%WAR_INPUT_TAIL_CAPACITY756;
    if(input_tail_count756<WAR_INPUT_TAIL_CAPACITY756)++input_tail_count756;
}
void war_input_tail756_report(FILE *output)
{
    if(!output)return;
    fprintf(output,"INPUT tail756 count=%u capacity=%u gameplay-only=1 coordinates-omitted=1\n",
        input_tail_count756,WAR_INPUT_TAIL_CAPACITY756);
    const unsigned first=(input_tail_next756+WAR_INPUT_TAIL_CAPACITY756-input_tail_count756)%WAR_INPUT_TAIL_CAPACITY756;
    for(unsigned n=0;n<input_tail_count756;++n) {
        const WarInputTail756 *row=&input_tail756[(first+n)%WAR_INPUT_TAIL_CAPACITY756];
        fprintf(output,"INPUT tail756 tick-ms=%llu raw-dx=%ld raw-dy=%ld legacy-dx=%ld legacy-dy=%ld "
            "chosen-dx=%ld chosen-dy=%ld adc-x=%u adc-y=%u in1=%04x system=%04x absolute=%u raw-edge=%u look-keys=%u raw-y-edge=%u\n",
            (unsigned long long)row->tick,(long)row->raw_dx,(long)row->raw_dy,
            (long)row->legacy_dx,(long)row->legacy_dy,(long)row->chosen_dx,(long)row->chosen_dy,
            row->x,row->y,row->digital,row->system,row->absolute,row->raw_edge,row->look_keys,row->raw_y_edge);
    }
}

static void input_clock_failed(Win32Input *input)
{
    if (input->clock_failures < UINT64_MAX) ++input->clock_failures;
    /* Preserve held digital controls; unreliable timing must not retain a turn. */
    win32_input_reset_split(input);
    input->rate_window_valid=false;input->rate_dx=input->rate_dy=0;
    input->legacy_dx=input->legacy_dy=0;
    input->absolute_valid=input->legacy_valid=input->warp_valid=input->legacy_warp_valid=input->edge_warp_valid=false;
    input->warp_echo_valid=input->legacy_warp_echo_valid=false;
    input->raw_motion_tick=0;
}

uint64_t win32_input_clock_ms(Win32Input *input)
{
    if (!input) return 0;
    if (!input->clock_initialized) {
        LARGE_INTEGER frequency;
        input->clock_initialized=true;
        if (QueryPerformanceFrequency(&frequency) && frequency.QuadPart>0 &&
            (uint64_t)frequency.QuadPart<=UINT64_MAX/1000u)
            input->clock_frequency=(uint64_t)frequency.QuadPart;
        /* Select the fallback only at initialization: never mix clock epochs. */
    }
    uint64_t now;
    if (input->clock_frequency) {
        LARGE_INTEGER ticks;
        if (!QueryPerformanceCounter(&ticks) || ticks.QuadPart<0 ||
            !war_input_clock_ms((uint64_t)ticks.QuadPart,input->clock_frequency,&now)) {
            input_clock_failed(input);return input->clock_last_ms;
        }
    } else now=GetTickCount64();
    if (now<input->clock_last_ms) {
        input_clock_failed(input);return input->clock_last_ms;
    }
    input->clock_last_ms=now;
    return now;
}

static void clear_split_history(Win32Input *input)
{
    input->split_valid=false;input->split_sum=0;
    memset(input->split_bins,0,sizeof input->split_bins);
}

void win32_input_reset_split(Win32Input *input)
{
    if (!input) return;
    clear_split_history(input);input->mouse_x=input->mouse_y=0;
    input->pending.mouse_dx=input->pending.mouse_dy=0;
    input->gameplay_x_remainder=input->gameplay_y_remainder=0;
}

void win32_input_set_split_axes(Win32Input *input,bool enabled)
{
    if (!input || input->split_axes==enabled) return;
    input->split_axes=enabled;clear_split_history(input);
    input->pending.mouse_dx=input->pending.mouse_dy=0;
    input->mouse_x=input->mouse_y=0;
    input->gameplay_x_remainder=input->gameplay_y_remainder=0;
    input->rate_window_valid=false;input->rate_dx=input->rate_dy=0;
}

bool win32_input_set_split_tuning(Win32Input *input,unsigned window_ms,unsigned full_speed)
{
    if (!input || window_ms<1 || window_ms>100 || full_speed<1 || full_speed>16000) return false;
    if (input->split_window_ms!=window_ms || input->split_full_speed!=full_speed) {
        clear_split_history(input);input->mouse_x=0;
    }
    input->split_window_ms=window_ms;input->split_full_speed=full_speed;
    return true;
}

BOOL win32_input_register_mouse(HWND window)
{
    /* Usage page 1, usage 2 is the generic desktop mouse. */
    const RAWINPUTDEVICE mouse = {1, 2, 0, window};
    return RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
}

void win32_input_set_focus(Win32Input *input, bool focused)
{
    if (!input) return;
    input->focused = focused;
    if (!focused) {
        input->pending = (WarInput){0};
        input->menu_left=input->menu_right=input->menu_up=input->menu_down=0;
        input->pulse_menu=input->pulse_menu_second=0;
        input->discard_capture_motion=input->discard_legacy_capture_motion=false;input->suppressed_buttons=0;
        input->pulse_player = input->pulse_system = 0;
        input->pulse_player_second = input->pulse_system_second = 0;
        input->mouse_x = input->mouse_y = 0;
        input->menu_x_remainder = input->menu_y_remainder = 0;
        input->gameplay_x_remainder = input->gameplay_y_remainder = 0;
        input->absolute_valid=input->legacy_valid=input->warp_valid=input->legacy_warp_valid=input->edge_warp_valid=false;
    input->warp_echo_valid=input->legacy_warp_echo_valid=false;
        input->absolute_pointer=false;
        input->legacy_dx=input->legacy_dy=0; input->raw_motion_tick=0;
        input->rate_window_valid=false;input->rate_dx=input->rate_dy=0;
        clear_split_history(input);
    }
}

bool win32_input_set_sensitivity(Win32Input *input, unsigned sensitivity)
{
    if (!input || !sensitivity || sensitivity > WAR_MOUSE_SENSITIVITY_MAX) return false;
    input->mouse_sensitivity = sensitivity;
    input->menu_x_remainder = input->menu_y_remainder = 0;
    return true;
}

void win32_input_set_positional_mouse(Win32Input *input, bool enabled)
{
    if (!input || input->positional_mouse == enabled) return;
    input->positional_mouse = enabled;
    input->menu_left=input->menu_right=input->menu_up=input->menu_down=0;
    input->pulse_menu=input->pulse_menu_second=0;
    if(enabled)input->character_selection=false;
    /* A selection arrow must not become a held gameplay look input. */
    input->menu_left=input->menu_right=input->menu_up=input->menu_down=0;
    input->pulse_menu=input->pulse_menu_second=0;
    input->mouse_x = input->mouse_y = 0;
    input->pending.mouse_dx = input->pending.mouse_dy = 0;
    input->menu_x_remainder = input->menu_y_remainder = 0;
    input->gameplay_x_remainder = input->gameplay_y_remainder = 0;
    input->absolute_valid=input->legacy_valid=input->warp_valid=input->legacy_warp_valid=input->edge_warp_valid=false;
    input->warp_echo_valid=input->legacy_warp_echo_valid=false;
    input->legacy_dx=input->legacy_dy=0; input->raw_motion_tick=0;
    input->rate_window_valid=false;input->rate_dx=input->rate_dy=0;
    clear_split_history(input);
}

void win32_input_set_rate_mouse(Win32Input *input,bool enabled)
{
    if (!input || input->rate_mouse==enabled) return;
    input->rate_mouse=enabled;input->rate_window_valid=false;
    input->rate_dx=input->rate_dy=0;input->mouse_x=input->mouse_y=0;
    input->pending.mouse_dx=input->pending.mouse_dy=0;
    input->gameplay_x_remainder=input->gameplay_y_remainder=0;
    clear_split_history(input);
}

bool win32_input_set_gameplay_sensitivity(Win32Input *input, unsigned sensitivity)
{
    if (!input || !sensitivity || sensitivity > WAR_MOUSE_SENSITIVITY_MAX) return false;
    input->gameplay_sensitivity = sensitivity;
    clear_split_history(input);
    input->gameplay_x_remainder = input->gameplay_y_remainder = 0;
    return true;
}

bool win32_input_set_divisors(Win32Input *input, unsigned menu, unsigned gameplay)
{
    if (!input || !menu || menu > WAR_MOUSE_DIVISOR_MAX ||
        !gameplay || gameplay > WAR_MOUSE_DIVISOR_MAX) return false;
    if (input->menu_divisor==menu && input->gameplay_divisor==gameplay) return true;
    if (input->split_axes && input->gameplay_divisor!=gameplay) {
        clear_split_history(input);input->mouse_x=0;
    }
    input->menu_divisor = menu;
    input->gameplay_divisor = gameplay;
    input->menu_x_remainder = input->menu_y_remainder = 0;
    input->gameplay_x_remainder = input->gameplay_y_remainder = 0;
    return true;
}

/* Rebase retained host state, preserving the actual emitted ADC value.
 * Inversion still occurs once, after filtering, in war_look_encode_pitch.
 * No guest angle, yaw, binding, clock or program memory is written. */
void win32_input_set_invert_y(Win32Input *input,bool inverted)
{
    if(!input || input->gameplay_y_inverted==inverted)return;
    if(input->positional_mouse) {
        const int minimum=input->rate_mouse?-118:-128;
        const int maximum=input->rate_mouse?117:127;
        int64_t final=war_look_pitch_final(input->mouse_y,input->gameplay_y_inverted);
        if(final<minimum)final=minimum;
        if(final>maximum)final=maximum;
        input->mouse_y=(int32_t)(inverted?-final:final);
        input->gameplay_y_remainder=input->gameplay_y_remainder==INT64_MIN?0:-input->gameplay_y_remainder;
    }
    input->gameplay_y_inverted=inverted;
}

static int64_t scaled_delta(int32_t delta, unsigned sensitivity, unsigned divisor,
                            bool reverse, int64_t *remainder)
{
    /* All settings are allow-listed. Widen before negation/multiplication. */
    const int64_t scaled = (int64_t)delta * sensitivity;
    const int64_t sum = *remainder + (reverse ? -scaled : scaled);
    const int64_t whole = sum / divisor;
    *remainder = sum % divisor;
    return whole;
}

static int32_t move_axis_between(int32_t position, int32_t delta, unsigned sensitivity,
                         unsigned divisor, bool reverse, int64_t *remainder,int minimum,int maximum)
{
    const int64_t value = (int64_t)position + scaled_delta(delta,sensitivity,divisor,reverse,remainder);
    /* Discard outward motion at the limit; keep tiny inward motion so slow
       reversal can accumulate into a full ADC count instead of sticking. */
    if (value < minimum || value > maximum || (value == minimum && *remainder < 0) ||
        (value == maximum && *remainder > 0)) *remainder = 0;
    return (int32_t)(value < minimum ? minimum : value > maximum ? maximum : value);
}

static int32_t move_axis(int32_t position,int32_t delta,unsigned sensitivity,
                         unsigned divisor,bool reverse,int64_t *remainder)
{return move_axis_between(position,delta,sensitivity,divisor,reverse,remainder,-128,127);}

static int32_t move_pitch(Win32Input *input,int32_t delta,unsigned gain,unsigned divisor)
{
    const int minimum=input->rate_mouse?-118:-128;
    const int maximum=input->rate_mouse?117:127;
    const int low=input->gameplay_y_inverted?-maximum:minimum;
    const int high=input->gameplay_y_inverted?-minimum:maximum;
    return move_axis_between(input->mouse_y,delta,gain,divisor,true,
        &input->gameplay_y_remainder,low,high);
}

void win32_input_set_character_selection(Win32Input *input,bool enabled)
{
    if(!input || input->character_selection==enabled)return;
    input->character_selection=enabled;
    input->menu_left=input->menu_right=input->menu_up=input->menu_down=0;
    input->pulse_menu=input->pulse_menu_second=0;
    input->menu_x_remainder=input->menu_y_remainder=0;
    input->rate_window_valid=false;input->rate_dx=input->rate_dy=0;
}

void win32_input_key(Win32Input *input, WPARAM key, bool down)
{
    if (!input || !input->focused) {
        return;
    }
    int *held = NULL;
    uint16_t player = 0, system = 0, menu = 0;
    switch(key) {
    case VK_LEFT: held=&input->menu_left;menu=1;break;
    case VK_RIGHT: held=&input->menu_right;menu=2;break;
    case VK_UP: held=&input->menu_up;menu=4;break;
    case VK_DOWN: held=&input->menu_down;menu=8;break;
    default:break;
    }
    if(menu) {
        if(input->positional_mouse) {
            /* Full original horizontal stick input for a diagnostic/fallback.
               Vertical arrows independently test the original pitch range. */
            *held=(int)down;
            return;
        }
        if(down && !*held)input->pulse_menu|=menu;
        *held=down;return;
    }
    switch (key) {
    case 'W': held = &input->pending.forward; player = 0x100; break;
    case 'S': held = &input->pending.back; player = 0x200; break;
    case 'A': held = &input->pending.left; player = 0x400; break;
    case 'D': held = &input->pending.right; player = 0x800; break;
    case VK_SPACE: held = &input->pending.jump; player = 0x40; break;
    case VK_CONTROL: held = &input->pending.view; player = 0x80; break;
    case '1': held = &input->pending.coin; system = 1; break;
    case '2': held = &input->pending.start; system = 4; break;
    case VK_F2: held = &input->pending.service; system = 0x10; break;
    default: return;
    }
    if (down && !*held) {
        input->pulse_player |= player;
        input->pulse_system |= system;
        if(key==VK_CONTROL && input->character_selection && !input->positional_mouse)
            input->pulse_menu|=2u;
    }
    *held = down;
}

static int32_t add_delta(int32_t total, LONG delta)
{
    const int64_t sum = (int64_t)total + delta;
    return (int32_t)(sum < INT32_MIN ? INT32_MIN : sum > INT32_MAX ? INT32_MAX : sum);
}

static int64_t distance_sum(int32_t ax,int32_t ay,int32_t bx,int32_t by);

void win32_input_legacy_move(Win32Input *input,int32_t x,int32_t y)
{
    if (!input || !input->focused || x<-32768 || x>32767 || y<-32768 || y>32767) return;
    ++input->legacy_packets;
    /* Keep the last real remote position when the server's recenter message
       arrives. Some clients ignore the server warp and repeat that position. */
    if ((input->legacy_warp_valid || input->legacy_warp_echo_valid) &&
        x==input->legacy_warp_x && y==input->legacy_warp_y) return;
    if (input->discard_legacy_capture_motion) {
        input->discard_legacy_capture_motion=false;input->legacy_valid=false;
    }
    if (input->legacy_valid) {
        int32_t px=input->legacy_x,py=input->legacy_y;
        if (input->legacy_warp_valid &&
            ((input->absolute_pointer && input->absolute_recenter &&
              distance_sum(x,y,input->legacy_warp_x,input->legacy_warp_y)<distance_sum(x,y,px,py)) ||
             (input->edge_warp_valid &&
              distance_sum(x,y,input->legacy_warp_x,input->legacy_warp_y)<distance_sum(x,y,px,py)) ||
             (!input->absolute_pointer &&
              distance_sum(x,y,input->legacy_warp_x,input->legacy_warp_y)<distance_sum(x,y,px,py)))) {
            px=input->legacy_warp_x;py=input->legacy_warp_y;
        }
        input->legacy_dx=add_delta(input->legacy_dx,(LONG)((int64_t)x-px));
        input->legacy_dy=add_delta(input->legacy_dy,(LONG)((int64_t)y-py));
    }
    input->legacy_x=x; input->legacy_y=y; input->legacy_valid=true;
    input->legacy_warp_valid=false;
}

void win32_input_note_warp(Win32Input *input,int32_t sx,int32_t sy,int32_t cx,int32_t cy)
{
    if (!input || !input->focused) return;
    input->edge_warp_valid=false;
    input->warp_x=sx; input->warp_y=sy; input->warp_valid=true;
    input->legacy_warp_x=cx; input->legacy_warp_y=cy; input->legacy_warp_valid=true;
    input->warp_echo_valid=input->legacy_warp_echo_valid=true;
    if (!input->legacy_valid) {
        input->legacy_x=cx;input->legacy_y=cy;input->legacy_valid=true;
    }
}

void win32_input_note_edge_warp(Win32Input *input,int32_t sx,int32_t sy,int32_t cx,int32_t cy)
{
    if (!input || !input->focused) return;
    win32_input_note_warp(input,sx,sy,cx,cy);
    input->edge_warp_valid=true;
}

static int64_t distance_sum(int32_t ax,int32_t ay,int32_t bx,int32_t by)
{
    const int64_t dx=(int64_t)ax-bx,dy=(int64_t)ay-by;
    return (dx<0?-dx:dx)+(dy<0?-dy:dy);
}

static void absolute_motion(Win32Input *input,const RAWMOUSE *mouse)
{
    if (mouse->lLastX<0 || mouse->lLastX>65535 || mouse->lLastY<0 || mouse->lLastY>65535) return;
    const bool virtual_desktop=(mouse->usFlags&MOUSE_VIRTUAL_DESKTOP)!=0;
    const int width=GetSystemMetrics(virtual_desktop?SM_CXVIRTUALSCREEN:SM_CXSCREEN);
    const int height=GetSystemMetrics(virtual_desktop?SM_CYVIRTUALSCREEN:SM_CYSCREEN);
    const int ox=virtual_desktop?GetSystemMetrics(SM_XVIRTUALSCREEN):0;
    const int oy=virtual_desktop?GetSystemMetrics(SM_YVIRTUALSCREEN):0;
    if (width<=0 || height<=0 || width>32768 || height>32768 ||
        ox<-32768 || ox>32768 || oy<-32768 || oy>32768) return;
    const int32_t x=(int32_t)((int64_t)mouse->lLastX*width/65535+ox);
    const int32_t y=(int32_t)((int64_t)mouse->lLastY*height/65535+oy);
    /* Absolute remote devices may ignore a server warp. Default transport
       keeps the last client position. Explicit recenter mode rebases to the
       known center, for clients that actually honor server cursor warps. */
    input->absolute_pointer=true;
    /* SetCursorPos can inject an absolute center packet on the server even
       when the remote client ignores that warp. Keep the last real client
       position as the second baseline; otherwise its next stationary packet
       looks like a large movement from center and can sustain a spin. */
    if ((input->warp_valid || input->warp_echo_valid) &&
        distance_sum(x,y,input->warp_x,input->warp_y)<=2 &&
        llabs((int64_t)x-input->warp_x)<=1 && llabs((int64_t)y-input->warp_y)<=1) {
        /* Delayed copies remain echoes after real movement consumes the
           pending warp. Keep that identity separate from choosing a
           center baseline: ordinary subsequent motion uses its last
           real position, including reversals through the center.
           A server-generated echo cannot replace the last client anchor.
           The next real packet chooses the nearer verified anchor. */
        /* A synthetic center echo is not evidence of real raw motion.
           Keep the previous timestamp so legacy fallback can resume. */
        return;
    }
    if (input->discard_capture_motion) {
        input->discard_capture_motion=false;input->absolute_valid=false;
    }
    /* A queued packet at the old edge is not evidence that the client ignored
       the warp. Preserve both anchors until actual movement chooses one. */
    const bool waiting_edge=input->edge_warp_valid && input->warp_valid &&
        input->absolute_valid && input->absolute_width==width && input->absolute_height==height &&
        input->absolute_flags==(int32_t)virtual_desktop &&
        input->absolute_origin_x==ox && input->absolute_origin_y==oy &&
        x==input->absolute_x && y==input->absolute_y;
    int32_t real_dx=0,real_dy=0;
    if (input->absolute_valid && input->absolute_width==width && input->absolute_height==height &&
        input->absolute_flags==(int32_t)virtual_desktop &&
        input->absolute_origin_x==ox && input->absolute_origin_y==oy) {
        /* A center echo alone does not prove that the remote client honored
           the warp. At a horizontal edge keep the original client anchor and
           use the nearer anchor for the next real packet. Ignored warps at
           a stationary edge produce zero delta; honored warps continue from
           center without a reverse spike. Ordinary capture warps are unchanged. */
        const bool edge_center=input->edge_warp_valid && input->warp_valid &&
            distance_sum(x,y,input->warp_x,input->warp_y)<
            distance_sum(x,y,input->absolute_x,input->absolute_y);
        const bool recenter_near=input->absolute_recenter &&
            distance_sum(x,y,input->warp_x,input->warp_y)<
            distance_sum(x,y,input->absolute_x,input->absolute_y);
        const bool from_center=input->warp_valid && (recenter_near || edge_center);
        const int32_t px=from_center?input->warp_x:input->absolute_x;
        const int32_t py=from_center?input->warp_y:input->absolute_y;
        real_dx=(int32_t)((int64_t)x-px);real_dy=(int32_t)((int64_t)y-py);
        input->pending.mouse_dx=add_delta(input->pending.mouse_dx,real_dx);
        input->pending.mouse_dy=add_delta(input->pending.mouse_dy,real_dy);
    }
    input->absolute_x=x;input->absolute_y=y;input->absolute_width=width;input->absolute_height=height;
    input->absolute_origin_x=ox;input->absolute_origin_y=oy;
    input->absolute_flags=(int32_t)virtual_desktop;input->absolute_valid=true;
    input->warp_valid=input->edge_warp_valid=waiting_edge;
    /* Button-only/stationary absolute packets cannot suppress legacy motion. */
    if(real_dx || real_dy)input->raw_motion_tick=win32_input_clock_ms(input);
}

void win32_input_mouse(Win32Input *input, const RAWMOUSE *mouse)
{
    if (!input || !mouse || !input->focused) {
        return;
    }
    if (mouse->usFlags & MOUSE_MOVE_ABSOLUTE) {
        absolute_motion(input,mouse);
    } else if (mouse->lLastX || mouse->lLastY) {
        if (input->discard_capture_motion) input->discard_capture_motion=false;
        else {
            input->pending.mouse_dx=add_delta(input->pending.mouse_dx,mouse->lLastX);
            input->pending.mouse_dy=add_delta(input->pending.mouse_dy,mouse->lLastY);
            input->raw_motion_tick=win32_input_clock_ms(input);
        }
    }

    USHORT buttons=mouse->usButtonFlags;
    /* Raw and legacy copies of the acquiring click stay suppressed until up. */
    if (input->suppressed_buttons&0x10u) {
        if (buttons&RI_MOUSE_LEFT_BUTTON_UP) input->suppressed_buttons&=~0x10u;
        buttons&=(USHORT)~(RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_LEFT_BUTTON_UP);
    }
    if ((buttons & RI_MOUSE_LEFT_BUTTON_DOWN) && !input->pending.fire) input->pulse_player |= 0x10;
    if ((buttons & RI_MOUSE_RIGHT_BUTTON_DOWN) && !input->pending.discard) input->pulse_player |= 0x20;
    if (buttons & RI_MOUSE_LEFT_BUTTON_DOWN)  input->pending.fire = true;
    if (buttons & RI_MOUSE_LEFT_BUTTON_UP)    input->pending.fire = false;
    if (buttons & RI_MOUSE_RIGHT_BUTTON_DOWN) input->pending.discard = true;
    if (buttons & RI_MOUSE_RIGHT_BUTTON_UP)   input->pending.discard = false;
}

void win32_input_read_mouse(Win32Input *input, HRAWINPUT handle)
{
    if (!input || !input->focused) return;
    RAWINPUT packet;
    UINT size = sizeof(packet);
    const UINT copied = GetRawInputData(handle, RID_INPUT, &packet, &size,
                                        sizeof(packet.header));
    if (copied != (UINT)-1 && copied >= offsetof(RAWINPUT, data) + sizeof(RAWMOUSE)
        && packet.header.dwType == RIM_TYPEMOUSE) {
        ++input->raw_packets;
        if (packet.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE) ++input->absolute_packets;
        else ++input->relative_packets;
        win32_input_mouse(input, &packet.data.mouse);
    } else ++input->raw_failures;
}

static void mouse_rate(Win32Input *input,uint64_t tick,unsigned gain,unsigned divisor)
{
    /* Accumulate a 16ms motion bucket, not an absolute joystick deflection.
       A released mouse returns both cabinet axes to neutral within 32ms.
       An opposite movement cancels the old direction immediately. */
    const int32_t dx=input->pending.mouse_dx,dy=input->pending.mouse_dy;
    const bool reverse_x=(dx<0 && input->mouse_x>0)||(dx>0 && input->mouse_x<0);
    const bool reverse_y=(dy>0 && input->mouse_y>0)||(dy<0 && input->mouse_y<0);
    if (!input->rate_window_valid || tick<input->rate_window_tick) {
        input->rate_window_valid=true;input->rate_window_tick=tick;
        input->rate_dx=input->rate_dy=0;input->mouse_x=input->mouse_y=0;
        input->gameplay_x_remainder=input->gameplay_y_remainder=0;
    }
    if (dx || dy) input->rate_motion_tick=tick;
    if (reverse_x) { input->mouse_x=0;input->rate_dx=0;input->gameplay_x_remainder=0; }
    if (reverse_y) { input->mouse_y=0;input->rate_dy=0;input->gameplay_y_remainder=0; }
    input->rate_dx=add_delta(input->rate_dx,dx);
    input->rate_dy=add_delta(input->rate_dy,dy);
    /* Initial motion and reversals need no extra bucket delay. Subsequent
       same-direction motion still uses the bounded original 16 ms bucket. */
    if (tick-input->rate_window_tick>=16 || reverse_x || reverse_y ||
        ((dx || dy) && !input->mouse_x && !input->mouse_y)) {
        if (input->rate_dx || input->rate_dy) {
            /* Rate gains are per 16ms bucket. Widened arithmetic bounds the
               8x rate conversion; saved sensitivity/divisor ranges stay valid. */
            input->mouse_x=move_axis(0,input->rate_dx,gain*8u,divisor,false,&input->gameplay_x_remainder);
            input->mouse_y=move_axis(0,input->rate_dy,gain*8u,divisor,
                true,&input->gameplay_y_remainder);
            /* Original 800A1054 averages changes below four ADC counts using
               unsigned integer division. A +1 count rounds to neutral while
               -1 can remain held indefinitely. Drive nonzero PC impulses at
               least four counts so both directions and return-to-center use
               the original filter's direct path. No guest state is modified. */
            if (input->mouse_x>0 && input->mouse_x<4) input->mouse_x=4;
            if (input->mouse_x<0 && input->mouse_x>-4) input->mouse_x=-4;
            if (input->mouse_y>0 && input->mouse_y<4) input->mouse_y=4;
            if (input->mouse_y<0 && input->mouse_y>-4) input->mouse_y=-4;
        }
        input->rate_dx=input->rate_dy=0;input->rate_window_tick=tick;
    }
    if (tick<input->rate_motion_tick || tick-input->rate_motion_tick>=32) {
        input->mouse_x=input->mouse_y=0;input->rate_dx=input->rate_dy=0;
        /* Preserve fractional motion through idle; focus/mode/clock resets
           still clear it. Slowly repeated pixels can reach one real impulse. */
    }
}

static void mouse_split(Win32Input *input,uint64_t tick,unsigned gain,unsigned divisor)
{
    const unsigned window=input->split_window_ms?input->split_window_ms:20;
    const unsigned full=input->split_full_speed?input->split_full_speed:2000;
    const int32_t dx=input->pending.mouse_dx,dy=input->pending.mouse_dy;
    /* A horizontal tuning change invalidates only X history. Preserve the
       existing logical pitch and fraction on the very next input poll. */
    if(input->split_valid && tick<input->split_tick) {
        input->mouse_y=0;input->gameplay_y_remainder=0;
    }
    if (!input->split_valid || tick<input->split_tick) {
        clear_split_history(input);input->split_valid=true;input->split_tick=tick;
        input->mouse_x=0;input->gameplay_x_remainder=0;
    }
    const uint64_t elapsed=tick-input->split_tick;
    if (elapsed>=window) {
        memset(input->split_bins,0,sizeof input->split_bins);input->split_sum=0;
    } else {
        /* At most 99 expired millisecond bins; fixed storage, no event queue.
           Reduce before adding to avoid overflow at UINT64_MAX timestamps. */
        for (unsigned step=1;step<=elapsed;++step) {
            const unsigned index=(unsigned)((input->split_tick+step)%128);
            const unsigned expired=(index+128-window)%128;
            input->split_sum-=input->split_bins[expired];input->split_bins[expired]=0;
        }
    }
    /* A deliberate reversal cancels the retained direction immediately.
       This differs from Key2Joy's sliding average to avoid a spin tail. */
    if ((dx<0 && input->split_sum>0)||(dx>0 && input->split_sum<0)) {
        memset(input->split_bins,0,sizeof input->split_bins);input->split_sum=0;
    }
    const unsigned index=(unsigned)(tick%128);
    const int32_t before=input->split_bins[index];
    input->split_bins[index]=add_delta(before,dx);
    input->split_sum+=(int64_t)input->split_bins[index]-before;
    input->split_tick=tick;
    const int64_t magnitude=input->split_sum<0?-input->split_sum:input->split_sum;
    /* Default divisor 16 gives the documented speed scale. Existing gameplay
       sensitivity still scales X and Y. All products are widened and bounded;
       clamp before multiplying by the 127-count ADC deflection. */
    const int64_t speed=magnitude*1000*gain*16;
    const int64_t denominator=(int64_t)window*full*divisor;
    int32_t axis=speed>=denominator?127:(int32_t)((speed*127+denominator/2)/denominator);
    if (speed && axis<4) axis=4; /* Original 800A1054 direct-path threshold. */
    input->mouse_x=input->split_sum<0?-axis:axis;
    /* Vertical aiming uses displacement, independently of the X speed
       window. Fourfold pitch gain makes small mouse movements reach
       the original calibrated pitch steps without a horizon reset.
       Input gain is allow-listed; multiplication and accumulation
       remain widened inside move_pitch. Invert Y still applies once. */
    input->mouse_y=move_pitch(input,dy,gain*4u,divisor);
    /* Logical Y position is encoded outside the original ten-count deadzone
       below. Reserve those ADC counts so saturation cannot retain excess. */
    const int minimum=input->gameplay_y_inverted?-117:-118;
    const int maximum=input->gameplay_y_inverted?118:117;
    if (input->mouse_y < minimum) {
        input->mouse_y=minimum;input->gameplay_y_remainder=0;
    } else if (input->mouse_y > maximum) {
        input->mouse_y=maximum;input->gameplay_y_remainder=0;
    }
}

/* Character selection consumes deliberate direction presses, not look velocity.
 * Shared rate fields are used only while positional/gameplay mouse is disabled. */
static void character_mouse_step753(Win32Input *input,uint64_t tick)
{
    if(!input->focused || !input->character_selection || input->positional_mouse)return;
    if(input->rate_window_valid && tick<input->rate_window_tick) {
        input->menu_x_remainder=input->menu_y_remainder=0;
        input->rate_window_tick=tick;input->rate_dx=0;return;
    }
    /* The existing pulse lasts two original input polls. Require two neutral
       polls afterward, even when a very slow guest exceeds the host cooldown. */
    if(input->rate_dx>0) {
        --input->rate_dx;input->menu_x_remainder=input->menu_y_remainder=0;return;
    }
    if((input->rate_window_valid && tick-input->rate_window_tick<250u) ||
       input->menu_left || input->menu_right || input->menu_up || input->menu_down || input->pending.view ||
       input->pulse_menu || input->pulse_menu_second) {
        input->menu_x_remainder=input->menu_y_remainder=0;return;
    }
    const unsigned divisor=input->menu_divisor?input->menu_divisor:4u;
    if(divisor>WAR_MOUSE_DIVISOR_MAX) {
        input->menu_x_remainder=input->menu_y_remainder=0;return;
    }
    const int64_t threshold=(int64_t)divisor*8u;
    int64_t x=input->menu_x_remainder,y=input->menu_y_remainder;
    if(x>threshold || x<-threshold)x=0;
    if(y>threshold || y<-threshold)y=0;
    const int32_t dx=input->pending.mouse_dx,dy=input->pending.mouse_dy;
    if((dx<0 && x>0)||(dx>0 && x<0))x=0;
    if((dy<0 && y>0)||(dy>0 && y<0))y=0;
    x+=dx;y+=dy;
    uint16_t direction=0;
    /* Y chooses the primary character. X chooses original unlocked variants.
       Favor the primary row and require a larger horizontal gesture. */
    if(y>=threshold || y<=-threshold)direction=y<0?1u:2u;
    else if(x>=threshold*2 || x<=-threshold*2)direction=x<0?4u:8u;
    if(direction) {
        input->pulse_menu|=direction;input->rate_window_valid=true;
        input->rate_window_tick=tick;input->rate_dx=3;
        /* Discard excess motion: a large gesture cannot queue more rows. */
        input->menu_x_remainder=input->menu_y_remainder=0;
    } else {
        input->menu_x_remainder=x;input->menu_y_remainder=y;
    }
}

CabinetInput win32_input_sample_at(Win32Input *input,uint64_t tick_ms)
{
    const int32_t tail_raw_dx=input->pending.mouse_dx,tail_raw_dy=input->pending.mouse_dy;
    const int32_t tail_legacy_dx=input->legacy_dx,tail_legacy_dy=input->legacy_dy;

    if (input->focused && input->absolute_pointer && input->absolute_recenter &&
        (input->legacy_dx || input->legacy_dy)) {
        /* RDP can deliver real WM_MOUSEMOVE while raw absolute packets are
           stationary/button-only. Select one vector, never add two copies.
           Local relative raw devices retain the original precedence. */
        input->pending.mouse_dx=input->legacy_dx;input->pending.mouse_dy=input->legacy_dy;
        ++input->fallback_samples;
    } else if (input->focused && (!input->raw_motion_tick || tick_ms<input->raw_motion_tick || tick_ms-input->raw_motion_tick>250)) {
        if (input->legacy_dx || input->legacy_dy) ++input->fallback_samples;
        input->pending.mouse_dx=add_delta(input->pending.mouse_dx,input->legacy_dx);
        input->pending.mouse_dy=add_delta(input->pending.mouse_dy,input->legacy_dy);
    }
    input->legacy_dx=input->legacy_dy=0;
    character_mouse_step753(input,tick_ms);
    const unsigned sensitivity = input->mouse_sensitivity ? input->mouse_sensitivity : WAR_MOUSE_SENSITIVITY_DEFAULT;
    CabinetInput sample = war_input_scaled(input->pending, sensitivity);
    if (input->positional_mouse && input->focused) {
        const unsigned gameplay = input->gameplay_sensitivity ? input->gameplay_sensitivity : WAR_GAMEPLAY_MOUSE_SENSITIVITY_DEFAULT;
        const unsigned divisor = input->gameplay_divisor ? input->gameplay_divisor : 1;
        if (input->rate_mouse && input->split_axes) mouse_split(input,tick_ms,gameplay,divisor);
        else if (input->rate_mouse) mouse_rate(input,tick_ms,gameplay,divisor);
        else {
        input->mouse_x = move_axis(input->mouse_x, input->pending.mouse_dx, gameplay, divisor, false, &input->gameplay_x_remainder);
        /* Windows upward motion is negative. The guest's upward aim needs
           positive cabinet Y; reverse only gameplay, preserving menu rows.
           Negate after widening so INT32_MIN is handled without overflow. */
        input->mouse_y = move_pitch(input,input->pending.mouse_dy,gameplay,divisor);
        }
        sample.x = (uint8_t)(128 + input->mouse_x);
        if (input->rate_mouse) {
            /* Reserve the original ten-count Y deadzone in both PC rate
               modes. Clear only outward remainder at the encoding limit. */
            const int minimum=input->gameplay_y_inverted?-117:-118;
            const int maximum=input->gameplay_y_inverted?118:117;
            if (input->mouse_y < minimum) {
                input->mouse_y=minimum;input->gameplay_y_remainder=0;
            } else if (input->mouse_y > maximum) {
                input->mouse_y=maximum;input->gameplay_y_remainder=0;
            }
        }
        /* One inversion after host filtering, before the original ADC path.
           Logical state stays canonical when the setting changes. */
        sample.y=war_look_encode_pitch(input->mouse_y,
            input->gameplay_y_inverted,input->rate_mouse);
    } else if(input->focused && input->character_selection) {
        sample.x=sample.y=128; /* Existing two-poll menu pulses encode the step. */
    } else if (input->focused && input->menu_divisor) {
        const int64_t x = 128 + scaled_delta(input->pending.mouse_dx,sensitivity,input->menu_divisor,false,&input->menu_x_remainder);
        const int64_t y = 128 + scaled_delta(input->pending.mouse_dy,sensitivity,input->menu_divisor,false,&input->menu_y_remainder);
        sample.x = (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x);
        sample.y = (uint8_t)(y < 0 ? 0 : y > 255 ? 255 : y);
        if (x <= 0 || x >= 255) input->menu_x_remainder = 0;
        if (y <= 0 || y >= 255) input->menu_y_remainder = 0;
    }
    /* Keyboard menus use the original calibrated ADC/direction path. Ctrl
       remains View, and adds a horizontal selection input only in original
       scene6. No character index, guest camera or game state is written. */
    if(input->focused && !input->positional_mouse) {
        const uint16_t pulse=input->pulse_menu|input->pulse_menu_second;
        const bool left=input->menu_left || (pulse&1u);
        const bool right=input->menu_right || (pulse&2u) ||
            (input->character_selection && input->pending.view);
        const bool up=input->menu_up || (pulse&4u),down=input->menu_down || (pulse&8u);
        if(input->character_selection) {
            /* Original Y selects the main avatar; X selects unlocked variants.
               PC Left/Right and Ctrl use the primary choice on this screen. */
            if(left || right)sample.y=left==right?128u:(left?0u:255u);
            if(up || down)sample.x=up==down?128u:(up?0u:255u);
        } else {
            if(left || right)sample.x=left==right?128u:(left?0u:255u);
            if(up || down)sample.y=up==down?128u:(up?0u:255u);
        }
    }
    if(input->focused && input->positional_mouse && (input->menu_left || input->menu_right))
        sample.x=input->menu_left==input->menu_right?128u:(input->menu_left?0u:255u);
    if(input->focused && input->positional_mouse && (input->menu_up || input->menu_down))
        sample.y=input->menu_up==input->menu_down?128u:war_look_encode_pitch(
            input->menu_up?117:-118,input->gameplay_y_inverted,true);
    input->pulse_menu_second=input->pulse_menu;input->pulse_menu=0;
    /* Original 0x800B4350 accepts a switch after two consecutive digital
       polls. Retain short presses through both; focus loss overrides them. */
    sample.digital &= (uint16_t)~(input->pulse_player | input->pulse_player_second);
    sample.system &= (uint16_t)~(input->pulse_system | input->pulse_system_second);
    input->pulse_player_second = input->pulse_player;
    input->pulse_system_second = input->pulse_system;
    input->pulse_player = input->pulse_system = 0;
    input_tail_record756(input,tick_ms,sample,tail_raw_dx,tail_raw_dy,tail_legacy_dx,tail_legacy_dy);
    input->pending.mouse_dx = 0;
    input->pending.mouse_dy = 0;
    return sample;
}

CabinetInput win32_input_sample(Win32Input *input)
{ return win32_input_sample_at(input,win32_input_clock_ms(input)); }
