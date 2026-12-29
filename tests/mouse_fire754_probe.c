/* Repeated stationary firing must not generate look, including late echoes. */
#define main original_echo754_main
#include "mouse_echo754_probe.c"
#undef main
static int stationary_fire754(unsigned transport)
{
    Win32Input input;host_ms754=1000;seed754(&input);
    win32_input_note_warp(&input,500,400,500,400);
    absolute754(&input,500,400);win32_input_legacy_move(&input,500,400);
    absolute754(&input,700,400);win32_input_legacy_move(&input,700,400);
    assert(win32_input_sample_at(&input,1016).x>128);
    host_ms754=1100;assert(win32_input_sample_at(&input,host_ms754).x==128);
    for(unsigned click=0;click<32;++click)for(unsigned down=0;down<2;++down) {
        host_ms754+=16;
        RAWMOUSE button={0};button.usFlags=MOUSE_MOVE_ABSOLUTE;
        button.lLastX=(LONG)(((uint64_t)700*65535+999)/1000);
        button.lLastY=(LONG)(((uint64_t)400*65535+799)/800);
        button.usButtonFlags=down?RI_MOUSE_LEFT_BUTTON_UP:RI_MOUSE_LEFT_BUTTON_DOWN;
        win32_input_mouse(&input,&button);
        /* Same acquiring warp's duplicate, arriving alongside a button event. */
        if(transport!=1)absolute754(&input,500,400);
        if(transport!=0)win32_input_legacy_move(&input,500,400);
        CabinetInput sample=win32_input_sample_at(&input,host_ms754);
        if(sample.x!=128 || sample.y!=128) {
            fprintf(stderr,"REPRO754 stationary fire with late echo transport=%u click=%u down=%u x=%u y=%u\n",
                transport,click,down,sample.x,sample.y);return 1;
        }
        /* Original pulse extends a short press through two input polls. */
        if(!down)assert(!(sample.digital&16));
        else {
            (void)win32_input_sample_at(&input,host_ms754+1);
            sample=win32_input_sample_at(&input,host_ms754+2);
            assert(sample.digital&16);
        }
    }
    return 0;
}
int main(int argc,char **argv)
{
    assert(argc==2);
    if(!strcmp(argv[1],"raw"))return stationary_fire754(0);
    if(!strcmp(argv[1],"legacy"))return stationary_fire754(1);
    if(!strcmp(argv[1],"both"))return stationary_fire754(2);
    if(!strcmp(argv[1],"all")) {
        for(unsigned transport=0;transport<3;++transport)assert(stationary_fire754(transport)==0);
        puts("PASS754 96 stationary clicks with raw/legacy/mixed delayed echoes: no yaw/pitch and original fire press/release pulses");
        return 0;
    }
    return 2;
}
