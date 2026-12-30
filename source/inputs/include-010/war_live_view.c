#include "war_live_view.h"
#include "live_phase_audit221.h"
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <stdlib.h>

enum { WAR_HELP_CONTROLS = 57001, CPU_AUTO = 57010, CPU_WINDOWS, CPU_PREFER, CPU_FOUR };

/* These settings take effect on a fresh launch, when the host creates its
   worker pool. The launcher only accepts these four fixed values. */
static const char *const cpu_names[]={"auto","os","performance","four"};
static unsigned cpu_choice(void)
{
    const char *mode=getenv("WAR_CPU_CHOICE");
    for(unsigned i=0;i<4;i++)if(mode && !strcmp(mode,cpu_names[i]))return i;
    return 0;
}

#include "precision_wait199.h"
#include "guest_speed_display.h"
#include "host_pause_clock.h"
static bool pump_time(uint64_t *now);
static WarPrecisionWait live_pacing_wait;
static WarLiveView *active_view;
static const char window_class[]="WarPcLiveGuest";

static bool same_rect(const RECT *a,const RECT *b)
{
    return a->left==b->left && a->top==b->top &&
        a->right==b->right && a->bottom==b->bottom;
}

static void release_pointer(WarLiveView *v,bool restore)
{
    const bool captured=v->captured;
    v->pointer_refresh_valid=false;
    v->edge_recenter_valid=false;
    v->captured=false; /* ReleaseCapture may synchronously send CAPTURECHANGED. */
    if (v->clip_owned) {
        RECT actual;
        /* Do not undo a new foreground application's confinement. */
        if (GetClipCursor(&actual) && same_rect(&actual,&v->clip_bounds))
            (void)ClipCursor(&v->clip_previous);
        v->clip_owned=false;
    }
    if (captured) {
        if (GetCapture()==v->window) ReleaseCapture();
        if (v->cursor_hidden) { ShowCursor(TRUE); v->cursor_hidden=false; }
        if (restore && v->visible && GetForegroundWindow()==v->window)
            SetCursorPos(v->saved_cursor.x,v->saved_cursor.y);
    }
    v->input.pending.fire=v->input.pending.discard=false;
    v->input.pending.mouse_dx=v->input.pending.mouse_dy=0;
    v->input.menu_x_remainder=v->input.menu_y_remainder=0;
    v->input.gameplay_x_remainder=v->input.gameplay_y_remainder=0;
    v->input.rate_dx=v->input.rate_dy=0;v->input.rate_window_valid=false;
    v->input.mouse_x=v->input.mouse_y=0;
    v->input.discard_capture_motion=v->input.discard_legacy_capture_motion=false;v->input.suppressed_buttons=0;
    if (v->input.split_axes) win32_input_reset_split(&v->input);
    v->input.pulse_player&=(uint16_t)~0x30u;
    v->input.pulse_player_second&=(uint16_t)~0x30u;
    v->input.absolute_valid=v->input.legacy_valid=v->input.warp_valid=v->input.legacy_warp_valid=v->input.edge_warp_valid=false;
    v->input.legacy_dx=v->input.legacy_dy=0;
}

enum { WAR_CAPTURE_GEOMETRY=1,WAR_CAPTURE_CLIP_QUERY,WAR_CAPTURE_CLIP_APPLY,
       WAR_CAPTURE_CLIP_VERIFY,WAR_CAPTURE_OWNER,WAR_CAPTURE_CURSOR };

static void pointer_failed(WarLiveView *v,unsigned reason)
{
    if (v->visible && v->capture_failures<32) {
        fprintf(stdout,"HOST pointer-failure reason=%u instructions=%llu captured=%u requested=%u\n",
            reason,(unsigned long long)v->guest_instructions,v->captured,v->capture_requested);
    }
    v->capture_last_failure=reason;
    v->capture_requested=false;release_pointer(v,false);
    if (v->capture_failures<UINT64_MAX) ++v->capture_failures;
}

