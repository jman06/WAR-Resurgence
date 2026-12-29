/* Optional profiling of this process's own main thread only. */
#ifndef WAR_OWNER_SELF_PROFILE_H
#define WAR_OWNER_SELF_PROFILE_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { uint64_t instructions,tick,rip,pause_ticks; } WarOwnerSelfSample;
typedef struct {
    HANDLE owner,thread;
    FILE *output;
    WarOwnerSelfSample *samples;
    atomic_bool stop,done;
    atomic_uint_fast64_t shadow;
    uint64_t next_note,frequency,image_base,image_bytes,pause_ticks;
    unsigned count,failure;
    bool overflow,started;
} WarOwnerSelfProfile;
enum { WAR_OWNER_SELF_SAMPLE_CAPACITY=4096 };
/* Output is an exclusive fixed filename in an ordinary local working directory.
 * No PID/thread handle/path may be supplied by guest data or CLI input. */
bool war_owner_self_begin(WarOwnerSelfProfile *profile);
void war_owner_self_note(WarOwnerSelfProfile *profile,uint64_t instructions);
bool war_owner_self_end(WarOwnerSelfProfile *profile);
#endif
