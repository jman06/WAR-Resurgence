#ifndef WAR_VEGAS_VOODOO_H
#define WAR_VEGAS_VOODOO_H

#include <stdbool.h>
#include <stdint.h>
#include "voodoo_packet3.h"

typedef struct voodoo_state voodoo_state_t;

typedef enum {
    WAR_BARRIER_EXPLICIT, WAR_BARRIER_SWAP, WAR_BARRIER_FASTFILL,
    WAR_BARRIER_COUNTER, WAR_BARRIER_TEXTURE, WAR_BARRIER_LAYOUT,
    WAR_BARRIER_CPU_OWNER, WAR_BARRIER_GPU_OWNER, WAR_BARRIER_CAPACITY,
    WAR_BARRIER_TEARDOWN, WAR_BARRIER_COUNT
} WarRenderBarrier;
typedef struct {
    uint64_t draw_commands, sync_commands, rejected_commands;
    uint64_t barrier_calls[WAR_BARRIER_COUNT], barrier_readbacks[WAR_BARRIER_COUNT];
    uint64_t draw_ticks, sync_ticks, barrier_ticks[WAR_BARRIER_COUNT], clock_frequency;
    uint64_t outer_command_ticks;
    unsigned profile_depth;
    bool profiling, clock_valid;
} WarRenderStats;
bool war_voodoo_barrier(voodoo_state_t *state,WarRenderBarrier reason);
/* Original counter observation/reset completes prior drawing without
 * granting CPU ownership of resident color/aux pixels. */
bool war_voodoo_sync_counters(voodoo_state_t *state);
bool war_voodoo_set_profiling(voodoo_state_t *state,bool enabled);
WarRenderStats war_voodoo_render_stats(const voodoo_state_t *state);

typedef struct {
    uint64_t draws;
    uint64_t textured_draws;
    uint64_t config_draws;
    uint64_t texture_uploads;
} WarVoodooStats;

/* Unsupported texture-coordinate conversions stop the command explicitly.
 * Retain the modeled pixel/TMU inputs for a reproducible local diagnosis. */
typedef struct {
    bool active;
    unsigned unit;
    uint32_t mode;
    int32_t x, y;
    double s, t, w;
} WarTextureFault;
WarTextureFault war_voodoo_texture_fault(const voodoo_state_t *state);

typedef struct {
    unsigned workers, pending;
    uint64_t queued, fallbacks, batches;
    bool failed;
} WarRasterStats;
/* Owned bounded host queue. Original register/packet semantics remain intact.
 * Synchronize before accessing borrowed framebuffer/texture memory. */
bool war_voodoo_set_threads(voodoo_state_t *state, unsigned workers);
bool war_voodoo_flush(voodoo_state_t *state);
WarRasterStats war_voodoo_raster_stats(const voodoo_state_t *state);

typedef struct {
    bool active;unsigned pending_pixels,pending_jobs;
    uint64_t hardware_batches,hardware_pixels,software_batches,unsupported,texture_transfer_bytes,frame_transfer_bytes;
    uint64_t framebuffer_readbacks,framebuffer_readback_bytes;unsigned pending_batches;
    uint64_t submission_spans,submission_references,command_transfer_bytes,device_syncs,device_sync_failures,device_sync_elisions;
    uint64_t counter_readbacks,counter_readback_bytes;
} WarGpuStats;
typedef enum { WAR_GPU_FAILED=-1,WAR_GPU_SOFTWARE=0,WAR_GPU_ACTIVE=1 } WarGpuSelection;
/* Transport choice changes host rendering only, never guest packets/clocks. */
typedef enum { WAR_GPU_D3D11=0,WAR_GPU_D3D12=1 } WarGpuBackend;
typedef enum { WAR_RENDER_SOFTWARE=0,WAR_RENDER_D3D11=1,WAR_RENDER_D3D12=2 } WarRendererTarget;
WarGpuSelection war_voodoo_select_backend(voodoo_state_t *state,WarGpuBackend backend);
WarGpuBackend war_voodoo_gpu_backend(const voodoo_state_t *state);
WarGpuSelection war_voodoo_select_gpu(voodoo_state_t *state,bool enabled);
bool war_voodoo_set_gpu(voodoo_state_t *state,bool enabled);
WarGpuStats war_voodoo_gpu_stats(const voodoo_state_t *state);
voodoo_state_t *war_voodoo_create(void);
bool war_voodoo_release(voodoo_state_t *state);
bool war_voodoo_layout(voodoo_state_t *state, uint16_t *ram, unsigned words,
                       unsigned stride, unsigned plane, unsigned front, uint32_t init3);
bool war_voodoo_register(voodoo_state_t *state, unsigned offset, uint32_t data);
bool war_voodoo_upload(voodoo_state_t *state, unsigned offset, uint32_t data);
uint16_t war_voodoo_rgb565(uint32_t rgb, uint32_t mode, unsigned x, unsigned y);
uint32_t war_voodoo_counter(const voodoo_state_t *state, unsigned offset);
WarVoodooStats war_voodoo_stats(const voodoo_state_t *state);
bool war_voodoo_setup_triangle(voodoo_state_t *state, const WarSetupVertex vertex[3], uint32_t mode, unsigned vertex_count);
bool war_voodoo_setup_readback(const voodoo_state_t *state, unsigned offset, uint32_t *value);
/* Read-only upload-data fixture. No guest CPU/RAM state is saved or restored. */
#define WAR_TMU_FIXTURE_BYTES (4u * 1024u * 1024u)
#define WAR_RENDER_FIXTURE_WORDS 352u
/* Read-only hardware metadata; no pointer serialization or CPU resume API. */
bool war_voodoo_copy_render_fixture(const voodoo_state_t *state, uint32_t *metadata, unsigned words);
bool war_voodoo_copy_texture_fixture(const voodoo_state_t *state, unsigned unit,
    uint8_t *ram, unsigned bytes, uint32_t *registers, unsigned register_count,
    uint32_t *palette, unsigned palette_count);

#endif