static void update_pointer_at(WarLiveView *v,bool force)
{
    /* All original game scenes own the pointer. Guest camera/demo flags and
       mission transitions must not release it or override an explicit Esc. */
    if (!v->visible || !v->window || v->closed || v->in_menu ||
        !v->capture_requested || !v->input.focused || GetForegroundWindow()!=v->window) {
        if (v->captured) release_pointer(v,false);
        return;
    }
    if (v->captured && GetCapture()!=v->window) {
        pointer_failed(v,WAR_CAPTURE_OWNER);return;
    }
    /* Input/window messages force a complete check. Original cabinet polls
       and idle pumps reuse verified geometry for at most 16 host ms while
       still checking foreground/capture ownership on every call. No guest
       timer, interrupt, button poll or relative mouse packet is skipped. */
    const uint64_t refreshed=GetTickCount64();
    if (!force && v->captured && v->clip_owned && v->pointer_refresh_valid &&
        refreshed>=v->pointer_refresh_ms && refreshed-v->pointer_refresh_ms<16) {
        if(v->pointer_cached_checks<UINT64_MAX)++v->pointer_cached_checks;
        return;
    }
    v->pointer_refresh_valid=true;v->pointer_refresh_ms=refreshed;
    if(v->pointer_checks<UINT64_MAX)++v->pointer_checks;
    RECT client; WarViewport viewport;
    if (!GetClientRect(v->window,&client) || !war_host_viewport(&v->options,
        client.right,client.bottom,v->width?v->width:4,v->height?v->height:3,&viewport)) {
        pointer_failed(v,WAR_CAPTURE_GEOMETRY);return;
    }
    POINT corners[2]={{viewport.x,viewport.y},{viewport.x+viewport.width,viewport.y+viewport.height}};
    if (!ClientToScreen(v->window,&corners[0]) || !ClientToScreen(v->window,&corners[1])) {
        pointer_failed(v,WAR_CAPTURE_GEOMETRY);return;
    }
    RECT bounds={corners[0].x,corners[0].y,corners[1].x,corners[1].y};
    const bool entering=!v->captured;
    /* ClipCursor intersects the requested region with the virtual desktop.
       A resized window can extend offscreen; verify the visible intersection
       rather than treating normal Windows clipping as an ownership failure. */
    const int vx=GetSystemMetrics(SM_XVIRTUALSCREEN),vy=GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw=GetSystemMetrics(SM_CXVIRTUALSCREEN),vh=GetSystemMetrics(SM_CYVIRTUALSCREEN);
    const int64_t vr=(int64_t)vx+vw,vb=(int64_t)vy+vh;
    if (vw<=0 || vh<=0 || vr>INT32_MAX || vb>INT32_MAX) { pointer_failed(v,WAR_CAPTURE_GEOMETRY);return; }
    if (bounds.left<vx) bounds.left=vx;
    if (bounds.top<vy) bounds.top=vy;
    if (bounds.right>vr) bounds.right=(LONG)vr;
    if (bounds.bottom>vb) bounds.bottom=(LONG)vb;
    if (bounds.left>=bounds.right || bounds.top>=bounds.bottom) { pointer_failed(v,WAR_CAPTURE_GEOMETRY);return; }
    if (!v->captured && (!GetCursorPos(&v->saved_cursor) || !GetClipCursor(&v->clip_previous))) {
        pointer_failed(v,WAR_CAPTURE_CLIP_QUERY);return;
    }
    RECT actual;
    if (v->captured && GetCapture()!=v->window) { pointer_failed(v,WAR_CAPTURE_OWNER);return; }
    const bool geometry_changed=!v->clip_owned || !same_rect(&v->clip_bounds,&bounds);
    bool repair=false;
    if (v->clip_owned) {
        if (!GetClipCursor(&actual)) { pointer_failed(v,WAR_CAPTURE_CLIP_QUERY);return; }
        repair=!same_rect(&actual,&v->clip_bounds);
    }
    /* Windows/remote-session transitions can reset confinement while our
       foreground window still owns capture. Reassert once, then verify.
       No retry or confinement is attempted after foreground/capture loss. */
    if (repair || !v->clip_owned || !same_rect(&v->clip_bounds,&bounds)) {
        if (!ClipCursor(&bounds)) { pointer_failed(v,WAR_CAPTURE_CLIP_APPLY);return; }
        v->clip_owned=true;v->clip_bounds=bounds;
        if (!GetClipCursor(&actual) || !same_rect(&actual,&bounds)) {
            pointer_failed(v,WAR_CAPTURE_CLIP_VERIFY);return;
        }
        if (repair && v->capture_repairs<UINT64_MAX) ++v->capture_repairs;
    }
    if (!v->captured) {
        SetCapture(v->window);
        if (GetCapture()!=v->window) {
            pointer_failed(v,WAR_CAPTURE_OWNER);return;
        }
        ShowCursor(FALSE);v->cursor_hidden=true;v->captured=true;
        v->input.discard_capture_motion=v->input.discard_legacy_capture_motion=true;
        v->input.absolute_valid=v->input.legacy_valid=false;
        v->input.pending.mouse_dx=v->input.pending.mouse_dy=0;
    }
    const POINT center={bounds.left+(bounds.right-bounds.left)/2,bounds.top+(bounds.bottom-bounds.top)/2};
    POINT now;
    /* Relative devices always recenter. Absolute remote devices use explicit
       recenter mode only when their client honors the server warp; otherwise
       a fabricated center baseline can cause a stationary client to spin. */
    /* Native raw deltas continue at the clip edge. Recenter on acquisition
       or geometry changes; continuous warps are remote opt-in only. */
    if ((entering || geometry_changed ||
        (v->input.absolute_pointer && v->input.absolute_recenter)) && GetCursorPos(&now) &&
        (now.x!=center.x || now.y!=center.y) && SetCursorPos(center.x,center.y))
        win32_input_note_warp(&v->input,center.x,center.y,
            viewport.x+(center.x-corners[0].x),viewport.y+(center.y-corners[0].y));
    bool position_known=GetCursorPos(&now)!=FALSE;
    bool inside=position_known && now.x>=bounds.left && now.x<bounds.right &&
        now.y>=bounds.top && now.y<bounds.bottom;
    /* Remote packets can leave the server cursor at a synthetic center.
       Inspect the validated raw-position anchor as well as the visible cursor.
       This requests a bounded warp; it never fabricates a continuing turn. */
    const bool raw_edge=v->input.absolute_valid &&
        (v->input.absolute_x<=bounds.left+15 || v->input.absolute_x>=bounds.right-16);
    if(inside && v->input.absolute_pointer && v->input.absolute_valid &&
       !v->input.absolute_recenter && bounds.right-bounds.left>=128 &&
       (raw_edge || now.x-bounds.left<16 || bounds.right-1-now.x<16)) {
        const uint64_t tick=GetTickCount64();
        /* Only verified foreground/capture can move the pointer. At most one
           edge attempt per 100 ms, preserving Y and original guest controls.
           An uncooperative remote client stays captured without invented turn
           input; local relative raw devices never enter this path. */
        if(!v->edge_recenter_valid || tick<v->edge_recenter_ms || tick-v->edge_recenter_ms>=100) {
            v->edge_recenter_valid=true;v->edge_recenter_ms=tick;
            if(v->edge_recenter_attempts<UINT64_MAX)++v->edge_recenter_attempts;
            if(SetCursorPos(center.x,now.y)) {
                win32_input_note_edge_warp(&v->input,center.x,now.y,
                    viewport.x+(center.x-corners[0].x),viewport.y+(now.y-corners[0].y));
                position_known=GetCursorPos(&now)!=FALSE;
                inside=position_known && now.x>=bounds.left && now.x<bounds.right &&
                    now.y>=bounds.top && now.y<bounds.bottom;
            }
        }
    }
    if (!inside) {
        if(v->cursor_outside<UINT64_MAX)++v->cursor_outside;
        /* An absolute remote packet can report outside the verified clip.
           Releasing capture here routes subsequent buttons to the desktop.
           Retain verified ownership, try one bounded correction, and never
           invent a mouse baseline when the remote client ignores the warp. */
        if(GetForegroundWindow()!=v->window || GetCapture()!=v->window) {
            pointer_failed(v,WAR_CAPTURE_OWNER);return;
        }
        if(position_known) {
            const POINT repaired={now.x<bounds.left?bounds.left:now.x>=bounds.right?bounds.right-1:now.x,
                now.y<bounds.top?bounds.top:now.y>=bounds.bottom?bounds.bottom-1:now.y};
            if(SetCursorPos(repaired.x,repaired.y) && GetCursorPos(&now) &&
               now.x>=bounds.left && now.x<bounds.right && now.y>=bounds.top && now.y<bounds.bottom) {
                if(v->cursor_repairs<UINT64_MAX)++v->cursor_repairs;
                win32_input_note_warp(&v->input,now.x,now.y,
                    viewport.x+(now.x-corners[0].x),viewport.y+(now.y-corners[0].y));
                inside=true;
            }
        }
        if(!inside) {
            RECT verified;
            if(GetForegroundWindow()!=v->window || GetCapture()!=v->window) {
                pointer_failed(v,WAR_CAPTURE_OWNER);return;
            }
            if(!GetClipCursor(&verified) || !same_rect(&verified,&bounds)) {
                pointer_failed(v,WAR_CAPTURE_CLIP_VERIFY);return;
            }
            if(v->cursor_unconfirmed<UINT64_MAX)++v->cursor_unconfirmed;
        }
    }
}

static void update_pointer(WarLiveView *v) { update_pointer_at(v,true); }
static void update_pointer_periodic(WarLiveView *v) { update_pointer_at(v,false); }

void war_live_gameplay(WarLiveView *v,bool allowed)
{
    if (!v || active_view!=v) return;
    v->gameplay_allowed=allowed;
    update_pointer(v);
}

static bool apply_fullscreen(WarLiveView *v)
{
    if (!v->window || v->fullscreen_applied==v->options.fullscreen) return true;
    /* Hidden diagnostics exercise settings only. WindowPlacement can reveal
       even a never-shown window, so do not alter native display state here. */
    if (!v->visible) { v->fullscreen_applied=v->options.fullscreen; return true; }
    release_pointer(v,false);
    const LONG_PTR old_style=GetWindowLongPtrA(v->window,GWL_STYLE);
    if (v->options.fullscreen) {
        WINDOWPLACEMENT placement={.length=sizeof placement};
        MONITORINFO monitor={.cbSize=sizeof monitor};
        if (!GetWindowPlacement(v->window,&placement) ||
            !GetMonitorInfoA(MonitorFromWindow(v->window,MONITOR_DEFAULTTONEAREST),&monitor)) return false;
        SetLastError(0);
        if (!SetWindowLongPtrA(v->window,GWL_STYLE,(old_style&~WS_OVERLAPPEDWINDOW)|WS_POPUP) && GetLastError()) return false;
        if (!SetWindowPos(v->window,NULL,monitor.rcMonitor.left,monitor.rcMonitor.top,
            monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,
            SWP_FRAMECHANGED|SWP_NOACTIVATE|SWP_NOZORDER)) {
            SetWindowLongPtrA(v->window,GWL_STYLE,old_style); SetWindowPlacement(v->window,&placement); return false;
        }
        v->windowed_placement=placement;v->placement_valid=true;v->fullscreen_applied=true;
    } else {
        if (!v->placement_valid) return false;
        SetLastError(0);
        if (!SetWindowLongPtrA(v->window,GWL_STYLE,(old_style&~WS_POPUP)|WS_OVERLAPPEDWINDOW) && GetLastError()) return false;
        if (!SetWindowPlacement(v->window,&v->windowed_placement) ||
            !SetWindowPos(v->window,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED)) return false;
        v->fullscreen_applied=false;
    }
    return true;
}

