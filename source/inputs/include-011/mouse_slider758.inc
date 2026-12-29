/* Included after the existing host-pause functions; no WarLiveView ABI change. */
#include <commctrl.h>
#include "mouse_slider758.h"
enum { WAR_SLIDER_CONTROL758=5100,WAR_SLIDER_LABEL758,WAR_SLIDER_HINT758 };
typedef struct { WarLiveView *view; HWND slider,label,hint; bool dirty; } WarMouseDialog758;
typedef struct { DLGTEMPLATE dialog; WORD menu,window_class; WCHAR title[32]; } WarMouseTemplate758;
_Static_assert(offsetof(WarMouseTemplate758,title)==sizeof(DLGTEMPLATE)+4,"Dialog template wire layout");
static const WarMouseTemplate758 mouse_template758={
    .dialog={.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER,
             .cdit=0,.cx=260,.cy=105},.title=L"Mouse sensitivity"};

bool war_live_mouse_sensitivity_set(WarLiveView *v,unsigned percent)
{
    unsigned speed;
    if(!v || active_view!=v || v->closed || !mouse_speed758(percent,&speed))return false;
    if(!win32_input_set_split_tuning(&v->input,v->options.split_window_ms,speed))return false;
    v->options.split_full_speed=speed;
    refresh_options(v,false);return !v->closed;
}
static void mouse_label758(WarMouseDialog758 *s)
{
    char label[96];
    int n=snprintf(label,sizeof label,"Horizontal sensitivity: %u%%",mouse_percent758(s->view->options.split_full_speed));
    if(n>0 && (size_t)n<sizeof label)SetWindowTextA(s->label,label);
}
static bool mouse_save758(WarMouseDialog758 *s)
{
    if(!s->dirty)return true;
    if(!*s->view->settings_path || !war_live_save_settings(s->view)) {
        SetWindowTextA(s->hint,"Setting applied; could not save it.");return false;
    }
    s->dirty=false;SetWindowTextA(s->hint,"Sensitivity saved.");return true;
}
static INT_PTR CALLBACK mouse_dialog758(HWND dialog,UINT message,WPARAM wp,LPARAM lp)
{
    WarMouseDialog758 *s=(WarMouseDialog758 *)GetWindowLongPtrW(dialog,DWLP_USER);
    if(message==WM_INITDIALOG) {
        s=(WarMouseDialog758 *)lp;
        if(!s || s->view!=active_view || s->view->closed)return FALSE;
        SetWindowLongPtrW(dialog,DWLP_USER,(LONG_PTR)s);
        const INITCOMMONCONTROLSEX controls={sizeof controls,ICC_BAR_CLASSES};
        if(!InitCommonControlsEx(&controls)){EndDialog(dialog,-1);return FALSE;}
        RECT rect;if(!GetClientRect(dialog,&rect)){EndDialog(dialog,-1);return FALSE;}
        const int width=rect.right-rect.left;
        s->label=CreateWindowExA(0,"STATIC","",WS_CHILD|WS_VISIBLE,14,12,width-28,24,
            dialog,(HMENU)(INT_PTR)WAR_SLIDER_LABEL758,s->view->instance,NULL);
        s->slider=CreateWindowExA(0,TRACKBAR_CLASSA,"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|TBS_HORZ|TBS_AUTOTICKS,
            14,38,width-28,38,dialog,(HMENU)(INT_PTR)WAR_SLIDER_CONTROL758,s->view->instance,NULL);
        s->hint=CreateWindowExA(0,"STATIC","Lower values turn more slowly.",WS_CHILD|WS_VISIBLE,
            14,81,width-28,24,dialog,(HMENU)(INT_PTR)WAR_SLIDER_HINT758,s->view->instance,NULL);
        HWND close=CreateWindowExA(0,"BUTTON","Done",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,
            width-94,116,80,27,dialog,(HMENU)(INT_PTR)IDOK,s->view->instance,NULL);
        if(!s->label || !s->slider || !s->hint || !close){EndDialog(dialog,-1);return FALSE;}
        SendMessageA(s->slider,TBM_SETRANGE,TRUE,MAKELPARAM(WAR_MOUSE_PERCENT_MIN758,WAR_MOUSE_PERCENT_MAX758));
        SendMessageA(s->slider,TBM_SETTICFREQ,25,0);
        SendMessageA(s->slider,TBM_SETPOS,TRUE,mouse_percent758(s->view->options.split_full_speed));
        mouse_label758(s);
        if(!s->view->options.split_axes) {
            EnableWindow(s->slider,FALSE);
            SetWindowTextA(s->hint,"Enable split-axis mouse aim to use this slider.");
        }
        SetFocus(s->slider);return FALSE;
    }
    if(!s || s->view!=active_view || s->view->closed)return FALSE;
    if(message==WM_HSCROLL && (HWND)lp==s->slider) {
        LRESULT position=SendMessageA(s->slider,TBM_GETPOS,0,0);
        if(position>=WAR_MOUSE_PERCENT_MIN758 && position<=WAR_MOUSE_PERCENT_MAX758 &&
           s->view->options.split_axes && war_live_mouse_sensitivity_set(s->view,(unsigned)position)) {
            s->dirty=true;mouse_label758(s);
            if(LOWORD(wp)==TB_ENDTRACK)(void)mouse_save758(s);
        }
        return TRUE;
    }
    if(message==WM_CLOSE || (message==WM_COMMAND && !HIWORD(wp) &&
       (LOWORD(wp)==IDOK || LOWORD(wp)==IDCANCEL))) {
        bool saved=mouse_save758(s);
        if(!saved)SetWindowTextA(s->view->window,"WAR-PC v" WAR_PC_VERSION " - sensitivity changed; save failed");
        EndDialog(dialog,IDOK);return TRUE;
    }
    if(message==WM_DESTROY)SetWindowLongPtrW(dialog,DWLP_USER,0);
    return FALSE;
}
static void show_mouse_slider758(WarLiveView *v)
{
    if(!v || !v->visible || v->closed)return;
    const bool menu=v->in_menu,capture=v->capture_requested;
    begin_host_pause(v,4u);v->in_menu=true;v->capture_requested=false;
    release_pointer(v,false);win32_input_set_focus(&v->input,false);
    WarMouseDialog758 state={.view=v};
    INT_PTR result=DialogBoxIndirectParamW(v->instance,&mouse_template758.dialog,v->window,
        mouse_dialog758,(LPARAM)&state);
    v->in_menu=menu;win32_input_set_focus(&v->input,!menu && GetFocus()==v->window);
    v->capture_requested=capture && !menu && GetForegroundWindow()==v->window;
    end_host_pause(v,4u);update_pointer(v);
    if(result==-1)SetWindowTextA(v->window,"WAR-PC v" WAR_PC_VERSION " - could not open sensitivity settings");
}
