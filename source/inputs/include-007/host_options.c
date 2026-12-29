#include "host_options.h"
#include <stdio.h>
#include <string.h>

WarHostOptions war_host_defaults(void)
{
    return (WarHostOptions){.width=960,.volume=75,.mouse_divisor=16,
        .menu_mouse_divisor=4,.look=war_look_defaults(),
        .split_window_ms=20,.split_full_speed=2000};
}
bool war_host_apply_pdf_mouse(WarHostOptions *o)
{
    if (!war_host_valid(o)) return false;
    o->split_axes=true;o->split_window_ms=55;o->split_full_speed=375;
    o->mouse_divisor=16;
    return true;
}
bool war_host_valid(const WarHostOptions *o)
{
    return o && o->aspect<=1 && (o->width==640 || o->width==960 ||
        o->width==1280 || o->width==1920 || o->width==2560 || o->width==3840) && o->volume<=100 &&
        o->mouse_divisor>=1 && o->mouse_divisor<=1024 &&
        o->menu_mouse_divisor>=1 && o->menu_mouse_divisor<=1024 && o->lan_group<=3 &&
        o->split_window_ms>=1 && o->split_window_ms<=100 &&
        o->split_full_speed>=1 && o->split_full_speed<=16000 &&
        war_look_profile_valid(&o->look);
}
bool war_host_decode(WarHostOptions *out,const char *text,size_t bytes)
{
    if (!out || !text || !bytes || bytes>=WAR_HOST_SETTINGS_CAPACITY || memchr(text,0,bytes)) return false;
    /* Ordered, bounded ASCII profile. Legacy versions migrate one inversion value. */
    static const char *keys[]={"version=","aspect=","width=","volume=","muted=",
        "fullscreen=","mouse_divisor=","menu_mouse_divisor=","inverted_y=",
        "lan_server=","lan_group=","absolute_recenter=","look.preset=",
        "look.seen_presets=","look.invert_y_explicit=",
        "mouse.split_axes=","mouse.split_window_ms=","mouse.split_full_speed=",
        "video.smooth_upscale="};
    unsigned values[19]={0},fields=5;size_t pos=0;
    for (unsigned k=0;k<fields;++k) {
        const char *key=k==8 && values[0]>=4?"look.invert_y=":keys[k];
        const size_t n=strlen(key);
        if (n>bytes-pos || memcmp(text+pos,key,n)) return false;
        pos+=n;unsigned digits=0;
        while (pos<bytes && text[pos]>='0' && text[pos]<='9') {
            if (++digits>(k==17?5u:4u)) return false;
            values[k]=values[k]*10u+(unsigned)(text[pos++]-'0');
        }
        if (!digits || pos>=bytes || text[pos++]!='\n') return false;
        if (!k) {
            if (values[0]<1 || values[0]>6) return false;
            fields=values[0]==1?5:values[0]==2?9:values[0]==3?12:values[0]==4?15:values[0]==5?18:19;
        }
    }
    WarHostOptions next=war_host_defaults();
    next.aspect=values[1];next.width=values[2];next.volume=values[3];next.muted=values[4]!=0;
    if (fields>=9) {
        next.fullscreen=values[5]!=0;next.mouse_divisor=values[6];next.menu_mouse_divisor=values[7];
        next.look.invert_y=values[8]!=0;
        if (values[5]>1 || values[8]>1) return false;
        /* Preserve existing saved preferences, including explicit non-inverted. */
        next.look.explicit_invert_y=true;
    }
    if (fields>=12) {
        if (values[9]>1 || values[10]>3 || values[11]>1) return false;
        next.lan_server=values[9]!=0;next.lan_group=values[10];next.absolute_recenter=values[11]!=0;
    }
    if (fields>=15) {
        if (values[14]>1) return false;
        next.look.preset=values[12];next.look.seen_presets=values[13];
        next.look.explicit_invert_y=values[14]!=0;
    }
    if (fields>=18) {
        if (values[15]>1) return false;
        next.split_axes=values[15]!=0;next.split_window_ms=values[16];
        next.split_full_speed=values[17];
    }
    if(fields==19) { if(values[18]>1)return false;next.smooth_upscale=values[18]!=0; }
    if (pos!=bytes || values[4]>1 || !war_host_valid(&next)) return false;
    *out=next;return true;
}
bool war_host_encode(const WarHostOptions *o,char *out,size_t capacity)
{
    if (!war_host_valid(o) || !out || capacity<WAR_HOST_SETTINGS_CAPACITY) return false;
    const int n=snprintf(out,capacity,"version=6\naspect=%u\nwidth=%u\nvolume=%u\nmuted=%u\n"
        "fullscreen=%u\nmouse_divisor=%u\nmenu_mouse_divisor=%u\nlook.invert_y=%u\n"
        "lan_server=%u\nlan_group=%u\nabsolute_recenter=%u\nlook.preset=%u\n"
        "look.seen_presets=%u\nlook.invert_y_explicit=%u\n"
        "mouse.split_axes=%u\nmouse.split_window_ms=%u\nmouse.split_full_speed=%u\n"
        "video.smooth_upscale=%u\n",
        o->aspect,o->width,o->volume,o->muted,o->fullscreen,o->mouse_divisor,o->menu_mouse_divisor,
        o->look.invert_y,o->lan_server,o->lan_group,o->absolute_recenter,o->look.preset,
        o->look.seen_presets,o->look.explicit_invert_y,
        o->split_axes,o->split_window_ms,o->split_full_speed,o->smooth_upscale);
    return n>0 && (size_t)n<capacity;
}

bool war_host_viewport(const WarHostOptions *o,int cw,int ch,unsigned sw,unsigned sh,WarViewport *out)
{
    if (!war_host_valid(o) || !out || cw<=0 || ch<=0 || cw>32768 || ch>32768 ||
        !sw || !sh || sw>1024 || sh>1024) return false;
    int w=cw,h=ch;
    const unsigned aw=o->aspect?16:4,ah=o->aspect?9:3;
    if ((int64_t)w*ah>(int64_t)h*aw) w=(int)((int64_t)h*aw/ah);
    else h=(int)((int64_t)w*ah/aw);
    /* Display aspect is separate from framebuffer dimensions: the original
       Vegas screen is 4:3, including the game's own cinematic letterboxing.
       A 16:9 container retains that view until true projection is established. */
    if ((int64_t)w*3>(int64_t)h*4) w=(int)((int64_t)h*4/3);
    else h=(int)((int64_t)w*3/4);
    if (w<=0 || h<=0) return false;
    *out=(WarViewport){(cw-w)/2,(ch-h)/2,w,h}; return true;
}
bool war_host_scale_pcm(int16_t *out,size_t capacity,const int16_t *in,size_t count,unsigned volume,bool muted)
{
    if (!out || !in || !count || count>512 || count>capacity || volume>100) return false;
    for (size_t n=0;n<count;++n) out[n]=muted?0:(int16_t)((int32_t)in[n]*(int32_t)volume/100);
    return true;
}