static void refresh_options(WarLiveView *v,bool resize)
{
    v->options.fullscreen=true;
    win32_input_set_split_axes(&v->input,v->options.split_axes);
    (void)win32_input_set_split_tuning(&v->input,v->options.split_window_ms,
        v->options.split_full_speed);
    CheckMenuRadioItem(v->menu,WAR_OPT_RENDERER_SOFTWARE,WAR_OPT_RENDERER_DX12,
        WAR_OPT_RENDERER_SOFTWARE+(unsigned)v->renderer_active,MF_BYCOMMAND);
    CheckMenuRadioItem(v->menu,WAR_OPT_ASPECT43,WAR_OPT_ASPECT169,
        WAR_OPT_ASPECT43+v->options.aspect,MF_BYCOMMAND);
    const unsigned sizes[]={640,960,1280,1920,2560,3840};
    for (unsigned n=0;n<6;++n) if (sizes[n]==v->options.width)
        CheckMenuRadioItem(v->menu,WAR_OPT_WIDTH640,WAR_OPT_WIDTH3840,WAR_OPT_WIDTH640+n,MF_BYCOMMAND);
    for (unsigned n=0;n<5;++n) CheckMenuItem(v->menu,WAR_OPT_VOLUME0+n,
        MF_BYCOMMAND|(v->options.volume==n*25u?MF_CHECKED:MF_UNCHECKED));
    CheckMenuRadioItem(v->menu,WAR_OPT_UPSCALE_NEAREST,WAR_OPT_UPSCALE_SMOOTH,
        v->options.smooth_upscale?WAR_OPT_UPSCALE_SMOOTH:WAR_OPT_UPSCALE_NEAREST,MF_BYCOMMAND);
    CheckMenuItem(v->menu,WAR_OPT_MUTE,MF_BYCOMMAND|(v->options.muted?MF_CHECKED:MF_UNCHECKED));
    const unsigned game_divisors[]={64,32,16,8},menu_divisors[]={16,8,4,2};
    for (unsigned n=0;n<4;++n) {
        CheckMenuItem(v->menu,WAR_OPT_MOUSE_VERYLOW+n,MF_BYCOMMAND|
            (v->options.mouse_divisor==game_divisors[n]?MF_CHECKED:MF_UNCHECKED));
        CheckMenuItem(v->menu,WAR_OPT_MENU_VERYLOW+n,MF_BYCOMMAND|
            (v->options.menu_mouse_divisor==menu_divisors[n]?MF_CHECKED:MF_UNCHECKED));
    }
    CheckMenuItem(v->menu,WAR_OPT_INVERT_Y,MF_BYCOMMAND|(v->options.look.invert_y?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(v->menu,WAR_OPT_ABSOLUTE_RECENTER,MF_BYCOMMAND|
        (v->options.absolute_recenter?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(v->menu,WAR_OPT_SPLIT_MOUSE,MF_BYCOMMAND|(v->input.split_axes?MF_CHECKED:MF_UNCHECKED));
    const unsigned windows[]={20,55,75},speeds[]={375,2000,8000};
    const unsigned selected_window=v->input.split_window_ms?v->input.split_window_ms:20;
    const unsigned selected_speed=v->input.split_full_speed?v->input.split_full_speed:2000;
    for (unsigned n=0;n<3;++n) {
        CheckMenuItem(v->menu,WAR_OPT_SPLIT_WINDOW20+n,MF_BYCOMMAND|(selected_window==windows[n]?MF_CHECKED:MF_UNCHECKED));
        CheckMenuItem(v->menu,WAR_OPT_SPLIT_SPEED375+n,MF_BYCOMMAND|(selected_speed==speeds[n]?MF_CHECKED:MF_UNCHECKED));
    }
    CheckMenuItem(v->menu,WAR_OPT_BOOT_DIAGNOSTICS,MF_BYCOMMAND|
        (v->hide_boot_diagnostics?MF_UNCHECKED:MF_CHECKED));
    CheckMenuRadioItem(v->menu,WAR_OPT_LAN_SERVER_NO,WAR_OPT_LAN_SERVER_YES,
        v->options.lan_server?WAR_OPT_LAN_SERVER_YES:WAR_OPT_LAN_SERVER_NO,MF_BYCOMMAND);
    CheckMenuRadioItem(v->menu,WAR_OPT_LAN_GROUP_A,WAR_OPT_LAN_GROUP_D,
        WAR_OPT_LAN_GROUP_A+v->options.lan_group,MF_BYCOMMAND);
    (void)win32_input_set_divisors(&v->input,v->options.menu_mouse_divisor,v->options.mouse_divisor);
    win32_input_set_invert_y(&v->input,v->options.look.invert_y);
    v->input.absolute_recenter=v->options.absolute_recenter;
    if (!apply_fullscreen(v)) { v->closed=true;return; }

    if (resize && v->window && !v->fullscreen_applied) {
        RECT rect={0,0,(LONG)v->options.width,
            (LONG)(v->options.width*(v->options.aspect?9u:3u)/(v->options.aspect?16u:4u))};
        if (AdjustWindowRect(&rect,WS_OVERLAPPEDWINDOW,TRUE))
            SetWindowPos(v->window,NULL,0,0,rect.right-rect.left,rect.bottom-rect.top,
                SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    }
    if (v->window) { DrawMenuBar(v->window); InvalidateRect(v->window,NULL,FALSE); }
}

static HMENU make_options(void)
{
    HMENU bar=CreateMenu(),options=CreatePopupMenu(),video=CreatePopupMenu(),audio=CreatePopupMenu(),mouse=CreatePopupMenu(),lan=CreatePopupMenu();
    HMENU cpu=NULL;
    if (!bar || !options || !video || !audio || !mouse || !lan) goto failed;
    const bool ok=AppendMenuA(video,MF_STRING,WAR_OPT_RENDERER_SOFTWARE,"Software renderer") &&
        AppendMenuA(video,MF_STRING,WAR_OPT_RENDERER_GPU,"Direct3D 11 GPU (experimental)") &&
        AppendMenuA(video,MF_STRING,WAR_OPT_RENDERER_DX12,"Direct3D 12 GPU (experimental)") &&
        AppendMenuA(video,MF_SEPARATOR,0,NULL) &&
        AppendMenuA(video,MF_STRING,WAR_OPT_ASPECT43,"4:3 original view") &&
        AppendMenuA(video,MF_STRING,WAR_OPT_ASPECT169,"16:9 presentation (4:3 game view)") &&
        AppendMenuA(video,MF_SEPARATOR,0,NULL) &&

        AppendMenuA(video,MF_STRING,WAR_OPT_UPSCALE_NEAREST,"Upscaling: sharp original pixels") &&
        AppendMenuA(video,MF_STRING,WAR_OPT_UPSCALE_SMOOTH,"Upscaling: smooth (optional)") &&
        AppendMenuA(video,MF_STRING|MF_GRAYED,0,"Full-screen uses desktop resolution, up to 4K") &&
        AppendMenuA(video,MF_STRING,WAR_OPT_BOOT_DIAGNOSTICS,"Show boot diagnostics (this session)") &&
        AppendMenuA(audio,MF_STRING,WAR_OPT_VOLUME0,"Master volume: 0%") &&
        AppendMenuA(audio,MF_STRING,WAR_OPT_VOLUME25,"Master volume: 25%") &&
        AppendMenuA(audio,MF_STRING,WAR_OPT_VOLUME50,"Master volume: 50%") &&
        AppendMenuA(audio,MF_STRING,WAR_OPT_VOLUME75,"Master volume: 75%") &&
        AppendMenuA(audio,MF_STRING,WAR_OPT_VOLUME100,"Master volume: 100%") &&
        AppendMenuA(audio,MF_STRING,WAR_OPT_MUTE,"Mute") &&
        AppendMenuA(audio,MF_STRING|MF_GRAYED,0,"Effects: original audio mix") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MOUSE_SLIDER,"Horizontal mouse sensitivity...") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_INVERT_Y,"Invert Y Axis (Look)") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_ABSOLUTE_RECENTER,"Recenter absolute pointer (remote/KVM experiment)") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_PDF_MOUSE,"Use PDF mouse preset (55 ms / 375)") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_RATE_MOUSE,"Use transient mouse aim") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_MOUSE,"Split-axis mouse aim (experimental)") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_WINDOW20,"Horizontal smoothing: 20 ms") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_WINDOW55,"Horizontal smoothing: 55 ms") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_WINDOW75,"Horizontal smoothing: 75 ms") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_SPEED375,"Full horizontal turn: 375 counts/second") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_SPEED2000,"Full horizontal turn: 2000 counts/second") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_SPLIT_SPEED8000,"Full horizontal turn: 8000 counts/second") &&
        AppendMenuA(mouse,MF_SEPARATOR,0,NULL) &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MOUSE_VERYLOW,"Gameplay sensitivity: very low") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MOUSE_LOW,"Gameplay sensitivity: low") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MOUSE_NORMAL,"Gameplay sensitivity: normal") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MOUSE_HIGH,"Gameplay sensitivity: high") &&
        AppendMenuA(mouse,MF_SEPARATOR,0,NULL) &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MENU_VERYLOW,"Menu sensitivity: very low") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MENU_LOW,"Menu sensitivity: low") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MENU_NORMAL,"Menu sensitivity: normal") &&
        AppendMenuA(mouse,MF_STRING,WAR_OPT_MENU_HIGH,"Menu sensitivity: high") &&
        AppendMenuA(mouse,MF_STRING|MF_GRAYED,0,"Esc releases the pointer; click to resume") &&
        AppendMenuA(lan,MF_STRING,WAR_OPT_LAN_SERVER_NO,"Server: No") &&
        AppendMenuA(lan,MF_STRING,WAR_OPT_LAN_SERVER_YES,"Server: Yes") &&
        AppendMenuA(lan,MF_SEPARATOR,0,NULL) &&
        AppendMenuA(lan,MF_STRING,WAR_OPT_LAN_GROUP_A,"Group A") &&
        AppendMenuA(lan,MF_STRING,WAR_OPT_LAN_GROUP_B,"Group B") &&
        AppendMenuA(lan,MF_STRING,WAR_OPT_LAN_GROUP_C,"Group C") &&
        AppendMenuA(lan,MF_STRING,WAR_OPT_LAN_GROUP_D,"Group D") &&
        AppendMenuA(lan,MF_SEPARATOR,0,NULL) &&
        AppendMenuA(lan,MF_STRING|MF_GRAYED,0,getenv("WAR_LAN_MAP")?"LAN test active - changes apply next time":"Start a LAN test from the launcher");
    if (!ok) goto failed;
    if (!AppendMenuA(options,MF_POPUP,(UINT_PTR)video,"Video")) goto failed;
    video=NULL;
    if(getenv("WAR_CPU_CHOICE")){
        cpu=CreatePopupMenu();
        if(!cpu || !AppendMenuA(cpu,MF_STRING,CPU_AUTO,"Automatic (recommended)") ||
           !AppendMenuA(cpu,MF_STRING,CPU_WINDOWS,"Windows scheduling / 8 workers") ||
           !AppendMenuA(cpu,MF_STRING,CPU_PREFER,"Prefer performance cores / 8 workers") ||
           !AppendMenuA(cpu,MF_STRING,CPU_FOUR,"Windows scheduling / 4 workers") ||
           !AppendMenuA(cpu,MF_SEPARATOR,0,NULL) ||
           !AppendMenuA(cpu,MF_STRING|MF_GRAYED,0,"Changes apply next launch") ||
           !AppendMenuA(options,MF_POPUP,(UINT_PTR)cpu,"CPU scheduling"))goto failed;
        CheckMenuRadioItem(cpu,CPU_AUTO,CPU_FOUR,CPU_AUTO+cpu_choice(),MF_BYCOMMAND);
        cpu=NULL;
    }
    if (!AppendMenuA(options,MF_POPUP,(UINT_PTR)audio,"Audio")) goto failed;
    audio=NULL;
    if (!AppendMenuA(options,MF_POPUP,(UINT_PTR)mouse,"Mouse")) goto failed;
    mouse=NULL;
    if (!AppendMenuA(options,MF_POPUP,(UINT_PTR)lan,"LAN defaults")) goto failed;
    lan=NULL;
    if (!AppendMenuA(options,MF_SEPARATOR,0,NULL) ||
        !AppendMenuA(options,MF_STRING,WAR_HELP_CONTROLS,"&How to Play...") ||
        !AppendMenuA(options,MF_STRING|MF_GRAYED,0,"Full-screen only") ||
        !AppendMenuA(options,MF_SEPARATOR,0,NULL) ||
        !AppendMenuA(options,MF_STRING,WAR_OPT_OPERATOR_TEST,"Original cabinet settings (Test/F2)") ||
        !AppendMenuA(options,MF_STRING,WAR_OPT_SAVE,"Save local settings") ||
        !AppendMenuA(options,MF_SEPARATOR,0,NULL) ||
        !AppendMenuA(options,MF_STRING,WAR_OPT_EXIT,"Exit WAR-PC") ||
        !AppendMenuA(bar,MF_POPUP,(UINT_PTR)options,"Options")) goto failed;
    options=NULL; /* Menu bar owns the transferred popup, including on failure. */
    if (!AppendMenuA(bar,MF_STRING|MF_GRAYED,0,"WAR-PC v" WAR_PC_VERSION)) goto failed;
    return bar;
