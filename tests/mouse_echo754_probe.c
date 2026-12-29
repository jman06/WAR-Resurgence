/* Delayed echo reproduction: original host path, no window or pointer mutation. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "win32_input.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint64_t host_ms754=1000;
static int metrics754(int which)
{
    switch(which) {
    case SM_CXSCREEN:case SM_CXVIRTUALSCREEN:return 1000;
    case SM_CYSCREEN:case SM_CYVIRTUALSCREEN:return 800;
    case SM_XVIRTUALSCREEN:case SM_YVIRTUALSCREEN:return 0;
    default:assert(false);return 0;
    }
}
static BOOL counter754(LARGE_INTEGER *p){p->QuadPart=(LONGLONG)host_ms754;return TRUE;}
static BOOL frequency754(LARGE_INTEGER *p){p->QuadPart=1000;return TRUE;}
#define GetSystemMetrics metrics754
#define QueryPerformanceCounter counter754
#define QueryPerformanceFrequency frequency754
#include "win32_input.c"
static void absolute754(Win32Input *input,unsigned x,unsigned y)
{
    RAWMOUSE mouse={0};mouse.usFlags=MOUSE_MOVE_ABSOLUTE;
    mouse.lLastX=(LONG)(((uint64_t)x*65535+999)/1000);
    mouse.lLastY=(LONG)(((uint64_t)y*65535+799)/800);
    win32_input_mouse(input,&mouse);
}
static void seed754(Win32Input *input)
{
    memset(input,0,sizeof *input);win32_input_set_focus(input,true);
    input->absolute_recenter=true;
    assert(win32_input_set_divisors(input,4,32));
    assert(win32_input_set_gameplay_sensitivity(input,1));
    win32_input_set_positional_mouse(input,true);win32_input_set_rate_mouse(input,true);
    win32_input_set_split_axes(input,true);assert(win32_input_set_split_tuning(input,55,375));
    absolute754(input,450,400);win32_input_legacy_move(input,450,400);
}
static int delayed754(unsigned transport,unsigned reverse)
{
    Win32Input input;host_ms754=1000;seed754(&input);
    win32_input_note_warp(&input,500,400,500,400);
    if(transport!=1)absolute754(&input,500,400);
    if(transport!=0)win32_input_legacy_move(&input,500,400);
    const unsigned real=reverse?300:700;
    host_ms754=1016;
    if(transport!=1)absolute754(&input,real,400);
    if(transport!=0)win32_input_legacy_move(&input,real,400);
    CabinetInput first=win32_input_sample_at(&input,host_ms754);
    assert(reverse?first.x<128:first.x>128);
    host_ms754=1032;
    /* A duplicate center arrives after actual motion consumed the pending warp. */
    if(transport!=1)absolute754(&input,500,400);
    if(transport!=0)win32_input_legacy_move(&input,500,400);
    CabinetInput next=win32_input_sample_at(&input,host_ms754);
    if(reverse?next.x>128:next.x<128) {
        fprintf(stderr,"REPRO754 delayed center transport=%u reverse=%u adc-x=%u then%u\n",
                transport,reverse,first.x,next.x);return 1;
    }
    assert(input.pending.mouse_dx==0);
    const unsigned onward=reverse?290:710;
    host_ms754=1048;
    if(transport!=1)absolute754(&input,onward,400);
    if(transport!=0)win32_input_legacy_move(&input,onward,400);
    CabinetInput continued=win32_input_sample_at(&input,host_ms754);
    assert(reverse?continued.x<128:continued.x>128);
    assert(win32_input_sample_at(&input,1104).x==128);
    return 0;
}
static void crossing754(void)
{
    Win32Input input;host_ms754=2000;seed754(&input);
    win32_input_note_warp(&input,500,400,500,400);absolute754(&input,500,400);
    absolute754(&input,510,400);assert(input.pending.mouse_dx==10);
    input.pending.mouse_dx=0;
    absolute754(&input,490,400);assert(input.pending.mouse_dx==-20);
    input.pending.mouse_dx=0;
    absolute754(&input,530,400);assert(input.pending.mouse_dx==40);
    input.pending.mouse_dx=0;
    absolute754(&input,500,400);assert(input.pending.mouse_dx==0);
    absolute754(&input,540,400);assert(input.pending.mouse_dx==10);
    win32_input_set_focus(&input,false);
    assert(win32_input_sample_at(&input,2001).x==128);
    win32_input_set_focus(&input,true);absolute754(&input,500,400);
    absolute754(&input,510,400);assert(input.pending.mouse_dx==10);
}
int main(int argc,char **argv)
{
    assert(argc==2);
    if(!strcmp(argv[1],"raw"))return delayed754(0,0);
    if(!strcmp(argv[1],"legacy"))return delayed754(1,0);
    if(!strcmp(argv[1],"both"))return delayed754(2,0);
    if(!strcmp(argv[1],"all")) {
        for(unsigned transport=0;transport<3;++transport)
            for(unsigned reverse=0;reverse<2;++reverse)assert(delayed754(transport,reverse)==0);
        crossing754();
        puts("PASS754 delayed raw/legacy/mixed echoes, both directions, real center crossing/reversal, expiry and focus reset");
        return 0;
    }
    assert(false);return 2;
}
