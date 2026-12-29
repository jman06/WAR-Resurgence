#ifdef NDEBUG
#undef NDEBUG
#endif
#include "win32_input.h"
#include "look_profile.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void seed(Win32Input *input)
{
    memset(input,0,sizeof *input);win32_input_set_focus(input,true);win32_input_set_positional_mouse(input,true);
    win32_input_set_rate_mouse(input,true);win32_input_set_split_axes(input,true);
    assert(win32_input_set_divisors(input,4,32));assert(win32_input_set_split_tuning(input,55,500));
}
int main(void)
{
    Win32Input input;seed(&input);RAWMOUSE motion={0};motion.lLastY=-129;win32_input_mouse(&input,&motion);
    CabinetInput first=win32_input_sample_at(&input,1000);int pitch=input.mouse_y;int64_t fraction=input.gameplay_y_remainder;
    assert(pitch>0);assert(win32_input_set_split_tuning(&input,55,1471));
    CabinetInput next=win32_input_sample_at(&input,1016);
    if(next.y!=first.y || input.mouse_y!=pitch || input.gameplay_y_remainder!=fraction) {
        fprintf(stderr,"REPRO759 X sensitivity change resets pitch on next poll:adc%u->%u,pitch%d->%d\n",first.y,next.y,pitch,input.mouse_y);return 1;
    }
    assert(win32_input_set_split_tuning(&input,75,1471));assert(win32_input_sample_at(&input,1032).y==first.y);
    motion.lLastY=257;win32_input_mouse(&input,&motion);next=win32_input_sample_at(&input,1048);
    assert(input.mouse_y<0 && next.y<128);unsigned held=next.y;
    assert(win32_input_sample_at(&input,1064).y==held);
    for(unsigned invert=0;invert<2;++invert) {
        win32_input_set_invert_y(&input,invert!=0);
        const unsigned prior=win32_input_sample_at(&input,1100+invert*100).y;
        win32_input_key(&input,VK_DOWN,true);next=win32_input_sample_at(&input,1110+invert*100);
        assert(next.y==war_look_encode_pitch(-118,invert!=0,true));
        win32_input_key(&input,VK_UP,true);assert(win32_input_sample_at(&input,1120+invert*100).y==128);
        win32_input_key(&input,VK_DOWN,false);assert(win32_input_sample_at(&input,1130+invert*100).y==war_look_encode_pitch(117,invert!=0,true));
        win32_input_key(&input,VK_UP,false);assert(win32_input_sample_at(&input,1140+invert*100).y==prior);
    }
    win32_input_key(&input,VK_DOWN,true);win32_input_set_focus(&input,false);assert(win32_input_sample_at(&input,1400).y==128);
    seed(&input);motion.lLastY=-160;win32_input_mouse(&input,&motion);assert(win32_input_sample_at(&input,2000).y>128);
    assert(win32_input_sample_at(&input,1999).y==128);
    puts("PASS759 next-poll pitch/fraction preserved across X sensitivity/smoothing,down reversal,hold,Up/Down original ADC diagnostics,inversion,release/focus and clock rewind");
    return 0;
}