failed:
    if (cpu) DestroyMenu(cpu);
    if (video) DestroyMenu(video);
    if (audio) DestroyMenu(audio);
    if (mouse) DestroyMenu(mouse);
    if (lan) DestroyMenu(lan);
    if (options) DestroyMenu(options);
    if (bar) DestroyMenu(bar);
    return NULL;
}

bool war_live_input_options(WarLiveView *v,unsigned game,unsigned menu,bool inverted)
{
    if (!v || active_view!=v || !game || game>1024 || !menu || menu>1024) return false;
    v->options.mouse_divisor=game;v->options.menu_mouse_divisor=menu;
    if (v->options.look.invert_y!=inverted)
        (void)war_look_set_invert_y(&v->options.look,inverted);
    refresh_options(v,false);return true;
}

bool war_live_take_renderer_backend(WarLiveView *v,WarRendererTarget *target)
{
    if(!v || active_view!=v || !target || !v->renderer_request_pending ||
        (unsigned)v->renderer_requested>WAR_RENDER_D3D12)return false;
    *target=v->renderer_requested;v->renderer_request_pending=false;return true;
}
bool war_live_take_renderer_request(WarLiveView *v,bool *hardware)
{
    if(!hardware)return false;
    WarRendererTarget target;
    if(!war_live_take_renderer_backend(v,&target))return false;
    *hardware=target!=WAR_RENDER_SOFTWARE;return true;
}
void war_live_renderer_backend_status(WarLiveView *v,WarRendererTarget active)
{
    if(!v || active_view!=v || (unsigned)active>WAR_RENDER_D3D12 || v->renderer_active==active)return;
    v->renderer_active=active;v->renderer_hardware_active=active!=WAR_RENDER_SOFTWARE;
    refresh_options(v,false);
}
void war_live_renderer_status(WarLiveView *v,bool hardware_active)
{ war_live_renderer_backend_status(v,hardware_active?WAR_RENDER_D3D11:WAR_RENDER_SOFTWARE); }


bool war_live_configure(WarLiveView *v,const char *path)
{
    if (!v || active_view!=v || !path || !*path || strlen(path)>=sizeof v->settings_path) return false;
    const DWORD attrs=GetFileAttributesA(path);
    if (attrs!=INVALID_FILE_ATTRIBUTES && (attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))) return false;
    HANDLE f=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (f==INVALID_HANDLE_VALUE) {
        if (GetLastError()!=ERROR_FILE_NOT_FOUND) return false;
    } else {
        LARGE_INTEGER size; char text[WAR_HOST_SETTINGS_CAPACITY]; DWORD read=0;
        BY_HANDLE_FILE_INFORMATION info;
        const bool ok=GetFileInformationByHandle(f,&info) && !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) &&
            GetFileSizeEx(f,&size) && size.QuadPart>0 && size.QuadPart<WAR_HOST_SETTINGS_CAPACITY &&
            ReadFile(f,text,(DWORD)size.QuadPart,&read,NULL) && read==(DWORD)size.QuadPart &&
            war_host_decode(&v->options,text,read);
        CloseHandle(f); if (!ok) return false;
    }
    memcpy(v->settings_path,path,strlen(path)+1); refresh_options(v,true); return true;
}

bool war_live_save_settings(WarLiveView *v)
{
    if (!v || active_view!=v || !*v->settings_path) return false;
    char text[WAR_HOST_SETTINGS_CAPACITY],temporary[1024];
    if (!war_host_encode(&v->options,text,sizeof text)) return false;
    int n=snprintf(temporary,sizeof temporary,"%s.pending",v->settings_path);
    if (n<0 || (size_t)n>=sizeof temporary) return false;
    DWORD attrs=GetFileAttributesA(v->settings_path);
    if (attrs!=INVALID_FILE_ATTRIBUTES && (attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))) return false;
    HANDLE f=CreateFileA(temporary,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return false;
    DWORD written=0; const DWORD bytes=(DWORD)strlen(text);
    bool ok=WriteFile(f,text,bytes,&written,NULL) && written==bytes && FlushFileBuffers(f);
    if (!CloseHandle(f)) ok=false;
    attrs=GetFileAttributesA(v->settings_path);
    if (attrs!=INVALID_FILE_ATTRIBUTES && (attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))) ok=false;
    if (ok) ok=MoveFileExA(temporary,v->settings_path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    if (!ok) DeleteFileA(temporary);
    return ok;
}

static void release_input(WarLiveView *v)
{
    v->operator_polls=0;
    v->resume_after_menu=v->resume_after_resize=false;
    v->initial_capture_pending=false;
    v->capture_requested=false; release_pointer(v,false);
    win32_input_set_focus(&v->input,false);
}

