/* Deliberate character directions; no window, cursor mutation or game-state edits. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "win32_input.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void seed753(Win32Input *p)
{
 memset(p,0,sizeof *p);win32_input_set_focus(p,true);
 assert(win32_input_set_sensitivity(p,4));assert(win32_input_set_divisors(p,8,32));
 win32_input_set_character_selection(p,true);
}
static void motion753(Win32Input *p,int x,int y)
{RAWMOUSE m={0};m.lLastX=x;m.lLastY=y;win32_input_mouse(p,&m);}
static int basic753(void)
{
 for(unsigned negative=0;negative<2;++negative){
  Win32Input p;seed753(&p);motion753(&p,0,negative?-64:64);
  unsigned expected=negative?0:255;
  for(unsigned i=0;i<5;++i){
   CabinetInput s=win32_input_sample_at(&p,1000+i*17);
   if(s.y!=(i<2?expected:128) || s.x!=128 || s.digital!=UINT16_MAX){
    fprintf(stderr,"REPRO character mouse direction=%u poll=%u x=%u y=%u\n",negative,i,s.x,s.y);return 1;
   }
  }
  for(unsigned i=0;i<1000;++i){CabinetInput s=win32_input_sample_at(&p,1100+i);assert(s.x==128 && s.y==128);}
 }
 puts("PASS753 one deliberate vertical gesture: two original direction polls then stable neutral, both directions");return 0;
}
static void bounds753(void)
{
 Win32Input p;seed753(&p);
 for(unsigned i=0;i<63;++i){motion753(&p,0,1);assert(win32_input_sample_at(&p,1000+i).y==128);}
 motion753(&p,0,1);assert(win32_input_sample_at(&p,1063).y==255);
 for(unsigned i=1;i<=10;++i){motion753(&p,INT32_MAX,INT32_MAX);CabinetInput s=win32_input_sample_at(&p,1063+i*17);assert(s.y==(i==1?255:128));}
 assert(win32_input_sample_at(&p,1313).y==128); /* Discarded overshoot cannot emerge after idle. */
 motion753(&p,0,64);assert(win32_input_sample_at(&p,1313).y==255);
 assert(win32_input_sample_at(&p,1314).y==255);
 assert(win32_input_sample_at(&p,1563).y==128); /* Still owes first neutral poll despite elapsed cooldown. */
 motion753(&p,0,-64);assert(win32_input_sample_at(&p,1564).y==128); /* Second neutral poll. */
 motion753(&p,0,-64);assert(win32_input_sample_at(&p,1565).y==0);
 win32_input_sample_at(&p,1566);win32_input_sample_at(&p,1567);win32_input_sample_at(&p,1568);
 assert(win32_input_sample_at(&p,1000).y==128); /* Backward host time creates no selection. */
 win32_input_set_focus(&p,false);motion753(&p,0,INT32_MIN);assert(win32_input_sample_at(&p,2000).y==128);
 seed753(&p);motion753(&p,0,32);assert(win32_input_sample_at(&p,3000).y==128);
 motion753(&p,0,-32);assert(win32_input_sample_at(&p,3001).y==128);
 motion753(&p,0,-32);assert(win32_input_sample_at(&p,3002).y==0);
 puts("PASS753 threshold, no queued overshoot,250ms cooldown, two mandatory neutral polls, reversal, extreme deltas and focus/clock release");
}
static void keyboard753(void)
{
 Win32Input p;seed753(&p);win32_input_key(&p,VK_CONTROL,true);win32_input_key(&p,VK_CONTROL,false);
 for(unsigned i=0;i<2;++i){CabinetInput s=win32_input_sample_at(&p,1000+i*17);assert(s.y==255 && s.digital==0xff7f);}
 assert(win32_input_sample_at(&p,1034).y==128);
 win32_input_key(&p,'1',true);win32_input_key(&p,'1',false);win32_input_key(&p,'2',true);win32_input_key(&p,'2',false);
 for(unsigned i=0;i<2;++i)assert(win32_input_sample_at(&p,1040+i).system==0xfffa);
 assert(win32_input_sample_at(&p,1042).system==UINT16_MAX);
 win32_input_key(&p,VK_LEFT,true);motion753(&p,0,9999);assert(win32_input_sample_at(&p,1050).y==0);
 win32_input_key(&p,VK_LEFT,false);assert(win32_input_sample_at(&p,1067).y==0);
 assert(win32_input_sample_at(&p,1084).y==128);
 win32_input_set_character_selection(&p,false);win32_input_set_character_selection(&p,true);
 assert(win32_input_sample_at(&p,2000).y==128);
 motion753(&p,128,0);assert(win32_input_sample_at(&p,2001).x==255);
 assert(win32_input_sample_at(&p,2018).x==255);assert(win32_input_sample_at(&p,2035).x==128);
 seed753(&p);motion753(&p,9999,64);CabinetInput s=win32_input_sample_at(&p,3000);assert(s.x==128 && s.y==255);
 seed753(&p);win32_input_set_invert_y(&p,true);motion753(&p,0,64);assert(win32_input_sample_at(&p,4000).y==255);
 RAWMOUSE fire={0};fire.usButtonFlags=RI_MOUSE_LEFT_BUTTON_DOWN;win32_input_mouse(&p,&fire);assert(!(win32_input_sample_at(&p,4017).digital&0x10));
 puts("PASS753 original Ctrl/arrows/variants, primary-row priority,1 coin/2 Start/fire, menu inversion independence and mode reset");
}
int main(int argc,char **argv)
{
 if(argc!=2)return 2;
 if(!strcmp(argv[1],"basic"))return basic753();
 if(!strcmp(argv[1],"bounds"))bounds753();
 else if(!strcmp(argv[1],"keyboard"))keyboard753();else return 2;
 return 0;
}