enum { WAR_PAUSE_MENU=1,WAR_PAUSE_RESIZE=2 };
static void begin_host_pause(WarLiveView *v,unsigned reason)
{
    if(v->host_pause_mask&reason)return;
    const bool first=!v->host_pause_mask;
    v->host_pause_mask|=reason; /* Guard message reentry before calling WinMM. */
    if(first) {
        v->host_pause_clock_valid=pump_time(&v->host_pause_start);
        if(v->host_pause_events<UINT_MAX)++v->host_pause_events;
        (void)war_audio_set_suspended(&v->audio,true);
    }
}
static void end_host_pause(WarLiveView *v,unsigned reason)
{
    if(!(v->host_pause_mask&reason))return;
    v->host_pause_mask&=~reason;if(v->host_pause_mask)return;
    if(!v->closed)(void)war_audio_set_suspended(&v->audio,false);
    /* Resume API time belongs to the explicit host pause, never guest time. */
    uint64_t now;WarPauseShift shift;
    if(!v->host_pause_clock_valid || !pump_time(&now) ||
       !war_host_pause_shift(v->pace_start_tick,v->display_last_tick,v->host_pause_start,now,&shift) ||
       v->host_paused_ticks>UINT64_MAX-shift.duration) {
        fputs("HOST explicit-pause clock unavailable; session stopped.\n",stderr);v->closed=true;return;
    }
    v->pace_start_tick=shift.epoch;v->display_last_tick=shift.display_tick;
    v->host_paused_ticks+=shift.duration;
    if(v->visible && v->host_pause_events<=128)
        fprintf(stdout,"HOST explicit-pause ticks=%llu total=%llu frequency=%llu instructions=%llu events=%u\n",
            (unsigned long long)shift.duration,(unsigned long long)v->host_paused_ticks,
            (unsigned long long)v->display_frequency,(unsigned long long)v->guest_instructions,v->host_pause_events);
}

#include "mouse_slider758.inc"

/* Paint only outside the original image. Clearing its viewport before a
   stretch creates an observable black intermediate frame on composed/remote
   desktops. Original black image pixels still pass through unchanged. */
static void paint_borders(HDC output,const RECT *client,const WarViewport *viewport)
{
    const int right=viewport->x+viewport->width,bottom=viewport->y+viewport->height;
    const RECT borders[4]={
        {client->left,client->top,client->right,viewport->y},
        {client->left,bottom,client->right,client->bottom},
        {client->left,viewport->y,viewport->x,bottom},
        {right,viewport->y,client->right,bottom}
    };
    for(unsigned n=0;n<4;++n)
        if(borders[n].right>borders[n].left && borders[n].bottom>borders[n].top)
            FillRect(output,&borders[n],GetStockObject(BLACK_BRUSH));
}

static LRESULT paint_window(WarLiveView *v,HWND window)
{
        PAINTSTRUCT paint;
        HDC output=BeginPaint(window,&paint);
        if (!output) return 0;
        RECT client;
        if(v->presenter && v->presenter_frame && !(v->hide_boot_diagnostics && !v->original_game_frames_seen) &&
           GetClientRect(window,&client) && client.right>0 && client.bottom>0) {
            WarViewport viewport;
            if(war_host_viewport(&v->options,client.right,client.bottom,v->width,v->height,&viewport) &&
               war_presenter_filter(v->presenter,v->options.smooth_upscale)) {
                const WarPresentResult result=war_presenter_draw(v->presenter,client.right,client.bottom,&viewport);
                if(result!=WAR_PRESENT_FAILED){EndPaint(window,&paint);return 0;}
                war_presenter_report(v->presenter);war_presenter_close(v->presenter);v->presenter=NULL;
                v->presenter_frame=false; /* Next actual frame refreshes GDI. */
            }
        }
        if (GetClientRect(window,&client)) {
            int width=client.right-client.left,height=client.bottom-client.top;
            if (v->hide_boot_diagnostics && !v->original_game_frames_seen) {
                /* Host presentation, not fabricated guest graphics. Preserve
                   the original bitmap so unchecking restores it immediately. */
                FillRect(output,&client,GetStockObject(BLACK_BRUSH));
                SetBkMode(output,TRANSPARENT);SetTextColor(output,RGB(220,220,220));
                DrawTextA(output,"Starting WAR...",-1,&client,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            } else if (v->bitmap && width>0 && height>0) {
                WarViewport viewport;
                if (!war_host_viewport(&v->options,width,height,v->width,v->height,&viewport)) {
                    EndPaint(window,&paint); return 0;
                }
                width=viewport.width; height=viewport.height;
                HDC source=CreateCompatibleDC(output);
                if (source) {
                    HGDIOBJ previous=SelectObject(source,v->bitmap);
                    if (previous && previous!=HGDI_ERROR) {
                        paint_borders(output,&client,&viewport);
                        SetStretchBltMode(output,v->options.smooth_upscale?HALFTONE:COLORONCOLOR);
                        if(v->options.smooth_upscale)SetBrushOrgEx(output,0,0,NULL);
                        StretchBlt(output,viewport.x,viewport.y,width,height,
                                   source,0,0,(int)v->width,(int)v->height,SRCCOPY);
                        SelectObject(source,previous);
                    }
                    DeleteDC(source);
                }
            } else if (!v->bitmap) {
                FillRect(output,&client,GetStockObject(BLACK_BRUSH));
            }
        }
        EndPaint(window,&paint);
        return 0;
}

static LRESULT CALLBACK live_messages(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    WarLiveView *v=active_view;
    if (msg==WM_NCCREATE && v && !v->window) { v->window=window; return TRUE; }
    if (!v || v->window!=window) return DefWindowProcA(window,msg,wp,lp);
    switch(msg) {
    case WM_SETFOCUS:
        win32_input_set_focus(&v->input,!v->in_menu);
        /* Startup may capture once; focus return requires an inside click. */
        if (!v->captured) v->capture_requested=v->initial_capture_pending && !v->in_menu;
        v->initial_capture_pending=false;update_pointer(v);return 0;
    case WM_KILLFOCUS: v->operator_polls=0; release_input(v); return 0;
    case WM_ACTIVATEAPP: if (!wp) release_input(v); return 0;
    case WM_ACTIVATE: if (LOWORD(wp)==WA_INACTIVE) release_input(v);return 0;
    case WM_CANCELMODE:
        v->capture_requested=false;release_pointer(v,false);return 0;
    case WM_ENTERSIZEMOVE:
        begin_host_pause(v,WAR_PAUSE_RESIZE);
        v->resume_after_resize=v->capture_requested;
        v->capture_requested=false;release_pointer(v,false);return 0;
    case WM_EXITSIZEMOVE:
        end_host_pause(v,WAR_PAUSE_RESIZE);
        v->capture_requested=v->resume_after_resize;
        v->resume_after_resize=false;update_pointer(v);return 0;
    case WM_ENTERMENULOOP:
        begin_host_pause(v,WAR_PAUSE_MENU);
        if(!v->in_menu)v->resume_after_menu=v->capture_requested;
        v->in_menu=true;v->capture_requested=false;release_pointer(v,false);
        win32_input_set_focus(&v->input,false);return 0;
    case WM_EXITMENULOOP:
        end_host_pause(v,WAR_PAUSE_MENU);
        v->in_menu=false;win32_input_set_focus(&v->input,GetFocus()==window);
        v->capture_requested=v->resume_after_menu;v->resume_after_menu=false;
        update_pointer(v);return 0;
    case WM_COMMAND: {
        const unsigned id=LOWORD(wp);
        if (HIWORD(wp)) return DefWindowProcA(window,msg,wp,lp);
        if (id==WAR_OPT_EXIT) { SendMessageA(window,WM_CLOSE,0,0);return 0; }
        if (id==WAR_HELP_CONTROLS) {
            const bool menu=v->in_menu,capture=v->capture_requested;
            begin_host_pause(v,4u);
            v->in_menu=true;v->capture_requested=false;
            release_pointer(v,false);win32_input_set_focus(&v->input,false);
            MessageBoxW(window,
                L"Start a game\r\n"
                L"1 adds a credit. Press 2 to start.\r\n"
                L"Use the arrow keys to choose a character, then left-click to confirm.\r\n\r\n"
                L"Move and aim\r\n"
                L"W / S     Move forward or backward\r\n"
                L"A / D     Strafe left or right\r\n"
                L"Mouse     Look around and aim\r\n"
                L"Space     Jump\r\n"
                L"Ctrl         Change view\r\n\r\n"
                L"Combat\r\n"
                L"Left click       Fire\r\n"
                L"Right click     Discard weapon\r\n\r\n"
                L"Esc opens Options. Choose Mouse to adjust sensitivity.\r\n"
                L"F2 opens the original cabinet test menu.",
                L"How to Play",MB_OK|MB_ICONINFORMATION);
            v->in_menu=menu;win32_input_set_focus(&v->input,!menu && GetFocus()==window);
            v->capture_requested=capture && !menu && GetForegroundWindow()==window;
            end_host_pause(v,4u);update_pointer(v);return 0;
        }
        if(id>=CPU_AUTO && id<=CPU_FOUR && getenv("WAR_CPU_CHOICE")){
            /* Session working directory is created fresh by war_pc.py. */
            FILE *file=fopen("cpu-choice.txt","wb");
            bool saved=false;
            if(file){
                int rc=fputs(cpu_names[id-CPU_AUTO],file);
                saved=fclose(file)==0 && rc>=0;
            }
            if(saved)CheckMenuRadioItem(v->menu,CPU_AUTO,CPU_FOUR,id,MF_BYCOMMAND);
            else MessageBoxW(window,L"Unable to save the CPU setting.",L"WAR Resurgence",MB_ICONWARNING);
            return 0;
        }
        if(id==WAR_OPT_MOUSE_SLIDER){show_mouse_slider758(v);return 0;}
        const unsigned widths[]={640,960,1280,1920,2560,3840};
        const unsigned game[]={64,32,16,8},menu[]={16,8,4,2};
        const unsigned windows[]={20,55,75},speeds[]={375,2000,8000};
        bool resize=false;
        if(id==WAR_OPT_RENDERER_SOFTWARE || id==WAR_OPT_RENDERER_GPU || id==WAR_OPT_RENDERER_DX12) {
            v->renderer_requested=(WarRendererTarget)(id-WAR_OPT_RENDERER_SOFTWARE);v->renderer_request_pending=true;
        }
        else if (id==WAR_OPT_ASPECT43 || id==WAR_OPT_ASPECT169) { v->options.aspect=id-WAR_OPT_ASPECT43; resize=true; }
        else if (id>=WAR_OPT_WIDTH640 && id<=WAR_OPT_WIDTH3840) { v->options.width=widths[id-WAR_OPT_WIDTH640]; resize=true; }
        else if(id==WAR_OPT_UPSCALE_NEAREST || id==WAR_OPT_UPSCALE_SMOOTH)
            v->options.smooth_upscale=id==WAR_OPT_UPSCALE_SMOOTH;
        else if (id>=WAR_OPT_VOLUME0 && id<=WAR_OPT_VOLUME100) v->options.volume=(id-WAR_OPT_VOLUME0)*25u;
        else if (id==WAR_OPT_MUTE) v->options.muted=!v->options.muted;
        else if (id==WAR_OPT_WINDOWED || id==WAR_OPT_FULLSCREEN) { refresh_options(v,false);return 0; }
        else if (id>=WAR_OPT_MOUSE_VERYLOW && id<=WAR_OPT_MOUSE_HIGH) v->options.mouse_divisor=game[id-WAR_OPT_MOUSE_VERYLOW];
        else if (id>=WAR_OPT_MENU_VERYLOW && id<=WAR_OPT_MENU_HIGH) v->options.menu_mouse_divisor=menu[id-WAR_OPT_MENU_VERYLOW];
        else if (id==WAR_OPT_INVERT_Y) {
            (void)war_look_set_invert_y(&v->options.look,!v->options.look.invert_y);
        }
        else if (id==WAR_OPT_ABSOLUTE_RECENTER) {
            v->options.absolute_recenter=!v->options.absolute_recenter;
            v->input.absolute_valid=v->input.legacy_valid=false;
            v->input.warp_valid=v->input.legacy_warp_valid=false;
            v->input.pending.mouse_dx=v->input.pending.mouse_dy=0;
            v->input.legacy_dx=v->input.legacy_dy=0;
            v->input.mouse_x=v->input.mouse_y=0;
            v->input.rate_window_valid=false;
            v->input.rate_dx=v->input.rate_dy=0;
            win32_input_reset_split(&v->input);
        }
        else if (id==WAR_OPT_PDF_MOUSE) (void)war_host_apply_pdf_mouse(&v->options);
        else if (id==WAR_OPT_RATE_MOUSE) v->options.split_axes=false;
        else if (id==WAR_OPT_SPLIT_MOUSE) v->options.split_axes=!v->options.split_axes;
        else if (id>=WAR_OPT_SPLIT_WINDOW20 && id<=WAR_OPT_SPLIT_WINDOW75)
            v->options.split_window_ms=windows[id-WAR_OPT_SPLIT_WINDOW20];
        else if (id>=WAR_OPT_SPLIT_SPEED375 && id<=WAR_OPT_SPLIT_SPEED8000)
            v->options.split_full_speed=speeds[id-WAR_OPT_SPLIT_SPEED375];
        else if (id==WAR_OPT_BOOT_DIAGNOSTICS) v->hide_boot_diagnostics=!v->hide_boot_diagnostics;
        else if (id==WAR_OPT_OPERATOR_TEST) v->operator_polls=2;
        else if (id==WAR_OPT_LAN_SERVER_NO || id==WAR_OPT_LAN_SERVER_YES ||
                 (id>=WAR_OPT_LAN_GROUP_A && id<=WAR_OPT_LAN_GROUP_D)) {
            if (id==WAR_OPT_LAN_SERVER_NO || id==WAR_OPT_LAN_SERVER_YES)
                v->options.lan_server=id==WAR_OPT_LAN_SERVER_YES;
            else v->options.lan_group=id-WAR_OPT_LAN_GROUP_A;
            refresh_options(v,false);
            const bool saved=war_live_save_settings(v);
            SetWindowTextA(window,saved?"WAR-PC v" WAR_PC_VERSION " - LAN defaults saved":
                "WAR-PC v" WAR_PC_VERSION " - LAN settings changed; save failed");
            return 0;
        }
        else if (id==WAR_OPT_SAVE) {
            const bool saved=war_live_save_settings(v);
            SetWindowTextA(window,saved?"WAR-PC v" WAR_PC_VERSION " - settings saved":"WAR-PC v" WAR_PC_VERSION " - could not save local settings");
            return 0;
        } else return DefWindowProcA(window,msg,wp,lp);
        refresh_options(v,resize);
        if (id==WAR_OPT_INVERT_Y && *v->settings_path && !war_live_save_settings(v))
            SetWindowTextA(window,"WAR-PC v" WAR_PC_VERSION " - look setting changed; save failed");
        return 0;
    }
    case WM_SYSKEYDOWN:
        if (wp==VK_RETURN && ((uint64_t)lp&(1u<<29))) {
            return 0; /* Full-screen-only policy; Alt+Tab and Esc still work. */
        }
        return DefWindowProcA(window,msg,wp,lp);
    case WM_KEYDOWN:
        if (wp==VK_ESCAPE) {
            v->resume_after_menu=v->resume_after_resize=false;
            v->capture_requested=false;release_pointer(v,true);
            if (v->visible && !v->in_menu) PostMessageA(window,WM_SYSCOMMAND,SC_KEYMENU,0);
            return 0;
        }
        if (!v->in_menu) win32_input_key(&v->input,wp,true);
        return 0;
    case WM_KEYUP: win32_input_key(&v->input,wp,false); return 0;
    case WM_INPUT:
        update_pointer(v);
        if (!v->in_menu && (!v->visible || v->captured))
            win32_input_read_mouse(&v->input,(HRAWINPUT)lp);
        return DefWindowProcA(window,msg,wp,lp); /* Release foreground RAWINPUT. */
    case WM_MOUSEMOVE:
        update_pointer(v);
        if (!v->in_menu && (!v->visible || v->captured))
            win32_input_legacy_move(&v->input,(int16_t)LOWORD(lp),(int16_t)HIWORD(lp));
        return 0;
    case WM_SIZE: case WM_MOVE: case WM_DPICHANGED: case WM_DISPLAYCHANGE:
        update_pointer(v);return 0;
    case WM_CAPTURECHANGED:
        if ((HWND)lp!=window && v->captured) { v->capture_requested=false;release_pointer(v,false); }
        return 0;
    case WM_SETCURSOR:
        if (v->captured && LOWORD(lp)==HTCLIENT) { SetCursor(NULL);return TRUE; }
        return DefWindowProcA(window,msg,wp,lp);
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: {
        update_pointer(v);
        if (v->visible && !v->captured) {
            if (msg!=WM_LBUTTONDOWN || v->in_menu) return 0;
            v->capture_requested=true;update_pointer(v);
            if (v->captured) v->input.suppressed_buttons|=0x10u;
            return 0; /* Capture click is consumed, including its raw copy. */
        }
        if (v->visible && !v->captured) return 0;
        RAWMOUSE mouse={0};
        mouse.usButtonFlags = msg==WM_LBUTTONDOWN ? RI_MOUSE_LEFT_BUTTON_DOWN :
            msg==WM_LBUTTONUP ? RI_MOUSE_LEFT_BUTTON_UP :
            msg==WM_RBUTTONDOWN ? RI_MOUSE_RIGHT_BUTTON_DOWN : RI_MOUSE_RIGHT_BUTTON_UP;
        if (!v->in_menu) win32_input_mouse(&v->input,&mouse);
        return 0;
    }
    case WM_ERASEBKGND: return 1; /* WM_PAINT owns borders and complete image output. */
    case WM_PAINT: {
        uint64_t before=0,after=0;const bool measured=v->visible && pump_time(&before);
        const LRESULT result=paint_window(v,window);
        if(v->visible) {
            if(v->paint_calls<UINT64_MAX)++v->paint_calls;
            if(!measured || !pump_time(&after) || after<before)v->paint_timing_valid=false;
            else {
                const uint64_t duration=after-before;
                if(v->paint_ticks>UINT64_MAX-duration)v->paint_timing_valid=false;
                else v->paint_ticks+=duration;
                if(duration>v->paint_max_ticks)v->paint_max_ticks=duration;
            }
        }
        return result;
    }
    case WM_CLOSE: SetMenu(window,NULL); DestroyWindow(window); return 0;
    case WM_DESTROY: release_input(v); v->closed=true; v->window=NULL; return 0;
    default: return DefWindowProcA(window,msg,wp,lp);
    }
}

bool war_live_open(WarLiveView *v, bool visible)
{
    if (!v || active_view) return false;
    if(!war_precision_close(&live_pacing_wait))return false;
    memset(v,0,sizeof *v);
    v->options=war_host_defaults();v->visible=visible;v->initial_capture_pending=true;
    (void)win32_input_set_sensitivity(&v->input,1);
    (void)win32_input_set_gameplay_sensitivity(&v->input,1);
    win32_input_set_rate_mouse(&v->input,true);
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0) return false;
    v->display_frequency=(uint64_t)frequency.QuadPart;v->paint_timing_valid=true;
    if(visible) {
        if(!war_dpi_enter(&v->dpi)) { fputs("HOST physical DPI coordinates unavailable.\n",stderr);return false; }
        printf("HOST dpi-coordinate-mode per-monitor=%u thread-local=1\n",v->dpi.mode);
    }
    v->pump_period_ticks=(uint64_t)frequency.QuadPart/250u;
    if (!v->pump_period_ticks) v->pump_period_ticks=1;
    v->instance=GetModuleHandleA(NULL);
    WNDCLASSA type={0};
    type.lpfnWndProc=live_messages; type.hInstance=v->instance;
    type.hCursor=LoadCursor(NULL,IDC_ARROW); type.lpszClassName=window_class;
    if (!RegisterClassA(&type)) { (void)war_dpi_leave(&v->dpi);return false; }
    v->registered=true; active_view=v;
    v->menu=make_options();
    if (!v->menu) { war_live_close(v); return false; }
    HWND window=CreateWindowA(window_class,"WAR-PC v" WAR_PC_VERSION,WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,980,780,NULL,v->menu,v->instance,NULL);
    if (!window || !SetWindowTextA(window,"WAR-PC v" WAR_PC_VERSION) || !win32_input_register_mouse(window)) { war_live_close(v); return false; }
    refresh_options(v,true);
    if(v->closed) { war_live_close(v);return false; }
    const char *display=getenv("WAR_GPU_PRESENTER");
    /* Experimental and off by default. Never initializes a visible diagnostic
       window; a hidden fixture must explicitly request this option. */
    v->presenter_requested=display && !strcmp(display,"1");
    if(v->presenter_requested) {
        RECT client;
        if(GetClientRect(window,&client) && client.right>0 && client.bottom>0)
            v->presenter=war_presenter_open(window,client.right,client.bottom);
        printf("HOST display-GPU requested=1 active=%u experimental=1 original-renderer-unchanged=1\n",v->presenter!=NULL);
    }
    if (visible) ShowWindow(window,SW_SHOW);
    return true;
}

void war_live_note_game_frames(WarLiveView *v,bool seen)
{
    if (!v || active_view!=v || !seen || v->original_game_frames_seen) return;
    v->original_game_frames_seen=true;
    if (v->window) InvalidateRect(v->window,NULL,FALSE);
}

void war_live_note_guest_progress(WarLiveView *v,uint64_t instructions)
{
    if(!v || active_view!=v)return;
    v->guest_instructions=instructions;v->guest_progress_valid=true;
}

static bool pump_time(uint64_t *now)
{
    LARGE_INTEGER ticks;
    if (!QueryPerformanceCounter(&ticks) || ticks.QuadPart<0) return false;
    *now=(uint64_t)ticks.QuadPart;
    return true;
}

bool war_live_pace(WarLiveView *v,uint64_t instructions)
{
    if (!v || active_view!=v || !v->visible || !v->display_frequency) return false;
    uint64_t now;
    if (!pump_time(&now)) return false;
    if (!v->pace_start_tick) v->pace_start_tick=now;
    uint64_t deadline;
    if(!war_precision_deadline(v->pace_start_tick,instructions,v->display_frequency,&deadline))return false;
    while (!v->closed && now<deadline) {
        /* Keep input, close and menu actions responsive while waiting. */
        war_live_pump(v);
        if (!pump_time(&now)) return false;
        if (now>=deadline) break;
        const uint64_t phase_wait=war_phase_enter(WPA_SLEEP);
        const bool phase_accepted=war_precision_step(&live_pacing_wait,deadline-now,v->display_frequency);
        war_phase_leave(WPA_SLEEP,phase_wait);if(!phase_accepted)return false;
    }
    return true;
}

void war_live_pump_periodic(WarLiveView *v)
{
    if (!v || active_view!=v) return;
    uint64_t now;
    /* Counter failure falls back to immediate delivery; never lose input. */
    if (!pump_time(&now) || now>=v->pump_next_tick) war_live_pump(v);
}

static void war_live_pump_phase_body(WarLiveView *v)
{
    if (!v || active_view!=v) return;
    uint64_t now;
    /* Both nonnegative QPC values and period <= INT64_MAX/250 fit this sum. */
    v->pump_next_tick=pump_time(&now) ? now+v->pump_period_ticks : 0;
    MSG message;
    for (unsigned i=0;i<256 && PeekMessageA(&message,NULL,0,0,PM_REMOVE);++i) {
        if (message.message==WM_QUIT) { release_input(v); v->closed=true; break; }
        TranslateMessage(&message); DispatchMessageA(&message);
    }
    update_pointer_periodic(v);
}

void war_live_pump(WarLiveView *v)
{
    const uint64_t token=war_phase_enter(WPA_PUMP);
    war_live_pump_phase_body(v);war_phase_leave(WPA_PUMP,token);
}
WarLiveSample war_live_sample(WarLiveView *v)
{
    WarLiveSample out={ {UINT16_MAX,128,128,UINT16_MAX},UINT16_MAX };
    if (!v || active_view!=v) return out;
    /* A raw-message burst can delay WM_KILLFOCUS. Never expose held controls
       after the visible window loses foreground ownership. Clear once here;
       a later focus event and inside click still govern reacquisition. */
    if (v->visible && GetForegroundWindow()!=v->window) {
        release_input(v);return out;
    }
    update_pointer_periodic(v);
    if (v->closed || v->in_menu || !v->input.focused) return out;
    out.player1=win32_input_sample(&v->input);
    if(v->operator_polls) {
        out.player1.system&=(uint16_t)~0x0010u;
        --v->operator_polls;
    }
    out.system=out.player1.system;
    return out;
}

static bool war_live_present_phase_body(WarLiveView *v, const uint16_t *pixels, size_t available_words,
                      unsigned width, unsigned height, unsigned stride,const WarScanout *scanout)
{
    if (!v || active_view!=v || !v->window || !pixels || !width || !height ||
        width>1024 || height>1024 || stride<width ||
        (uint64_t)(height-1)*stride+width>available_words || (scanout && !scanout->ready)) return false;
    bool gpu_frame=false;
    if(v->presenter) {
        const WarPresentResult result=war_presenter_submit(v->presenter,pixels,available_words,width,height,stride,scanout);
        if(result==WAR_PRESENT_BUSY)return true; /* Preserve original guest progress. */
        if(result==WAR_PRESENT_OK) {
            if(v->bitmap){DeleteObject(v->bitmap);v->bitmap=NULL;v->bitmap_bits=NULL;}
            v->width=width;v->height=height;v->presenter_frame=true;gpu_frame=true;
        } else {
            war_presenter_report(v->presenter);war_presenter_close(v->presenter);v->presenter=NULL;
            v->presenter_frame=false;
        }
    }
    if(!gpu_frame) {
    if (!v->bitmap || v->width!=width || v->height!=height) {
        const size_t row=(size_t)width*4;
        BITMAPINFO info={0};
        info.bmiHeader.biSize=sizeof info.bmiHeader; info.bmiHeader.biWidth=(LONG)width;
        info.bmiHeader.biHeight=-(LONG)height; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void *bits=NULL;
        HBITMAP bitmap=CreateDIBSection(NULL,(const BITMAPINFO *)&info,DIB_RGB_COLORS,&bits,NULL,0);
        if (!bitmap || !bits) { if (bitmap) DeleteObject(bitmap); return false; }
        memset(bits,0,row*height);
        if (v->bitmap) DeleteObject(v->bitmap);
        v->bitmap=bitmap; v->bitmap_bits=bits; v->width=width; v->height=height; v->bitmap_stride=row;
    }
    for (unsigned y=0;y<height;++y) {
        uint32_t *row=(uint32_t *)(v->bitmap_bits+(size_t)y*v->bitmap_stride);
        for (unsigned x=0;x<width;++x) {
            const uint16_t raw=pixels[(size_t)y*stride+x];
            row[x]=scanout ? scanout->pens[raw] : war_scanout_raw(raw);
        }
    }
    }
    ++v->display_frames;
    war_phase_present();
    uint64_t tick;
    if (pump_time(&tick)) {
        if (v->display_frames==1) {
            v->display_first_tick=v->display_last_tick=v->display_last_raw_tick=tick;
            v->display_last_guest_instructions=v->guest_instructions;
        }
        const uint64_t elapsed=tick-v->display_last_tick,frames=v->display_frames-v->display_last_frames;
        if (elapsed>=v->display_frequency && frames<=UINT64_MAX/v->display_frequency) {
            char title[112];uint32_t speed=0;
            const unsigned long long fps=(unsigned long long)(frames*v->display_frequency/elapsed);
            const bool valid=tick>=v->display_last_tick && v->guest_progress_valid &&
                v->guest_instructions>=v->display_last_guest_instructions &&
                war_guest_speed_tenths(v->guest_instructions-v->display_last_guest_instructions,
                    elapsed,v->display_frequency,&speed);
            if(valid)snprintf(title,sizeof title,"WAR-PC v" WAR_PC_VERSION " - %llu FPS - Guest %u.%u%%",
                fps,speed/10u,speed%10u);
            else snprintf(title,sizeof title,"WAR-PC v" WAR_PC_VERSION " - %llu FPS - Guest --",fps);
            if (v->visible) SetWindowTextA(v->window,title);
            /* Full-screen has no caption: update the existing disabled version
               item, preserving the original game pixels and menu structure. */
            if(v->menu && ModifyMenuA(v->menu,1,MF_BYPOSITION|MF_STRING|MF_GRAYED,0,title))
                DrawMenuBar(v->window);
            /* One bounded record per title window. It explains short slow
               intervals that an end-of-run average conceals. No DSP stepping,
               audio API calls, frame/PCM captures or per-input logging here. */
            if(v->visible && v->live_window_reports<4096) {
                ++v->live_window_reports;
                fprintf(stdout,"HOST live-cost index=%u tick=%llu frequency=%llu elapsed-wall=%llu paused-total=%llu pause-events=%u paint-valid=%u paint-calls=%llu paint-ticks=%llu paint-max=%llu audio-valid=%u audio-calls=%llu audio-ticks=%llu audio-max=%llu\n",
                    v->live_window_reports,(unsigned long long)tick,(unsigned long long)v->display_frequency,
                    (unsigned long long)(tick>=v->display_last_raw_tick?tick-v->display_last_raw_tick:0),
                    (unsigned long long)v->host_paused_ticks,v->host_pause_events,v->paint_timing_valid,
                    (unsigned long long)v->paint_calls,(unsigned long long)v->paint_ticks,(unsigned long long)v->paint_max_ticks,
                    v->audio.submit_timing_valid,(unsigned long long)v->audio.submit_calls,
                    (unsigned long long)v->audio.submit_ticks,(unsigned long long)v->audio.submit_max_ticks);
                fprintf(stdout,"HOST live-window index=%u tick=%llu frequency=%llu elapsed=%llu instructions=%llu guest-delta=%llu speed-valid=%u guest-tenths=%u fps=%llu gameplay=%u captured=%u capture-failures=%llu pointer-checks=%llu pointer-cached=%llu cursor-outside=%llu cursor-repairs=%llu cursor-unconfirmed=%llu audio-submitted=%llu audio-dropped=%llu audio-underruns=%llu audio-restarts=%llu audio-rate=%u audio-failed=%u\n",
                    v->live_window_reports,(unsigned long long)tick,(unsigned long long)v->display_frequency,
                    (unsigned long long)elapsed,(unsigned long long)v->guest_instructions,
                    (unsigned long long)(v->guest_instructions>=v->display_last_guest_instructions?
                        v->guest_instructions-v->display_last_guest_instructions:0),valid,speed,
                    fps,v->gameplay_allowed,v->captured,(unsigned long long)v->capture_failures,
                    (unsigned long long)v->pointer_checks,(unsigned long long)v->pointer_cached_checks,
                    (unsigned long long)v->cursor_outside,(unsigned long long)v->cursor_repairs,
                    (unsigned long long)v->cursor_unconfirmed,(unsigned long long)v->audio.submitted_frames,
                    (unsigned long long)v->audio.dropped_frames,(unsigned long long)v->audio.underruns,
                    (unsigned long long)v->audio.restarts,v->audio.rate,v->audio.failed);
            }
            v->display_last_tick=v->display_last_raw_tick=tick;v->display_last_frames=v->display_frames;
            v->display_last_guest_instructions=v->guest_instructions;
        }
    }
    InvalidateRect(v->window,NULL,FALSE);
    return true;
}

bool war_live_present(WarLiveView *v, const uint16_t *pixels, size_t available_words,
                      unsigned width, unsigned height, unsigned stride,const WarScanout *scanout)
{
    const uint64_t token=war_phase_enter(WPA_PRESENT);
    const bool accepted=war_live_present_phase_body(v,pixels,available_words,width,height,stride,scanout);
    war_phase_leave(WPA_PRESENT,token);return accepted;
}
void war_live_close(WarLiveView *v)
{
    if (!v || active_view!=v) return;
    release_pointer(v,false);
    if(v->visible && live_pacing_wait.tried)
        printf("HOST live-pacing private-timer=%u failed=%u timeouts=%llu last-wait=%08lx last-error=%lu\n",
            live_pacing_wait.available,live_pacing_wait.failed,(unsigned long long)live_pacing_wait.timeouts,
            (unsigned long)live_pacing_wait.last_wait,(unsigned long)live_pacing_wait.last_error);
    if(!war_precision_close(&live_pacing_wait))fputs("HOST pacing cleanup failed.\n",stderr);
    if (!war_audio_close(&v->audio)) fputs("HOST audio cleanup failed; buffers retained until process exit.\n",stderr);
    if(v->presenter) {
        war_presenter_report(v->presenter);war_presenter_close(v->presenter);v->presenter=NULL;
    }
    /* Detach explicitly so menu ownership is unambiguous at destruction. */
    if (v->window) SetMenu(v->window,NULL);
    if (v->window) DestroyWindow(v->window);
    if (v->menu) DestroyMenu(v->menu);
    v->menu=NULL;
    if (v->bitmap) DeleteObject(v->bitmap);
    v->bitmap=NULL; v->bitmap_bits=NULL;
    if (v->registered) UnregisterClassA(window_class,v->instance);
    v->registered=false; v->closed=true;
    if(!war_dpi_leave(&v->dpi))fputs("HOST thread DPI restore failed.\n",stderr);
    active_view=NULL;
}
