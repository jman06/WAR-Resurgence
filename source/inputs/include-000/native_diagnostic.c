#include "dsp_environment_guard.h"
#include "recomp.h"
#include "r5000_timer.h"
#include "step_observation_sites.h"
#include "vegas_bus.h"
#include "fifo_event743.h"
#include "war_firmware.h"
#include "dcs.h"
#include "funcs.h"
#include "layout.h"
#include "input_replay.h"
#include "calibration_stimulus.h"
#include "guest_position_observer.h"
#include "player_motion_observer.h"
#include "source_store_observer.h"
#include "emitter_vertex_observer.h"
#include "packet_audit_window.h"
#include "manual_session.h"
#include "voodoo_scanout.h"
#include "frame_aux_capture.h"
#include "live_dsp_clock.h"
#include "cpu_pace_clock.h"
#include "cpu_pace_options.h"
#include "cpu_gpu_profile.h"
#include "owner_cpu_audit.h"
#include "direct_ram_span.h"
#include "fast_step_deadline.h"
#include "deferred_count277.h"
#include "deferred_count_preference.h"
#include "count_execution_options279.h"
_Static_assert(WAR_DIRECT_RAM_BYTES==VEGAS_RAM_SIZE,"Fast RAM window must match owned Vegas RAM");
#include "frame_progress.h"

#include <inttypes.h>
#include <errno.h>
#include <fenv.h>
#include "host_rounding.h"
#include <math.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) && !WAR_IMAGE_IS_FIXTURE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "war_live_view.h"
#include "war_nvram.h"
#define WAR_GUEST_FIBERS 1
#include "owner_self_profile.h"
static WarOwnerSelfProfile owner_self318;
static bool owner_self_enabled318,owner_self_ok318=true;
#include "precision_wait199.h"
static WarPrecisionWait headless_pacing_wait;
static bool headless_guest_pacing,headless_legacy_pacing;
#include "host_cpu_preference203.h"
static WarCpuPreference cpu_preference;
static bool prefer_cpu_cores;
#include "host_poll_cadence206.h"
#define WAR_PHASE_IMPLEMENTATION
#include "live_phase_audit221.h"
#else
#define WAR_GUEST_FIBERS 0
#endif

enum {
    CPU_PRID_REFERENCE = 0x2300,
    CPU_CONFIG_WRITE_MASK = 0x3f,
    TRACE_PC_SLOTS = 0x80000
};

typedef struct {
    uint32_t hi, even, odd, mask;
    bool written;
} TlbEntry;

static const uint64_t default_instruction_limit = UINT64_C(2500000000);

static struct {
    jmp_buf boundary;
    VegasBus bus;
    WarScanout scanout;
    recomp_context cpu;
    R5000Timer timer;
    uint64_t instructions, mmio_reads, mmio_writes, delay_calls;
    uint32_t status, cause, config, fcsr, pc;
    uint32_t tag_lo, tag_hi;
    uint32_t cp0[32];
    uint64_t context, xcontext;
    TlbEntry tlb[48];
    unsigned tlb_writes;
    uint64_t devices_last_step, dma_reads_at_mount;
    uint64_t dsp_last_step743,board_deadline743,board_cached743,board_full743;
    bool fifo_read743;
    bool afsys_mounted;
    unsigned invalidated_i, invalidated_d, invalidated_dma;
    bool first_count, stopped, shutting_down;
    bool exception_active, syscall_active;
    uint32_t exception_resume_pc;
#if WAR_GUEST_FIBERS
    uint32_t exception_process, exception_sp;
#endif
    uint64_t next_irq_poll;
    uint64_t fast_step_boundary;
    uint64_t count_epoch;
    bool deferred_count;
    uint64_t last_dcs_poll;
    bool dcs_poll_seen;
    bool trace_detail;
    uint8_t enter_log_counts[TRACE_PC_SLOTS];
    uint8_t cp0_log_counts[TRACE_PC_SLOTS];
    uint8_t dispatch_log_counts[TRACE_PC_SLOTS];
    uint8_t mmio_log_counts[TRACE_PC_SLOTS];
    uint32_t required_mmio_seen;
    unsigned lfb_log_writes;
    unsigned irq_reports, beam_reports;
    unsigned calibration_frames;
    bool calibration_sweep, profile, unbatched_delay;
    bool calibration_complete;
    bool calibration_complete_reported;
    WarCalibrationStimulus calibration_stimulus;
    uint64_t instruction_limit, batched_delay_steps;
    unsigned profile_count;
    uint32_t profile_pc[16384];
    unsigned tmu_reports;
    unsigned loader_state_reports;
    bool audio_transfer_audit;
    unsigned audio_transfer_reports;
    uint64_t audio_transfer_after;
    uint32_t audio_transfer_status_address;
    bool audio_transfer_pending;
    uint32_t audio_inner_packet;
    uint64_t audio_inner_queued_at;
    bool audio_inner_pending;
    const char *asset_capture_dir;
    uint32_t asset_address, asset_bytes, asset_offset;
    unsigned asset_captures;
    bool continue_after_capture_limit, asset_capture_exhausted;
    bool campaign_capture_only;
    bool bounded_session_trace;
    unsigned session_trace_reports[3];
    WarManualSession manual_session;
    unsigned loader_read_reports;
    uint32_t direct_asset_names[32];
    const char *capture_path, *scanout_path, *console_path, *audio_path;
    const char *game_frame_dir;
    const char *frame_aux_dir;
    uint16_t *frame_aux;
    unsigned frame_aux_width,frame_aux_height,frame_aux_swaps,frame_aux_front,frame_aux_mode;
    uint64_t frame_aux_instructions;
    uint64_t frame_resume_after;
    bool frame_resumed;
    bool frame_aux_valid;
    FILE *packet_audit;
    const char *texture_fixture_dir;
    bool render_after_captured;
    bool packet_window_enabled;
    WarPacketAuditWindow packet_window;
    unsigned packet_reports, game_frame_count;
    unsigned frame_capture_limit, frame_capture_stride;
    uint64_t frame_capture_after, game_swap_events;
    uint32_t packet_headers[64];
    unsigned packet_header_count, packet_header_hits[64];
    FILE *audio;
    unsigned audio_rate, audio_frames, audio_peak;
    unsigned audio_segments, audio_total_frames;
    uint64_t next_audio_poll;
    uint64_t audio_capture_after;
    unsigned audio_frame_limit;
    WarInputReplay input_replay;
    bool replay_enabled;
    uint64_t cabinet_polls;
    unsigned scene_dispatch_reports, input_filtered_reports;
    uint32_t last_scene_mode, last_scene_target, last_filtered_input;
    unsigned selection_reports, selection_submit_reports;
    unsigned entity_kind_reports;
    bool position_audit;
    uint64_t position_after,position_next;
    unsigned position_reports,position_limit;
    uint64_t aim_next;
    unsigned aim_reports;
    bool emitter_audit;
    uint64_t emitter_after;
    unsigned emitter_normal_reports,emitter_negative_reports,emitter_unreadable_reports;
    uint32_t last_selection_group, last_selection_character;
#if WAR_GUEST_FIBERS
    WarLiveView live_view;
    const char *settings_path;
    const char *nvram_path;
    bool live_enabled;
    bool hidden_host_maintenance,hidden_legacy_maintenance,hidden_display_maintenance;
    WarHostPollCadence live_poll_cadence;
    uint64_t host_maintenance_calls;
    bool no_live_audio;
    bool live_realtime_audio;
    bool offscreen_realtime_audio,performance_audit,phase_audit;
    uint64_t phase_poll_last;
    bool owner_cpu_audit,owner_cpu_after_set;
    uint64_t owner_cpu_after;
    bool cpu_gpu_profile,cpu_gpu_profile_after_set;
    uint64_t cpu_gpu_profile_after;
    WarCpuGpuProfile stage_profile;
    uint64_t performance_start_tick,performance_frequency,performance_next;
    unsigned performance_reports;
    unsigned pcm_arrival_reports;
    bool swap_performance_audit;
    bool swap_work_audit,swap_work_after_set;
    uint64_t swap_work_after;
    unsigned swap_work_reports;
    unsigned swap_performance_limit,swap_performance_reports;
    uint64_t swap_performance_after;
    WarFrameProgress swap_progress;
    WarLiveDspClock live_dsp_clock;
    WarCpuPaceClock cpu_pace_clock;
    bool realtime_cpu_pacing;
    uint64_t cpu_pace_intervals,cpu_pace_wait_ticks;
    unsigned mouse_sensitivity;
    unsigned menu_mouse_sensitivity, mouse_divisor, menu_mouse_divisor;
    bool inverted_mouse_y;
    bool inverted_mouse_y_override;
    CabinetInput last_live_sample;
    bool live_sample_seen;
    unsigned live_sample_reports;
#endif
} machine;
#if defined(WAR_INLINE_FAST_STEP_CLOCK) && WAR_INLINE_FAST_STEP_CLOCK
const WarFastStepClock war_fast_step_clock={
    .instructions=&machine.instructions,.limit=&machine.instruction_limit,
    .next_irq_poll=&machine.next_irq_poll,.pc=&machine.pc,
    .status=&machine.status,.cause=&machine.cause,.profile=&machine.profile,
    .exception_active=&machine.exception_active,.timer=&machine.timer,
    .deadline=&machine.fast_step_boundary,.deferred_count=&machine.deferred_count
};
#endif

static bool commit_deferred_count(void)
{
    return !machine.deferred_count || war_deferred_count_commit(&machine.timer,
        &machine.count_epoch,machine.instructions);
}

static void refresh_fast_step_boundary(void)
{
    machine.fast_step_boundary=war_fast_step_deadline(machine.instructions,
        machine.instruction_limit,machine.next_irq_poll,machine.status,machine.cause,
        machine.profile,machine.exception_active);
}


#if WAR_GUEST_FIBERS
enum { XINU_MAX_PROCESSES = 32, XINU_CURRENT_PID = 0x8012a9ccu };
typedef struct {
    void *fiber;
    uint32_t pc, sp;
} GuestFiber;

static GuestFiber guest_fibers[XINU_MAX_PROCESSES];
static void *control_fiber, *boot_fiber;
#endif

static uint32_t audit_ram_word(uint32_t offset)
{
    if (!machine.bus.ram || offset > VEGAS_RAM_SIZE - 4u) return 0;
    const uint8_t *p = machine.bus.ram + offset;
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool session_trace_take(unsigned category)
{
    if (!machine.bounded_session_trace) return true;
    if (category>=3u) return false;
    unsigned *reports=&machine.session_trace_reports[category];
    const bool take=war_manual_trace_take(reports);
    if (take && *reports==4096u)
        printf("TRACE scheduling-category=%u detail-limit=4096 instructions=%" PRIu64 " faults-resources-DMA-remain-recorded\n",category,machine.instructions);
    return take;
}

#if !WAR_IMAGE_IS_FIXTURE
static void trace_emitter_source(void)
{
    if (!machine.emitter_audit || machine.instructions<machine.emitter_after) return;
    const uint32_t pointer=U32(machine.cpu.r18);
    WarEmitterVertex source;
    const uint32_t loaded[7]={machine.cpu.f5.u32l,machine.cpu.f6.u32l,machine.cpu.f2.u32l,
        machine.cpu.f3.u32l,machine.cpu.f4.u32l,machine.cpu.f7.u32l,machine.cpu.f8.u32l};
    if (!war_emitter_vertex_read_loaded(machine.bus.ram,VEGAS_RAM_SIZE,pointer,loaded,7,&source)) {
        if (machine.emitter_unreadable_reports<8u) {
            ++machine.emitter_unreadable_reports;
            printf("EMITTER source unreadable pc=80085ac8 instructions=%" PRIu64
                   " pointer=%08" PRIx32 "\n",machine.instructions,pointer);
        }
        return;
    }
    if (source.negative_wb) {
        if (machine.emitter_negative_reports>=1024u) return;
        ++machine.emitter_negative_reports;
    } else {
        if (machine.emitter_normal_reports>=16u) return;
        ++machine.emitter_normal_reports;
    }
    printf("EMITTER source pc=80085ac8 instructions=%" PRIu64
           " pointer=%08" PRIx32 " negative-wb=%u pid=%" PRIu32
           " mesh=%08" PRIx32 " temp=%08" PRIx32 " list=%08" PRIx32
           " fcsr=%08" PRIx32 " f16=%08" PRIx32 "\n",machine.instructions,pointer,
           source.negative_wb,audit_ram_word(0x12a9ccu),U32(machine.cpu.r4),
           U32(machine.cpu.r6),U32(machine.cpu.r5),war_fcsr_with_cc(&machine.cpu,machine.fcsr),machine.cpu.f16.u32l);
    printf("EMITTER projection sx=%08" PRIx32 " ox=%08" PRIx32
           " sy=%08" PRIx32 " oy=%08" PRIx32 "\n",machine.cpu.f14.u32l,
           machine.cpu.f1.u32l,machine.cpu.f13.u32l,machine.cpu.f0.u32l);
    printf("EMITTER clip mask=%08" PRIx32 " plane=%08" PRIx32 " common=%08" PRIx32
           " pending=%08" PRIx32 " setup=%08" PRIx32 " original-mesh-mode=%08" PRIx32
           " original-list-count=%08" PRIx32 "\n",U32(machine.cpu.r22),U32(machine.cpu.r17),
           U32(machine.cpu.r23),U32(machine.cpu.r7),U32(machine.cpu.r11),
           audit_ram_word((U32(machine.cpu.r4)&0x7fffffu)+0xb0u),
           audit_ram_word((U32(machine.cpu.r4)&0x7fffffu)+0xb4u));
    printf("EMITTER loaded x=%08" PRIx32 " y=%08" PRIx32 " wb=%08" PRIx32
           " s0=%08" PRIx32 " t0=%08" PRIx32 " s1=%08" PRIx32 " t1=%08" PRIx32 "\n",
           loaded[0],loaded[1],loaded[2],loaded[3],loaded[4],loaded[5],loaded[6]);
    for (unsigned n=0;n<9;++n)
        printf("EMITTER word offset=%02x value=%08" PRIx32 "\n",0x10u+n*4u,source.input[n]);
}

/* Cache only the source of an observed original child-follow lookup. Revalidate
   that live registration before every sampled write. No ownership assumption. */
static struct {
    uint32_t linked, pointer;
    uint64_t next, until;
    unsigned reports;
} source_store_audit;

static bool prepare_original_source_store(uint32_t offset, unsigned width,
                                         WarSourceStoreSample *sample)
{
    if (!machine.position_audit || machine.instructions < machine.position_after ||
        source_store_audit.reports >= machine.position_limit ||
        !source_store_audit.pointer || (width != 4 && width != 8)) return false;
    const uint32_t start = (source_store_audit.pointer & 0x1fffffffu) + 0x70u;
    if (offset + width <= start || offset > start + 8u || (offset & (width - 1u))) return false;
    if (machine.instructions > source_store_audit.until &&
        machine.instructions < source_store_audit.next) return false;
    if (!war_source_store_sample(machine.bus.ram, VEGAS_RAM_SIZE,
            source_store_audit.linked, offset, width, sample) ||
        sample->source != source_store_audit.pointer) return false;
    if (machine.instructions > source_store_audit.until) {
        source_store_audit.until = machine.instructions + UINT64_C(256);
        source_store_audit.next = machine.instructions + UINT64_C(10000000);
    }
    return true;
}

static void complete_original_source_store(const WarSourceStoreSample *sample,
                                           uint64_t written)
{
    ++source_store_audit.reports;
    const uint32_t p = sample->source & 0x1fffffffu;
    uint32_t after[3];
    for (unsigned n = 0; n < 3; ++n)
        after[n] = war_position_word(machine.bus.ram + p + 0x70u + n * 4u);
    uint32_t opcode = 0;
    if (machine.pc >= 0x80000000u && machine.pc < 0x8011dd00u && !(machine.pc & 3u))
        opcode = audit_ram_word(machine.pc & 0x1fffffffu);
    printf("SOURCE original-xyz-write instructions=%" PRIu64 " pc=%08" PRIx32
           " raw-ra=%08" PRIx32 " stack=%08" PRIx32 " linked=%08" PRIx32
           " source=%08" PRIx32 " fields=%08" PRIx32 " identity=%04x mask=%u"
           " offset=%08" PRIx32 " width=%u written=%016" PRIx64
           " input=%08" PRIx32 " opcode=%08" PRIx32 " fcsr=%08" PRIx32 "\n",
           machine.instructions, machine.pc, U32(machine.cpu.r31), U32(machine.cpu.r29),
           sample->linked, sample->source, sample->fields, (unsigned)sample->identity,
           sample->axis_mask, sample->offset, sample->width, written,
           audit_ram_word(WAR_GUTS_FILTERED_INPUT_OFFSET), opcode,
           war_fcsr_with_cc(&machine.cpu, machine.fcsr));
    printf("SOURCE xyz before=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " after=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32 "\n",
           sample->xyz[0], sample->xyz[1], sample->xyz[2], after[0], after[1], after[2]);
}

/* One bounded pending read-only sample. Nested original motion calls are
   skipped while a sample is active; they cannot replace its actor/stack key. */
static struct {
    bool pending;
    unsigned reports;
    uint64_t start, next;
    uint32_t fcsr, speed;
    WarMotionSample before;
} motion_audit;

static void trace_original_motion(uint32_t pc)
{
    if (!machine.position_audit || machine.instructions < machine.position_after)
        return;
    const uint32_t actor = U32(machine.cpu.r16);
    const uint32_t command = U32(machine.cpu.r17);
    const uint32_t stack = U32(machine.cpu.r29);
    if (pc == 0x8007697cu) {
        if (motion_audit.pending || machine.instructions < motion_audit.next ||
            motion_audit.reports >= machine.position_limit) return;
        WarMotionSample sample = {0};
        if (!war_motion_sample(machine.bus.ram, VEGAS_RAM_SIZE, actor, command,
                               stack, &sample)) return;
        motion_audit.before = sample;
        motion_audit.start = machine.instructions;
        motion_audit.fcsr = war_fcsr_with_cc(&machine.cpu, machine.fcsr);
        motion_audit.speed = machine.cpu.f20.u32l;
        motion_audit.pending = true;
        return;
    }
    if (pc != 0x800769b8u || !motion_audit.pending ||
        actor != motion_audit.before.actor || command != motion_audit.before.command ||
        stack != motion_audit.before.stack) return;
    motion_audit.pending = false;
    motion_audit.next = machine.instructions + UINT64_C(10000000);
    WarMotionSample after = {0};
    if (!war_motion_sample(machine.bus.ram, VEGAS_RAM_SIZE, actor, command,
                           stack, &after)) {
        printf("MOTION read-only-sample-rejected instructions=%" PRIu64
               " actor=%08" PRIx32 "\n", machine.instructions, actor);
        ++motion_audit.reports;
        return;
    }
    ++motion_audit.reports;
    const WarMotionSample *before = &motion_audit.before;
    printf("MOTION original-add start-pc=8007697c end-pc=800769b8 start=%" PRIu64
           " end=%" PRIu64 " actor=%08" PRIx32 " command=%08" PRIx32
           " stack=%08" PRIx32 " fields=%08" PRIx32 " identity=%04x"
           " link-index=%d command-index=%" PRIu32 " name=%s input=%08" PRIx32
           " speed=%08" PRIx32 " fcsr-before=%08" PRIx32 " fcsr-after=%08" PRIx32 "\n",
           motion_audit.start, machine.instructions, actor, command, stack,
           before->fields, (unsigned)before->identity, (int)before->link_index,
           before->command_index, before->name,
           audit_ram_word(WAR_GUTS_FILTERED_INPUT_OFFSET), motion_audit.speed,
           motion_audit.fcsr, war_fcsr_with_cc(&machine.cpu, machine.fcsr));
    printf("MOTION xyz before=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " delta=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " after=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32 "\n",
           before->xyz[0], before->xyz[1], before->xyz[2],
           before->delta[0], before->delta[1], before->delta[2],
           after.xyz[0], after.xyz[1], after.xyz[2]);
    printf("MOTION basis forward=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " left=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " after-fields=%08" PRIx32 " after-identity=%04x after-name=%s\n",
           before->forward[0], before->forward[1], before->forward[2],
           before->left[0], before->left[1], before->left[2], after.fields,
           (unsigned)after.identity, after.name);
}

static void trace_original_position(void)
{
    if (machine.campaign_capture_only && !machine.manual_session.gameplay) return;
    if (!machine.position_audit || machine.instructions < machine.position_after ||
        machine.instructions < machine.position_next ||
        machine.position_reports >= machine.position_limit) return;
    const uint32_t actor=U32(machine.cpu.r17);
    size_t offset;
    if (!war_position_span(machine.bus.ram,VEGAS_RAM_SIZE,actor,0xe0u,&offset)) return;
    const uint32_t fields=war_position_word(machine.bus.ram+offset+0x14u);
    /* The observed mission record has class 5 / owner 0. Retain its address
       and all metadata rather than assuming this proves player ownership. */
    if (((fields>>16)&255u)!=5u || (fields>>24)!=0u) return;
    WarPositionSample sample={0};
    const WarPositionStatus status=war_position_sample(machine.bus.ram,VEGAS_RAM_SIZE,
        actor,U32(machine.cpu.r3),&sample);
    if (status==WAR_POSITION_VALID) {
        source_store_audit.linked=sample.linked;
        source_store_audit.pointer=sample.source;
    }
    ++machine.position_reports;
    machine.position_next=machine.instructions+UINT64_C(10000000);
    printf("POSITION original-child-follow pc=80012460 instructions=%" PRIu64
           " status=%u actor=%08" PRIx32 " fields=%08" PRIx32 " link-index=%d"
           " child=%08" PRIx32 " linked=%08" PRIx32 " source=%08" PRIx32
           " copy-equal=%u input=%08" PRIx32 "\n",machine.instructions,(unsigned)status,
           actor,fields,(int)sample.link_index,sample.child,sample.linked,sample.source,
           sample.copied_xyz_equal,audit_ram_word(WAR_GUTS_FILTERED_INPUT_OFFSET));
    printf("POSITION xyz actor=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " source=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32
           " child=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32 "\n",
           sample.actor_xyz[0],sample.actor_xyz[1],sample.actor_xyz[2],
           sample.source_xyz[0],sample.source_xyz[1],sample.source_xyz[2],
           sample.child_xyz[0],sample.child_xyz[1],sample.child_xyz[2]);
}

static void trace_scene_calls(uint32_t pc)
{
    /* Observe the existing failure interval only; do not change guest state.
       All calls below are original C-style calls within 0x80082118. */
    if (!machine.asset_capture_dir || machine.instructions < UINT64_C(3800000000) ||
        pc < 0x80082118u || pc >= 0x800822ecu || audit_ram_word(0x12a9ccu) != 11u) return;
    typedef struct { uint32_t call; gpr sp, s0; } SceneCall;
    static SceneCall calls[128];
    static unsigned depth, reports;
    static bool overflow;
    if (overflow) return;
    if (pc == 0x80082118u && U32(machine.cpu.r4) >= 0x80000000u &&
        U32(machine.cpu.r4) < 0x80100000u && reports++ < 64u)
        printf("SCENE code-node entry instructions=%" PRIu64 " node=%08" PRIx32
               " parent=%08" PRIx32 " ra=%08" PRIx32 " sp=%08" PRIx32 "\n",
               machine.instructions, U32(machine.cpu.r4), U32(machine.cpu.r16),
               U32(machine.cpu.r31), U32(machine.cpu.r29));
    /* Recursive traversal also visits 0x800822B4 as a loop label. Match
       its caller's stack frame before interpreting that visit as a return. */
    if (depth && pc == calls[depth - 1u].call + 8u &&
        (calls[depth - 1u].call != 0x800822acu || machine.cpu.r29 == calls[depth - 1u].sp)) {
        const SceneCall before = calls[--depth];
        if ((machine.cpu.r29 != before.sp || machine.cpu.r16 != before.s0) && reports++ < 64u)
            printf("SCENE ABI changed call=%08" PRIx32 " return-pc=%08" PRIx32
                   " instructions=%" PRIu64 " sp-before=%08" PRIx32 " sp-after=%08" PRIx32
                   " s0-before=%08" PRIx32 " s0-after=%08" PRIx32 "\n",
                   before.call, pc, machine.instructions, U32(before.sp), U32(machine.cpu.r29),
                   U32(before.s0), U32(machine.cpu.r16));
    }
    if (pc == 0x800822a0u || pc == 0x800822b4u) {
        const uint32_t node = U32(machine.cpu.r16), offset = node & 0x1fffffffu;
        const unsigned field = pc == 0x800822a0u ? 0x5cu : 0x60u;
        if ((node & 0xe0000000u) == 0x80000000u && offset <= VEGAS_RAM_SIZE - 0x64u) {
            const uint32_t link = audit_ram_word(offset + field);
            if (link >= 0x80000000u && link < 0x80100000u && reports++ < 64u)
                printf("SCENE code-link pc=%08" PRIx32 " instructions=%" PRIu64
                       " node=%08" PRIx32 " field=%02x address=%08" PRIx32
                       " value=%08" PRIx32 " sp=%08" PRIx32 "\n", pc,
                       machine.instructions, node, field, node + field, link, U32(machine.cpu.r29));
        }
    }
    switch (pc) {
    case 0x80082170u: case 0x800821c8u: case 0x800821dcu: case 0x80082220u:
    case 0x80082244u: case 0x80082254u: case 0x80082264u: case 0x80082278u:
    case 0x80082288u: case 0x800822acu:
        if (depth >= sizeof calls / sizeof calls[0]) {
            overflow = true;
            puts("SCENE ABI observation capacity reached; guest execution unchanged.");
        } else calls[depth++] = (SceneCall){pc, machine.cpu.r29, machine.cpu.r16};
        break;
    default: break;
    }
}
#endif

static void report_entity_callbacks(void)
{
    /* Original 0x80049230 scans 512 records of 0x150 bytes, using this
       16-word active bitmap. Read-only evidence for its indirect calls. */
    if (!machine.asset_capture_dir || !machine.bus.ram ||
        (machine.pc != 0x80049160u && machine.pc != 0x800491c0u)) return;
    printf("ENTITY dispatch pc=%08" PRIx32 " ra=%08" PRIx32 " record=%08" PRIx32 "\n",
           machine.pc, U32(machine.cpu.r31), U32(machine.cpu.r4));
    for (unsigned slot = 0; slot < 512u; ++slot) {
        const uint32_t active = audit_ram_word(0x19cb10u + (slot / 32u) * 4u);
        if (!(active & (UINT32_C(1) << (slot % 32u)))) continue;
        const uint32_t offset = 0x19d350u + slot * 0x150u;
        printf("ENTITY callback slot=%u record=%08" PRIx32 " update=%08" PRIx32
               " deferred=%08" PRIx32 " deadline=%08" PRIx32 "\n", slot,
               0x80000000u + offset, audit_ram_word(offset + 4u),
               audit_ram_word(offset + 8u), audit_ram_word(offset + 12u));
    }
}

static void stop(const char *why, uint64_t value)
{
    if(!commit_deferred_count()) { why="deferred-count-epoch-invalid";value=machine.count_epoch; }
    if (!war_voodoo_flush(machine.bus.voodoo_renderer)) {
        why="host-raster-drain-failure";
        value=war_voodoo_raster_stats(machine.bus.voodoo_renderer).pending;
    }
    printf("STOP %s pc=%08" PRIx32 " value=%016" PRIx64 "\n", why, machine.pc, value);
    printf("STOP registers ra=%016" PRIx64 " sp=%016" PRIx64 " a0=%016" PRIx64
           " a1=%016" PRIx64 " v0=%016" PRIx64 " t9=%016" PRIx64 "\n",
           machine.cpu.r31, machine.cpu.r29, machine.cpu.r4, machine.cpu.r5,
           machine.cpu.r2, machine.cpu.r25);
    report_entity_callbacks();
    const WarTextureFault texture_fault=war_voodoo_texture_fault(machine.bus.voodoo_renderer);
    if (texture_fault.active)
        printf("GPU unsupported-texture-coordinate unit=%u mode=%08" PRIx32
               " pixel=%" PRId32 ",%" PRId32 " s=%.17g t=%.17g w=%.17g\n",
               texture_fault.unit,texture_fault.mode,texture_fault.x,texture_fault.y,
               texture_fault.s,texture_fault.t,texture_fault.w);
    if (machine.asset_capture_dir && machine.bus.voodoo_renderer) {
        const uint32_t mode=machine.bus.voodoo_fbi_draw[0x110/4];
        printf("GPU stop-state fbzmode=%08" PRIx32 " float-depth=%u colorpath=%08" PRIx32
               " alphamode=%08" PRIx32 " clip-lr=%08" PRIx32 " clip-y=%08" PRIx32
               " tmu0-mode=%08" PRIx32 " tmu1-mode=%08" PRIx32 " front=%u swaps=%u\n",
               mode,(mode>>21)&1u,machine.bus.voodoo_fbi_draw[0x104/4],
               machine.bus.voodoo_fbi_draw[0x10c/4],machine.bus.voodoo_fbi_draw[0x118/4],
               machine.bus.voodoo_fbi_draw[0x11c/4],machine.bus.voodoo_trex[0][0x300/4],
               machine.bus.voodoo_trex[1][0x300/4],machine.bus.voodoo_front,machine.bus.voodoo_swaps);
    }
    if (machine.asset_capture_dir && machine.pc == 0x8008215cu) {
        const uint32_t stack = U32(machine.cpu.r29) & 0x1fffffffu;
        if (stack <= VEGAS_RAM_SIZE - 0x5cu) {
            const uint32_t parent = audit_ram_word(stack + 0x40u);
            const uint32_t offset = parent & 0x1fffffffu;
            printf("SCENE failed-node=%08" PRIx32 " saved-parent=%08" PRIx32
                   " saved-ra=%08" PRIx32 "\n", U32(machine.cpu.r16), parent,
                   audit_ram_word(stack + 0x58u));
            const uint32_t segment = parent & 0xe0000000u;
            if ((segment == 0x80000000u || segment == 0xa0000000u) && offset <= VEGAS_RAM_SIZE - 0x64u) {
                for (unsigned word = 0; word < 25u; ++word)
                    printf("SCENE parent-word address=%08" PRIx32 " value=%08" PRIx32 "\n",
                           parent + word * 4u, audit_ram_word(offset + word * 4u));
            }
        }
    }
    /* Original 0x8003B81C scans 400 active bytes at 0x80199960 and
       0xE4-byte records from 0x80182F20, then JALR calls record+0x10.
       Read-only evidence for the callbacks currently needed by this scene. */
    if (machine.asset_capture_dir && machine.pc == 0x8003b9f4u) {
        for (unsigned slot = 0; slot < 400u; ++slot) {
            if (!(audit_ram_word(0x199960u + slot) & 0xffu)) continue;
            const uint32_t offset = 0x182f20u + slot * 0xe4u;
            printf("OBJECT callback slot=%u record=%08" PRIx32 " update=%08" PRIx32
                   " type=%u\n", slot, 0x80000000u + offset,
                   audit_ram_word(offset + 0x10u), audit_ram_word(offset + 0x2cu) & 0xffu);
        }
    }
    machine.stopped = true;
#if WAR_GUEST_FIBERS
    if (control_fiber) SwitchToFiber(control_fiber);
    abort();
#else
    longjmp(machine.boundary, 1);
#endif
}

static bool tlb_match(const TlbEntry *entry, uint32_t vpn)
{
    const bool global = (entry->even & entry->odd & 1u) != 0;
    return entry->written && !((entry->hi ^ vpn) & ~(entry->mask | 0x1fffu)) &&
           (global || !((entry->hi ^ vpn) & 0xffu));
}

static uint32_t physical(gpr address, unsigned width, bool write)
{
    if (width != 1 && width != 2 && width != 4 && width != 8)
        stop("invalid-memory-width", width);
    const uint32_t vaddr = (uint32_t)address;
    if ((address != vaddr && address != S32(vaddr)) ||
        (width > 1 && (vaddr & (width - 1)))) {
        stop("invalid-virtual-address", address);
    }
    if (vaddr >= 0x80000000u && vaddr < 0xc0000000u) {
        return vaddr & 0x1fffffffu;
    }
    const uint32_t vpn = (vaddr & ~0xffu) | (machine.cp0[10] & 0xffu);
    for (unsigned i = 0; i < 48; ++i) {
        const TlbEntry *entry = &machine.tlb[i];
        if (tlb_match(entry, vpn)) {
            const uint32_t page_bit = ((entry->mask | 0x1fffu) + 1) >> 1;
            const uint32_t lo = vaddr & page_bit ? entry->odd : entry->even;
            if (!(lo & 2u) || (write && !(lo & 4u))) {
                stop("tlb-invalid-or-readonly", address);
            }
            return (((lo >> 6) << 12) & ~(page_bit - 1)) | (vaddr & (page_bit - 1));
        }
    }
    stop("unmapped-virtual-address", address);
    return 0;
}

void war_tlb(unsigned op)
{
    const unsigned index = machine.cp0[0] & 0x3fu;
    if (op == 8) {
        machine.cp0[0] = 0x80000000u;
        for (unsigned i = 0; i < 48; ++i) {
            if (tlb_match(&machine.tlb[i], machine.cp0[10])) {
                machine.cp0[0] = i;
                break;
            }
        }
        return;
    }
    if (index >= 48) {
        stop("invalid-tlb-index", index);
    }
    TlbEntry *entry = &machine.tlb[index];
    if (op == 2) {
        *entry = (TlbEntry){machine.cp0[10], machine.cp0[2], machine.cp0[3],
                            machine.cp0[5], true};
        ++machine.tlb_writes;
    } else if (op == 1) {
        machine.cp0[10] = entry->hi;
        machine.cp0[2] = entry->even;
        machine.cp0[3] = entry->odd;
        machine.cp0[5] = entry->mask;
    } else {
        stop("unsupported-tlb-operation", op);
    }
}

static bool log_site(uint8_t *counts, uint32_t pc)
{
    if (machine.trace_detail) return true;
    uint8_t *seen = &counts[(pc >> 2) & (TRACE_PC_SLOTS - 1)];
    if (*seen >= 3) return false;
    ++*seen;
    return true;
}

static void audit_audio_text(const char *label,uint32_t address)
{
    if (address<0x80000000u || address>=0x80800000u) return;
    const uint32_t offset=address-0x80000000u;
    unsigned count=0;
    while (count<255u && offset+count<VEGAS_RAM_SIZE) {
        const unsigned byte=machine.bus.ram[offset+count];
        if (!byte) {
            printf("AUDIO text %s address=%08" PRIx32 " value=%.*s\n",label,address,
                (int)count,(const char*)machine.bus.ram+offset);return;
        }
        if (byte<32u || byte>126u) return;
        ++count;
    }
}

static void audit_original_audio(uint32_t pc,const char *event,uint32_t status)
{
    if (!machine.audio_transfer_audit || machine.audio_transfer_reports>=128u ||
        machine.instructions<machine.audio_transfer_after) return;
    if (pc==0x800a3a00u) {
        const uint32_t packet=U32(machine.cpu.r5);
        machine.audio_transfer_status_address=packet>=0x80000000u && packet<=0x807fffe8u ?
            packet+0x14u:0;
        machine.audio_transfer_pending=machine.audio_transfer_status_address!=0;
    }
    if (pc==0x800a57e0u) {
        const uint32_t packet=U32(machine.cpu.r4);
        machine.audio_inner_pending=(packet&3u)==0 && packet>=0x80000000u && packet<=0x807fffa0u;
        machine.audio_inner_packet=machine.audio_inner_pending?packet:0;
        machine.audio_inner_queued_at=machine.instructions;
    }
    const uint32_t packet=(pc==0x800a451cu || pc==0x800a55c0u || pc==0x800a57e0u)?
        U32(machine.cpu.r4):machine.audio_inner_packet;
    if ((packet&3u)==0 && packet>=0x80000000u && packet<=0x807fffa0u) {
        const uint32_t offset=packet-0x80000000u;
        printf("AUDIO request packet=%08" PRIx32 " budget=%08" PRIx32
            " command=%04x response=%04x state=%04x completion=%04x callback=%08" PRIx32
            " callback-context=%08" PRIx32 " words=%08" PRIx32 " remaining=%08" PRIx32
            " checksum=%04x protocol=%08" PRIx32 " fifo=%u queued-at=%" PRIu64 " age=%" PRIu64 "\n",
            packet,audit_ram_word(offset+0x24u),audit_ram_word(offset+0x40u)&0xffffu,
            audit_ram_word(offset+0x2cu)&0xffffu,audit_ram_word(offset+0x2eu)&0xffffu,
            audit_ram_word(offset+0x30u)&0xffffu,audit_ram_word(offset+0x0cu),
            audit_ram_word(offset+0x10u),audit_ram_word(offset+0x4cu),audit_ram_word(offset+0x50u),
            audit_ram_word(0x12bcd4u)&0xffffu,audit_ram_word(0x12bc94u),machine.bus.fifo_count,
            machine.audio_inner_queued_at,machine.instructions-machine.audio_inner_queued_at);
    }
    ++machine.audio_transfer_reports;
    printf("AUDIO original %s pc=%08" PRIx32 " instructions=%" PRIu64
        " ra=%08" PRIx32 " sp=%08" PRIx32 " a0=%08" PRIx32 " a1=%08" PRIx32
        " a2=%08" PRIx32 " a3=%08" PRIx32 " status=%08" PRIx32 "\n",
        event,pc,machine.instructions,U32(machine.cpu.r31),U32(machine.cpu.r29),
        U32(machine.cpu.r4),U32(machine.cpu.r5),U32(machine.cpu.r6),U32(machine.cpu.r7),status);
    if (pc==0x8006fc04u || pc==0x800a1e24u || pc==0x800a3a00u)
        audit_audio_text("load-path",U32(machine.cpu.r4));
    if (pc==0x8006fc04u) audit_audio_text("load-file",U32(machine.cpu.r5));
    if (pc==0x800899ccu) {
        audit_audio_text("fatal-format",U32(machine.cpu.r4));
        audit_audio_text("fatal-reason",U32(machine.cpu.r5));
        audit_audio_text("fatal-path",U32(machine.cpu.r6));
        const uint32_t address=machine.audio_transfer_status_address;
        if (address>=0x80000000u && address<=0x807ffffcu) {
            uint32_t completion;
            memcpy(&completion,machine.bus.ram+(address-0x80000000u),sizeof completion);
            printf("AUDIO completion address=%08" PRIx32 " value=%08" PRIx32 "\n",address,completion);
        }
    }
    DcsSnapshot snapshot;
    if (dcs_snapshot(&snapshot))
        printf("AUDIO DSP cycles=%" PRIu64 " pc=%04" PRIx32 " previous=%04" PRIx32
            " latches=%04x input=%04x output=%04x control=%04x words=%" PRIu32
            " blocks=%" PRIu32 " queued=%" PRIu32 " reset=%d imask=%04x ifc=%04x"
            " sdrc=%04x,%04x,%04x,%04x rate=%d sport1=%d buffer=%d,%d,%d\n",
            snapshot.cycles,snapshot.pc,snapshot.previous_pc,snapshot.latch_control,
            snapshot.input_data,snapshot.output_data,snapshot.output_control,snapshot.host_words,
            snapshot.audio_blocks,snapshot.audio_queued,snapshot.reset,snapshot.imask,snapshot.ifc,
            snapshot.sdrc[0],snapshot.sdrc[1],snapshot.sdrc[2],snapshot.sdrc[3],snapshot.sample_rate,
            snapshot.sport1_armed,snapshot.buffer_register,snapshot.buffer_size,snapshot.buffer_step);
}

void war_enter(uint32_t pc)
{
    if (pc==0x8006fc04u || pc==0x800a1e24u || pc==0x800a3a00u || pc==0x800899ccu ||
        pc==0x800a451cu || pc==0x800a55c0u || pc==0x800a57e0u)
        audit_original_audio(pc,"entry",0);
    if (pc == 0x80010e70u || pc == 0xa0010e70u) {
        ++machine.delay_calls;
        if (machine.bus.fpga_bits) {
            return;
        }
    }
    if (pc == 0x80010c60u && U32(machine.cpu.r5) == 0xa1800004u &&
        machine.bus.ioasic_port2_writes > 0) {
        return;
    }
    if (!machine.trace_detail && (pc == 0x800cbdf8u || pc == 0x800cbf90u ||
                                  pc == 0x800cb570u || pc == 0x800dc87cu ||
                                  (machine.bus.ioasic_unlocked && pc == 0x80011018u))) return;
    if (!log_site(machine.enter_log_counts, pc)) return;
    printf("ENTER pc=%08" PRIx32 " count=%08" PRIx32 " ra=%08" PRIx32
           " arg0=%08" PRIx32 "\n", pc, machine.timer.count,
           (uint32_t)machine.cpu.r31, (uint32_t)machine.cpu.r4);
#if !WAR_IMAGE_IS_FIXTURE
    if (pc == 0x800a398cu) {
        const uint32_t packet = U32(machine.cpu.r4), offset = packet & 0x1fffffffu;
        if ((packet & 0xe0000003u) == 0x80000000u && offset <= VEGAS_RAM_SIZE - 0x5cu)
            printf("DCS original-queued-callback packet=%08" PRIx32 " field2c=%04x field30=%04x"
                   " completion=%08" PRIx32 " instructions=%" PRIu64 " ra=%08" PRIx32 "\n",
                   packet, audit_ram_word(offset+0x2cu)&0xffffu, audit_ram_word(offset+0x30u)&0xffffu,
                   audit_ram_word(offset+0x58u), machine.instructions, U32(machine.cpu.r31));
    }
    if (pc == 0x8003a524u) {
        printf("LOADER wait command=%08" PRIx32 " state=%08" PRIx32 "\n",
               U32(war_load(S32(0x8013b154u), 4)), U32(war_load(S32(0x8011acecu), 4)));
    }
#endif
}

int war_dma_tail_jump_origin(void)
{
    /* These original non-linking J instructions load their resume target
       into RA in the delay slot before entering the shared FIFO helper. */
    return machine.pc == 0x80086748u || machine.pc == 0x80087a80u ||
           machine.pc == 0x80088d40u;
}

static bool save_framebuffer(const char *path, const uint16_t *pixels,
                             unsigned width, unsigned height, unsigned stride);
static bool save_scanout(const char *path,const uint16_t *pixels,
                         unsigned width,unsigned height,unsigned stride);
#if WAR_GUEST_FIBERS
static void audit_video_clock(const VegasBus *bus,const char *phase)
{
    printf("PERF video phase=%s pc=%08" PRIx32 " instructions=%" PRIu64
        " hsync=%08" PRIx32 " vsync=%08" PRIx32 " dimensions=%08" PRIx32
        " init-written=%08" PRIx32 " dac-written=%08" PRIx32
        " beam=%u pixel-phase=%" PRIu64 "\n",phase,machine.pc,machine.instructions,
        bus->voodoo_fbi_draw[0x220/4],bus->voodoo_fbi_draw[0x224/4],
        bus->voodoo_fbi_draw[0x20c/4],bus->voodoo_fbi_written,bus->dac_params_written,
        bus->voodoo_beam_pixel,bus->voodoo_pixel_phase);
    printf("PERF video-source dac-mode=%02x selected=%02x pixel-hz=%u line-pixels=%u total-lines=%u sync-line=%u\n",
        (unsigned)bus->dac_port[6],(unsigned)bus->dac_params[14][0],
        bus->voodoo_timing_cache.pixel_hz,bus->voodoo_timing_cache.line_pixels,
        bus->voodoo_timing_cache.total_lines,bus->voodoo_timing_cache.sync_line);
    for (unsigned n=0;n<8;++n)
        printf("PERF video-init index=%u raw=%08" PRIx32 "\n",n,bus->voodoo_fbi_init[n]);
    for (unsigned n=0;n<16;++n)
        printf("PERF video-dac index=%u m=%02x np=%02x\n",n,
            (unsigned)bus->dac_params[n][0],(unsigned)bus->dac_params[n][1]);
}
#endif
static void audit_swap_aux(const VegasBus *bus)
{
#if WAR_GUEST_FIBERS
    /* Read-only counts at completed swaps, never front-buffer ownership or
       GPU timestamp/fence queries. Off by default and capped at 4096 rows. */
    if(machine.swap_work_audit && bus->voodoo_type3_packets &&
       machine.instructions>=machine.swap_work_after && machine.swap_work_reports<4096u) {
        LARGE_INTEGER now;DcsSnapshot dsp;
        if(!QueryPerformanceCounter(&now) || now.QuadPart<0 || !dcs_snapshot(&dsp))
            stop("swap-work-clock-or-DSP-observation",0);
        const WarVoodooStats draws=war_voodoo_stats(bus->voodoo_renderer);
        const WarGpuStats gpu=war_voodoo_gpu_stats(bus->voodoo_renderer);
        unsigned entities=0;
        /* Original dispatch bitmap: active slots include effects/projectiles,
           not just enemies. Never infer an enemy count from this bitmap. */
        for(unsigned n=0;n<16;++n) {
            uint32_t bits=audit_ram_word(0x19cb10u+n*4u);
            for(unsigned b=0;b<32;++b)entities+=(bits>>b)&1u;
        }
        ++machine.swap_work_reports;
        printf("PERF work sample=%u tick=%" PRIu64 " instructions=%" PRIu64
            " swaps=%u type3=%u active-slots=%u draws=%" PRIu64 " uploads=%" PRIu64
            " gpu-batches=%" PRIu64 " gpu-pixels=%" PRIu64 " spans=%" PRIu64
            " texture-bytes=%" PRIu64 " command-bytes=%" PRIu64 " readbacks=%" PRIu64
            " device-syncs=%" PRIu64 " dsp-cycles=%" PRIu64 " dsp-blocks=%u\n",
            machine.swap_work_reports,(uint64_t)now.QuadPart,machine.instructions,
            bus->voodoo_swaps,bus->voodoo_type3_packets,entities,draws.draws,draws.texture_uploads,
            gpu.hardware_batches,gpu.hardware_pixels,gpu.submission_spans,
            gpu.texture_transfer_bytes,gpu.command_transfer_bytes,gpu.framebuffer_readbacks,
            gpu.device_syncs,dsp.cycles,dsp.audio_blocks);
    }
    if (machine.swap_performance_audit && bus->voodoo_type3_packets &&
        machine.instructions>=machine.swap_performance_after &&
        machine.swap_performance_reports<machine.swap_performance_limit) {
        if (!machine.swap_performance_reports) audit_video_clock(bus,"first-observed-swap");
        unsigned width,height,stride;bool changed;
        const uint16_t *pixels=vegas_front_buffer(bus,&width,&height,&stride);
        LARGE_INTEGER now;
        if (!pixels || !QueryPerformanceCounter(&now) || now.QuadPart<0)
            stop("swap-performance-layout-or-clock",0);
        if (!machine.swap_progress.pixels) {
            machine.swap_progress.capacity=1048576u;
            machine.swap_progress.pixels=calloc(machine.swap_progress.capacity,sizeof(uint16_t));
            if (!machine.swap_progress.pixels) stop("swap-performance-allocation",0);
        }
        const size_t offset=(size_t)(pixels-bus->voodoo_framebuffer);
        if (offset>1048576u || !war_frame_progress_compare(&machine.swap_progress,
            pixels,1048576u-offset,width,height,stride,&changed))
            stop("swap-performance-rejected-layout",0);
        ++machine.swap_performance_reports;
        printf("PERF swap sample=%u tick=%" PRIu64 " instructions=%" PRIu64
            " pc=%08" PRIx32 " swaps=%u front=%u changed=%u width=%u height=%u\n",
            machine.swap_performance_reports,(uint64_t)now.QuadPart,machine.instructions,
            machine.pc,bus->voodoo_swaps,bus->voodoo_front,changed,width,height);
    }
#endif
    if (!machine.frame_aux_dir || !machine.game_frame_dir || !bus->voodoo_type3_packets ||
        (machine.campaign_capture_only && !machine.manual_session.gameplay) ||
        machine.game_frame_count>=machine.frame_capture_limit || machine.instructions<machine.frame_capture_after ||
        machine.game_swap_events%machine.frame_capture_stride) return;
    unsigned width,height,stride;
    if (!vegas_front_buffer(bus,&width,&height,&stride)) stop("frame-aux-front-layout",0);
    if (!machine.frame_aux) {
        machine.frame_aux=malloc(1048576u*sizeof(*machine.frame_aux));
        if (!machine.frame_aux) stop("frame-aux-allocation",0);
    }
    const unsigned plane=((bus->voodoo_fbi_init[2]>>11)&511u)*2048u;
    if (!war_frame_aux_copy(machine.frame_aux,1048576u,bus->voodoo_framebuffer,1048576u,plane,width,height,stride))
        stop("frame-aux-layout-rejected",0);
    machine.frame_aux_width=width; machine.frame_aux_height=height;
    machine.frame_aux_swaps=bus->voodoo_swaps; machine.frame_aux_front=bus->voodoo_front;
    machine.frame_aux_mode=bus->voodoo_fbi_draw[0x110/4];
    machine.frame_aux_instructions=machine.instructions; machine.frame_aux_valid=true;
}

static bool update_scanout(void)
{
    const VegasBus *bus=&machine.bus;
    uint32_t clut[33];
    for (unsigned n=0;n<33;++n) {
        const unsigned reset=n<32 ? (n<<3)|(n>>2) : 255;
        clut[n]=(bus->voodoo_clut_written_mask&(UINT64_C(1)<<n)) ? bus->voodoo_clut[n] : reset*0x010101u;
    }
    const bool gamma=(bus->voodoo_fbi_written&(1u<<5)) && (bus->voodoo_fbi_init[5]&(1u<<22));
    const bool changed=!machine.scanout.ready || machine.scanout.gamma!=gamma ||
        memcmp(machine.scanout.clut,clut,sizeof clut)!=0;
    if (!war_scanout_update(&machine.scanout,clut,33,gamma)) return false;
    if (changed) {
        printf("SCANOUT table gamma=%u init5=%08" PRIx32 " written=%09" PRIx64 " instructions=%" PRIu64,
               gamma,bus->voodoo_fbi_init[5],bus->voodoo_clut_written_mask,machine.instructions);
        for (unsigned n=0;n<33;++n) printf(" clut%u=%06" PRIx32,n,clut[n]);
        putchar('\n');
    }
    return true;
}
static bool finish_sound_capture(void);

#if WAR_GUEST_FIBERS
static bool cpu_gpu_profile_active(void)
{ return machine.cpu_gpu_profile && machine.instructions>=machine.cpu_gpu_profile_after; }
static uint64_t profile_tick(void)
{
    LARGE_INTEGER now;
    if(!QueryPerformanceCounter(&now) || now.QuadPart<0)stop("cpu-gpu-profile-clock",0);
    return (uint64_t)now.QuadPart;
}
static uint64_t profile_filetime(FILETIME time)
{ return ((uint64_t)time.dwHighDateTime<<32)|time.dwLowDateTime; }
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void performance_note(void)
{
    if(owner_self_enabled318)war_owner_self_note(&owner_self318,machine.instructions);
    if ((machine.owner_cpu_audit && machine.instructions<machine.owner_cpu_after) ||
        (machine.cpu_gpu_profile && !cpu_gpu_profile_active()) ||
        !machine.performance_audit || machine.performance_reports>=4096u ||
        machine.instructions<machine.performance_next) return;
    LARGE_INTEGER now;
    if (!QueryPerformanceCounter(&now) || now.QuadPart<0)
        stop("performance-counter-unavailable",0);
    ++machine.performance_reports;
    machine.performance_next=machine.instructions+UINT64_C(10000000);
    printf("PERF sample=%u tick=%" PRIu64 " instructions=%" PRIu64
           " pc=%08" PRIx32 " swaps=%u type3=%u captured-audio-frames=%u\n",
           machine.performance_reports,(uint64_t)now.QuadPart,machine.instructions,machine.pc,
           machine.bus.voodoo_swaps,machine.bus.voodoo_type3_packets,machine.audio_total_frames);
    if (machine.owner_cpu_audit) {
        FILETIME created,exited,kernel,user;ULONG64 cycles=0;
        const bool valid=GetThreadTimes(GetCurrentThread(),&created,&exited,&kernel,&user)!=0;
        const bool cycles_valid=QueryThreadCycleTime(GetCurrentThread(),&cycles)!=0;
        printf("PERF owner sample=%u tick=%" PRIu64 " instructions=%" PRIu64
            " valid=%u user-100ns=%" PRIu64 " kernel-100ns=%" PRIu64
            " cycles-valid=%u cycles=%" PRIu64
            " pace-intervals=%" PRIu64 " pace-ticks=%" PRIu64 "\n",
            machine.performance_reports,(uint64_t)now.QuadPart,machine.instructions,valid,
            valid?profile_filetime(user):0,valid?profile_filetime(kernel):0,
            cycles_valid,(uint64_t)cycles,machine.cpu_pace_intervals,machine.cpu_pace_wait_ticks);
    }
    if(cpu_gpu_profile_active()) {
        const WarRenderStats renderer=war_voodoo_render_stats(machine.bus.voodoo_renderer);
        FILETIME created,exited,main_kernel,main_user,process_kernel,process_user;
        if(!renderer.clock_valid || !GetThreadTimes(GetCurrentThread(),&created,&exited,&main_kernel,&main_user) ||
           !GetProcessTimes(GetCurrentProcess(),&created,&exited,&process_kernel,&process_user))
            stop("cpu-gpu-profile-cpu-times",0);
        printf("PERF stages sample=%u tick=%" PRIu64 " instructions=%" PRIu64 " gameplay=%u"
            " dsp-ticks=%" PRIu64 " audio-ticks=%" PRIu64 " device-other-ticks=%" PRIu64
            " device-render-ticks=%" PRIu64 " renderer-union-ticks=%" PRIu64
            " dsp-calls=%" PRIu64 " device-calls=%" PRIu64
            " main-user-100ns=%" PRIu64 " main-kernel-100ns=%" PRIu64
            " process-user-100ns=%" PRIu64 " process-kernel-100ns=%" PRIu64 "\n",
            machine.performance_reports,(uint64_t)now.QuadPart,machine.instructions,machine.manual_session.gameplay,
            machine.stage_profile.dsp_ticks,machine.stage_profile.audio_ticks,machine.stage_profile.device_ticks,
            machine.stage_profile.device_render_ticks,renderer.outer_command_ticks,
            machine.stage_profile.dsp_calls,machine.stage_profile.device_calls,
            profile_filetime(main_user),profile_filetime(main_kernel),profile_filetime(process_user),profile_filetime(process_kernel));
    }
}
#endif

#if WAR_GUEST_FIBERS
static void note_phase_context221(void)
{
    if(!machine.phase_audit)return;
    DcsSnapshot snapshot={0};
    const bool valid=machine.bus.dcs_firmware && dcs_snapshot(&snapshot);
    war_phase_context(machine.instructions,machine.pc,machine.bus.voodoo_swaps,
        machine.manual_session.gameplay,machine.live_view.pace_start_tick,snapshot.cycles,valid);
}
#endif
static void observed_dcs_run_phase_body(double seconds)
{
#if WAR_GUEST_FIBERS
    if(cpu_gpu_profile_active()) {
        const uint64_t start=profile_tick();
        dcs_run(seconds);
        if(!war_profile_add(&machine.stage_profile.dsp_ticks,start,profile_tick()) ||
           machine.stage_profile.dsp_calls==UINT64_MAX)stop("cpu-gpu-profile-overflow",0);
        ++machine.stage_profile.dsp_calls;
        return;
    }
#endif
    dcs_run(seconds);
}
#if WAR_GUEST_FIBERS
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void observed_dcs_audit656(double seconds)
{
    const uint64_t token=war_phase_dsp_sample();
    observed_dcs_run_phase_body(seconds);war_phase_leave(WPA_DSP,token);
}
#endif

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void observed_dcs_run(double seconds)
{
#if WAR_GUEST_FIBERS
    /* CLI audit flags are immutable for the session. Disabled phase helpers
       are no-ops; normal play calls the same original DSP directly. */
    if(!machine.phase_audit && !machine.cpu_gpu_profile) { dcs_run(seconds);return; }
    observed_dcs_audit656(seconds);
#else
    observed_dcs_run_phase_body(seconds);
#endif
}
static void capture_sound_body(void)
{
    bool live_audio=false;
#if WAR_GUEST_FIBERS
    live_audio=(machine.live_enabled || machine.no_live_audio) && !machine.live_view.audio.failed;
#endif
    if (!live_audio && (!machine.audio_path || machine.audio_total_frames>=machine.audio_frame_limit)) return;
    int16_t pcm[256 * 2];
    int rate;
    int frames;
    while ((frames = dcs_audio(pcm, 256, &rate)) > 0) {
#if WAR_GUEST_FIBERS
        /* Observe original PCM delivery only. Off by default; at most 4096
           records after the existing audio capture window. No device opens. */
        if ((!machine.cpu_gpu_profile || cpu_gpu_profile_active()) &&
            machine.performance_audit && machine.pcm_arrival_reports<4096u &&
            machine.instructions>=machine.audio_capture_after) {
            LARGE_INTEGER now; DcsSnapshot snapshot;
            if (!QueryPerformanceCounter(&now) || now.QuadPart<0 ||
                !dcs_snapshot(&snapshot)) stop("pcm-arrival-clock-unavailable",0);
            ++machine.pcm_arrival_reports;
            printf("PERF pcm index=%u tick=%" PRIu64 " instructions=%" PRIu64
                   " frames=%d rate=%d dsp-cycles=%" PRIu64 " blocks=%u queued=%u\n",
                   machine.pcm_arrival_reports,(uint64_t)now.QuadPart,
                   machine.instructions,frames,rate,snapshot.cycles,
                   snapshot.audio_blocks,snapshot.audio_queued);
        }
        if(machine.phase_audit) { note_phase_context221();war_phase_pcm((unsigned)frames,(unsigned)rate); }
        if (live_audio && !war_audio_enqueue(&machine.live_view.audio,pcm,(unsigned)frames,(unsigned)rate,
                machine.live_view.options.volume,machine.live_view.options.muted)) {
            machine.live_view.audio.failed=true; live_audio=false;
            printf("HOST audio-unavailable instructions=%" PRIu64 " rate=%d original-DSP-continues\n",machine.instructions,rate);
        }
#endif
        if (!machine.audio_path || machine.audio_total_frames>=machine.audio_frame_limit) continue;
        /* Drain earlier output so a delayed capture cannot include old ring
           contents. This observes PCM only and never changes DSP execution. */
        if (machine.instructions < machine.audio_capture_after ||
            (machine.campaign_capture_only && !machine.manual_session.gameplay)) continue;
        const unsigned remaining = machine.audio_frame_limit - machine.audio_total_frames;
        if ((unsigned)frames > remaining) frames = (int)remaining;
        if (rate <= 0 || rate > 192000)
            stop("unexpected-dcs-capture-sample-rate", (unsigned)rate);
        if (machine.audio_rate && machine.audio_rate != (unsigned)rate) {
            if (!finish_sound_capture()) stop("dcs-capture-finalize-failed", 0);
            machine.audio = NULL;
            machine.audio_rate = machine.audio_frames = machine.audio_peak = 0;
            if (++machine.audio_segments >= 64u) {
                if (!machine.continue_after_capture_limit) stop("dcs-capture-segment-limit", machine.audio_segments);
                printf("CAPTURE audio-segment-limit instructions=%" PRIu64 " recording-ended execution-continues\n", machine.instructions);
                machine.audio_path = NULL;
                return;
            }
        }
        if (!machine.audio) {
            const uint8_t reserved[44] = {0};
            char segment[1024];
            const char *path = machine.audio_path;
            if (machine.audio_segments) {
                const int n = snprintf(segment, sizeof segment, "%s.part-%03u.wav",
                                       machine.audio_path, machine.audio_segments);
                if (n < 0 || (size_t)n >= sizeof segment) stop("dcs-capture-path-too-long", 0);
                path = segment;
            }
            machine.audio = fopen(path, "wb");
            if (!machine.audio || fwrite(reserved, 1, sizeof reserved, machine.audio) != sizeof reserved)
                stop("dcs-capture-open-failed", 0);
            printf("DCS2 PCM segment=%u rate=%d instructions=%" PRIu64 " pc=%08" PRIx32 "\n",
                   machine.audio_segments, rate, machine.instructions, machine.pc);
        }
        machine.audio_rate = (unsigned)rate;
        for (int i = 0; i < frames * 2; ++i) {
            const unsigned magnitude = (unsigned)abs(pcm[i]);
            if (magnitude > machine.audio_peak) machine.audio_peak = magnitude;
        }
        if (fwrite(pcm, 4, (size_t)frames, machine.audio) != (size_t)frames)
            stop("dcs-capture-write-failed", 0);
        machine.audio_frames += (unsigned)frames;
        machine.audio_total_frames += (unsigned)frames;
        if (machine.audio_total_frames>=machine.audio_frame_limit && !live_audio) break;
    }
}

static void capture_sound(void)
{
#if WAR_GUEST_FIBERS
    if(cpu_gpu_profile_active()) {
        const uint64_t start=profile_tick();
        capture_sound_body();
        if(!war_profile_add(&machine.stage_profile.audio_ticks,start,profile_tick()))stop("cpu-gpu-profile-overflow",0);
        return;
    }
#endif
    capture_sound_body();
}
static bool finish_sound_capture(void)
{
    if (!machine.audio) return true;
    const uint32_t bytes = machine.audio_frames * 4;
    const uint32_t header[] = {
        0x46464952, bytes + 36, 0x45564157, 0x20746d66, 16, 0x00020001,
        machine.audio_rate, machine.audio_rate * 4, 0x00100004, 0x61746164, bytes
    };
    const bool ok = fseek(machine.audio, 0, SEEK_SET) == 0 &&
                    fwrite(header, 1, sizeof header, machine.audio) == sizeof header;
    const int close_status = fclose(machine.audio);
    printf("DCS2 guest PCM frames=%u rate=%u peak=%u\n",
           machine.audio_frames, machine.audio_rate, machine.audio_peak);
    return close_status == 0 && ok;
}

static void advance_devices_body(void)
{
#if WAR_GUEST_FIBERS
    if(machine.phase_audit && machine.instructions-machine.phase_poll_last>=65536u) {
        machine.phase_poll_last=machine.instructions;note_phase_context221();war_phase_poll(&machine.live_view.audio);
    }
    if ((machine.live_enabled || machine.hidden_host_maintenance) && !machine.shutting_down &&
        (machine.hidden_legacy_maintenance || war_host_poll_due(&machine.live_poll_cadence,machine.instructions))) {
        if(machine.host_maintenance_calls==UINT64_MAX)stop("host-maintenance-counter-overflow",0);
        ++machine.host_maintenance_calls;
        war_live_pump_periodic(&machine.live_view);
        if (machine.live_view.closed) stop("manual-window-closed", 0);
        WarRendererTarget requested;
        if(war_live_take_renderer_backend(&machine.live_view,&requested) &&
           !vegas_select_renderer_backend(&machine.bus,requested))stop("host-renderer-selection-failure",0);
        const bool active=war_voodoo_gpu_stats(machine.bus.voodoo_renderer).active;
        war_live_renderer_backend_status(&machine.live_view,!active?WAR_RENDER_SOFTWARE:
            war_voodoo_gpu_backend(machine.bus.voodoo_renderer)==WAR_GPU_D3D12?WAR_RENDER_D3D12:WAR_RENDER_D3D11);
    }
#endif
#if WAR_GUEST_FIBERS
    if (machine.realtime_cpu_pacing && !machine.shutting_down &&
        machine.instructions-machine.cpu_pace_clock.last_steps>=65536u) {
        LARGE_INTEGER now;uint64_t due;
        if (!QueryPerformanceCounter(&now) || now.QuadPart<0)
            stop("headless-cpu-pacing-clock",0);
        if(headless_guest_pacing) {
            if(!war_precision_deadline(machine.performance_start_tick,machine.instructions,
                machine.performance_frequency,&due))stop("headless-absolute-pacing-clock",0);
            machine.cpu_pace_clock.last_steps=machine.instructions;
        } else if(!war_cpu_pace_deadline(&machine.cpu_pace_clock,(uint64_t)now.QuadPart,
                machine.performance_frequency,machine.instructions,&due))
            stop("headless-cpu-pacing-clock",0);
        ++machine.cpu_pace_intervals;
        const uint64_t started=(uint64_t)now.QuadPart;
        while ((uint64_t)now.QuadPart<due) {
            /* Yield only this headless process. No global timer/power change. */
            if(headless_guest_pacing) {
                if(headless_legacy_pacing)Sleep(1);
                else if(!war_precision_step(&headless_pacing_wait,due-(uint64_t)now.QuadPart,machine.performance_frequency))
                    stop("headless-precise-pacing-wait",0);
            } else Sleep(0);
            if (!QueryPerformanceCounter(&now) || now.QuadPart<0 || (uint64_t)now.QuadPart<started)
                stop("headless-cpu-pacing-clock",0);
        }
        const uint64_t waited=(uint64_t)now.QuadPart-started;
        if (machine.cpu_pace_wait_ticks>UINT64_MAX-waited) stop("headless-cpu-pacing-overflow",0);
        machine.cpu_pace_wait_ticks+=waited;
        machine.cpu_pace_clock.last_tick=(uint64_t)now.QuadPart;
    }
#endif
    const unsigned displayed = machine.bus.voodoo_front;
    bool cached743=false;
#if WAR_GUEST_FIBERS
    cached743=machine.fifo_read743 && !machine.shutting_down && !machine.trace_detail &&
        !machine.phase_audit && !machine.cpu_gpu_profile && !machine.live_realtime_audio &&
        machine.instructions<machine.board_deadline743;
#endif
    if(!cached743) {
    const uint64_t elapsed = machine.instructions - machine.devices_last_step;
    machine.devices_last_step = machine.instructions;
    ++machine.board_full743;
    const WarIde *ide = &machine.bus.ide;
    const uint64_t prior_dma_reads = ide->dma_reads;
    vegas_advance(&machine.bus, elapsed);
    if (ide->dma_reads != prior_dma_reads &&
        (ide->dma_reads <= 16 || machine.trace_detail || machine.asset_capture_dir ||
         (machine.afsys_mounted && ide->dma_reads - machine.dma_reads_at_mount <= 32)))
        printf("IDE DMA lba=%" PRIu32 " count=%u guest-ram-fnv1a64=%016" PRIx64 "\n",
               ide->last_lba - ide->last_dma_count + 1, ide->last_dma_count, ide->last_dma_fnv);
    if (machine.bus.timekeeper_reset_pending && !machine.shutting_down)
        stop("timekeeper-watchdog-reset", 0);
    if (machine.bus.voodoo_fifo_failed && !machine.shutting_down)
        stop("voodoo-command-packet", machine.bus.voodoo_fifo_fault);
    if (displayed != machine.bus.voodoo_front) {
#if WAR_GUEST_FIBERS
        if(machine.phase_audit)note_phase_context221();
#endif
        if (!war_voodoo_flush(machine.bus.voodoo_renderer)) stop("host-raster-drain-failure",0);
        unsigned width, height, stride;
        bool scanout_needed=machine.game_frame_dir!=NULL;
#if WAR_GUEST_FIBERS
        scanout_needed=scanout_needed || machine.live_enabled || machine.hidden_display_maintenance;
#endif
        if (scanout_needed && !update_scanout())
            stop("scanout-table-rejected",0);
#if WAR_GUEST_FIBERS
        if (machine.live_enabled || machine.hidden_display_maintenance) {
            war_live_note_game_frames(&machine.live_view,machine.bus.voodoo_type3_packets!=0);
            war_live_note_guest_progress(&machine.live_view,machine.instructions);
            const uint16_t *pixels = vegas_front_buffer(&machine.bus, &width, &height, &stride);
            if (pixels && !war_live_present(&machine.live_view, pixels, (size_t)stride * height, width, height, stride,&machine.scanout))
                stop("live-framebuffer-copy-failed", 0);
            if(machine.hidden_display_maintenance) {
                /* Explicit silent/offscreen fixture only. Never show a window,
                   acquire input, alter the guest tape or pace execution. */
                if(machine.live_view.visible || IsWindowVisible(machine.live_view.window) ||
                   machine.live_view.captured || machine.live_view.clip_owned || machine.live_view.audio.device)
                    stop("hidden-display-ownership-failed",0);
                SendMessageA(machine.live_view.window,WM_PAINT,0,0);
            }
        }
#endif
        /* Diagnostic-only second capture window. Original rendering and
           game state remain unchanged; total captures stay bounded. */
        if(machine.frame_resume_after && !machine.frame_resumed &&
           machine.instructions>=machine.frame_resume_after) {
            machine.frame_resumed=true;
            machine.frame_capture_limit*=2u;
            machine.frame_capture_after=machine.frame_resume_after;
        }
        const uint64_t event = machine.game_swap_events;
        if (machine.game_frame_dir && machine.bus.voodoo_type3_packets) ++machine.game_swap_events;
        if (machine.game_frame_dir && machine.bus.voodoo_type3_packets &&
            (!machine.campaign_capture_only || machine.manual_session.gameplay) &&
            machine.game_frame_count < machine.frame_capture_limit &&
            machine.instructions >= machine.frame_capture_after && event % machine.frame_capture_stride == 0) {
            char path[1024];
            const unsigned frame = machine.game_frame_count++;
            const int count = snprintf(path, sizeof path, "%s/guest-scene-swap-%04u.bmp", machine.game_frame_dir, frame);
            const uint16_t *pixels = vegas_front_buffer(&machine.bus, &width, &height, &stride);
            if (count < 0 || (unsigned)count >= sizeof path || !save_framebuffer(path, pixels, width, height, stride))
                stop("game-frame-capture-failed", frame);
            printf("FRAME guest-scene index=%u pc=%08" PRIx32 " instructions=%" PRIu64
                   " type3=%u swaps=%u pixels-out=%u swap-event=%" PRIu64 " path=%s\n", frame, machine.pc, machine.instructions,
                   machine.bus.voodoo_type3_packets, machine.bus.voodoo_swaps,
                   war_voodoo_counter(machine.bus.voodoo_renderer, 0x15c), event, path);
            const int display_count=snprintf(path,sizeof path,"%s/guest-scene-swap-%04u.scanout.bmp",machine.game_frame_dir,frame);
            if (display_count<0 || (unsigned)display_count>=sizeof path || !save_scanout(path,pixels,width,height,stride))
                stop("game-scanout-capture-failed",frame);
            printf("SCANOUT frame index=%u instructions=%" PRIu64 " gamma=%u path=%s\n",
                   frame,machine.instructions,machine.scanout.gamma,path);
            if (machine.frame_aux_dir) {
                if (!machine.frame_aux_valid || width!=machine.frame_aux_width || height!=machine.frame_aux_height ||
                    machine.frame_aux_swaps!=machine.bus.voodoo_swaps || machine.frame_aux_front!=machine.bus.voodoo_front)
                    stop("frame-aux-swap-mismatch",frame);
                const int n=snprintf(path,sizeof path,"%s/guest-scene-swap-%04u.aux.bin",machine.frame_aux_dir,frame);
                if (n<0 || (unsigned)n>=sizeof path) stop("frame-aux-path",frame);
                FILE *out=fopen(path,"wbx");
                const uint32_t header[12]={0x58554157u,1,12,width,height,machine.frame_aux_swaps,
                    machine.frame_aux_front,machine.frame_aux_mode,machine.pc,
                    (uint32_t)machine.frame_aux_instructions,(uint32_t)(machine.frame_aux_instructions>>32),width*height*2u};
                if (!out) stop("frame-aux-open",frame);
                const bool ok=fwrite(header,sizeof(*header),12,out)==12 &&
                    fwrite(machine.frame_aux,sizeof(*machine.frame_aux),(size_t)width*height,out)==(size_t)width*height;
                const int closed=fclose(out);
                if (!ok || closed) stop("frame-aux-write",frame);
                printf("FRAME auxiliary index=%u swaps=%u instructions=%" PRIu64 " path=%s\n",
                    frame,machine.frame_aux_swaps,machine.frame_aux_instructions,path);
                machine.frame_aux_valid=false;
            }
        }
        if (machine.scanout_path) {
            const uint16_t *pixels = vegas_front_buffer(&machine.bus, &width, &height, &stride);
            if (!save_framebuffer(machine.scanout_path, pixels, width, height, stride))
                stop("scanout-capture-failed", 0);
            printf("VOODOO2 captured original scanout rgb565 width=%u height=%u\n", width, height);
            machine.scanout_path = NULL;
        }
        if (machine.console_path && machine.bus.voodoo_console_writes) {
            const uint16_t *pixels = vegas_front_buffer(&machine.bus, &width, &height, &stride);
            if (!save_framebuffer(machine.console_path, pixels, width, height, stride))
                stop("console-capture-failed", 0);
            printf("VOODOO2 captured guest console rgb565 width=%u height=%u writes=%u\n",
                   width, height, machine.bus.voodoo_console_writes);
            machine.console_path = NULL;
        }
    }
    } else ++machine.board_cached743;
    const uint64_t dsp_elapsed743=machine.instructions-machine.dsp_last_step743;
    machine.dsp_last_step743=machine.instructions;
    if (machine.bus.dcs_firmware && machine.bus.dcs_reset_seen) {
        bool audio_needed=machine.audio_path!=NULL;
#if WAR_GUEST_FIBERS
        audio_needed=audio_needed || ((machine.live_enabled || machine.no_live_audio) && !machine.live_view.audio.failed);
        if ((machine.live_enabled || machine.offscreen_realtime_audio) &&
            machine.live_realtime_audio && !machine.shutting_down) {
            LARGE_INTEGER now;uint32_t cycles;
            if (!QueryPerformanceCounter(&now) || now.QuadPart<0 ||
                !war_live_dsp_advance(&machine.live_dsp_clock,(uint64_t)now.QuadPart,
                    machine.live_enabled?machine.live_view.display_frequency:machine.performance_frequency,&cycles))
                stop("host-live-dsp-clock-unavailable",0);
            /* Independent original 16MHz DSP clock. All execution stays on
               the owning thread, and original mailbox/IRQ callbacks remain.
               Drain PCM between <=8ms slices so a slow render cannot overrun
               the board/host rings. No resampling or replacement audio. */
            WarDspEnvironment environment;
            if (!war_dsp_environment_begin(&environment,cycles)) stop("host-live-dsp-fp-unavailable",0);
            while (cycles) {
                const uint32_t chunk=cycles>128000u?128000u:cycles;
                observed_dcs_run((double)chunk/16000000.0);cycles-=chunk;
                if (audio_needed) capture_sound();
            }
            if (!war_dsp_environment_end(&environment)) stop("host-live-dsp-fp-restore-failed",0);
        } else
#endif
        {
        observed_dcs_run((double)dsp_elapsed743 / 250000000.0);
        if (audio_needed && !machine.shutting_down && machine.instructions >= machine.next_audio_poll) {
            capture_sound();
            machine.next_audio_poll = machine.instructions + 65536u;
        }
        }
    }
    if(!cached743) {
        const uint64_t distance743=machine.fifo_read743?fifo_event_distance743(&machine.bus):0;
        machine.board_deadline743=distance743<=UINT64_MAX-machine.instructions?
            machine.instructions+distance743:UINT64_MAX;
    }
}

#if WAR_GUEST_FIBERS
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void advance_devices_profile656(void)
{
    const WarCpuGpuProfile before=machine.stage_profile;
    const uint64_t renderer_before=war_voodoo_render_stats(machine.bus.voodoo_renderer).outer_command_ticks;
    const uint64_t start=profile_tick();
    advance_devices_body();
    const uint64_t end=profile_tick();
    const uint64_t renderer_after=war_voodoo_render_stats(machine.bus.voodoo_renderer).outer_command_ticks;
    uint64_t other;
    if(end<start || renderer_after<renderer_before ||
       !war_profile_device_other(&before,&machine.stage_profile,end-start,renderer_after-renderer_before,&other) ||
       !war_profile_add(&machine.stage_profile.device_ticks,0,other) ||
       !war_profile_add(&machine.stage_profile.device_render_ticks,0,renderer_after-renderer_before) ||
       machine.stage_profile.device_calls==UINT64_MAX)stop("cpu-gpu-profile-overlap-or-overflow",0);
    ++machine.stage_profile.device_calls;
}
#endif

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void advance_devices(void)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
#if WAR_GUEST_FIBERS
    if(cpu_gpu_profile_active()) advance_devices_profile656();
    else advance_devices_body();
    /* The sampler owns its own cadence and must still see every call.
       Ordinary PERF output cannot do work before its original deadline. */
    if(owner_self_enabled318 || (machine.performance_audit &&
       machine.instructions>=machine.performance_next))performance_note();
#else
    advance_devices_body();
#endif
}

static uint32_t pending_cause(void)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    const uint32_t pending = (vegas_irq_pins(&machine.bus) << 10) |
                             (machine.timer.interrupt_pending ? 0x8000u : 0);
    return machine.cause | pending;
}

#if !WAR_IMAGE_IS_FIXTURE
static void enter_exception(uint32_t pc, unsigned code)
{
    const uint32_t vector = 0x80000180u;
    if (machine.status & (1u << 22)) {
        stop("boot-exception-vector-unavailable", machine.status);
    }
    if (war_load(S32(vector), 8) != WAR_IRQ_VECTOR_BYTES) {
        stop("unexpected-installed-exception-vector", vector);
    }
#if WAR_GUEST_FIBERS
    machine.exception_process = (uint32_t)war_load(S32(XINU_CURRENT_PID), 4);
    machine.exception_sp = U32(machine.cpu.r29);
#endif
    machine.cp0[14] = pc;
    machine.exception_resume_pc = code == 8 ? pc + 4 : pc;
    machine.cause = (machine.cause & 0x300u) | (code << 2);
    machine.status |= 2;
    machine.exception_active = true;
    refresh_fast_step_boundary();
    machine.syscall_active = code == 8;
    if (!code) ++machine.irq_reports;
    if ((code || machine.trace_detail || machine.irq_reports <= 3) &&
        (code!=8 || session_trace_take(0)))
        printf("%s enter cause=%08" PRIx32 " status=%08" PRIx32
               " epc=%08" PRIx32 " vector=%08" PRIx32 "\n",
               code ? "SYSCALL" : "IRQ", pending_cause(), machine.status, pc, vector);
    installed_irq_vector(machine.bus.ram, &machine.cpu);
    if (machine.exception_active) {
        stop("unexpected-exception-return", machine.cp0[14]);
    }
    machine.pc = pc;
}

static void enter_interrupt(uint32_t next_pc)
{
    advance_devices();
    if (pending_cause() & machine.status & 0xff00u) enter_exception(next_pc, 0);
}
#endif

void recomp_syscall_handler(uint8_t *rdram, recomp_context *ctx, uint32_t pc)
{
#if WAR_IMAGE_IS_FIXTURE
    (void)rdram;
    (void)ctx;
    stop("unmodeled-syscall", pc);
#else
    if (pc != 0x800114c8u || machine.exception_active || (machine.status & 6u))
        stop("unmodeled-syscall", pc);
    enter_exception(pc, 8);
    guts_scheduler_syscall_return(rdram, ctx);
#endif
}

void war_batch_count_delay(recomp_context *ctx)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    if (machine.unbatched_delay || machine.profile || machine.trace_detail ||
        !machine.first_count || ctx->r3 != S32(machine.timer.count) ||
        ctx->r4 != S32(ctx->r4)) return;

    const uint32_t delta = machine.timer.count - U32(ctx->r2);
    const uint32_t target = U32(ctx->r4);
    const uint64_t start = machine.instructions;
    if (delta >= target || start >= machine.instruction_limit) return;

    /* End before the next device tick, interrupt poll or instruction limit. */
    uint64_t end = start | UINT64_C(0xffff);
    if (machine.instruction_limit < end) end = machine.instruction_limit;
    if (!machine.exception_active && (machine.status & 7u) == 1u) {
        if ((machine.cause & machine.status & 0x300u) || machine.next_irq_poll <= start) return;
        if (machine.next_irq_poll < end) end = machine.next_irq_poll;
    }

    /* Count increments every two instructions. Leave the terminal loop to the guest. */
    const uint64_t max_steps = 2 * (uint64_t)(target - delta - 1) + 1 - (start & 1);
    uint64_t steps = end - start;
    if (steps > max_steps) steps = max_steps;
    steps -= steps % 5;
    if (!steps) return;
    machine.instructions += steps;
    machine.batched_delay_steps += steps;
    r5000_timer_advance(&machine.timer, machine.instructions / 2 - start / 2);
    if(machine.deferred_count)machine.count_epoch=machine.instructions;
    ctx->r1 = 1;
    ctx->r3 = S32(machine.timer.count);
}

static void report_qio_open(gpr address)
{
    const uint32_t virtual = U32(address);
    if ((virtual & 0xdfffffffu) >= 0x80800000u ||
        (virtual & 0xdfffffffu) < 0x80000000u) return;
    const uint32_t offset = virtual & 0x1fffffffu;
    if (offset > VEGAS_RAM_SIZE - 128) return;
    const uint8_t *path = machine.bus.ram + offset;
    for (unsigned i = 0; i < 128; ++i) {
        if (path[i] == 0) {
            if (i) printf("QIO open path=%.*s\n", (int)i, (const char *)path);
            if (war_manual_world(&machine.manual_session,path,i)) {
                printf("CONTEXT original-campaign-world instructions=%" PRIu64 " path=%.*s\n",machine.instructions,(int)i,(const char *)path);
#if WAR_GUEST_FIBERS
                if (machine.live_enabled) {
                    win32_input_set_character_selection(&machine.live_view.input,false);
                    /* Reset stale axes at a world boundary. The first class-5
                       actor can appear well after the player has control. */
                    win32_input_set_positional_mouse(&machine.live_view.input,false);
                    win32_input_set_positional_mouse(&machine.live_view.input,true);
                }
#endif
            }
            return;
        }
        if (path[i] < 32 || path[i] > 126) return;
    }
}

static void capture_asset_read(uint32_t name_address, uint32_t buffer, uint32_t byte_count, uint32_t file_offset)
{
    if (!machine.asset_capture_dir || !byte_count) return;
    if (byte_count > 16u * 1024u * 1024u)
        stop("asset-capture-limit", byte_count);
    if (machine.asset_captures >= 512u) {
        if (!machine.continue_after_capture_limit) stop("asset-capture-limit", byte_count);
        if (!machine.asset_capture_exhausted) {
            printf("CAPTURE asset-limit count=%u instructions=%" PRIu64 " resource-capture-ended DMA-audit-continues\n",machine.asset_captures,machine.instructions);
            machine.asset_capture_exhausted=true;
        }
        return;
    }
    uint32_t offset;
    const uint32_t pa = physical(S32(buffer), 1, false);
    if (!vegas_ram_offset(&machine.bus, pa, byte_count, &offset))
        stop("asset-capture-invalid-buffer", buffer);
    char name[128];
    size_t length;
    for (length = 0; length < sizeof name; ++length) {
        const unsigned ch = (unsigned)war_load(S32(name_address + (uint32_t)length), 1);
        name[length] = (char)ch;
        if (!ch) break;
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '/' || ch == '.' || ch == '_' || ch == '-'))
            stop("asset-capture-invalid-name", ch);
    }
    if (length == sizeof name) stop("asset-capture-name-too-long", length);
    char filename[1024];
    const int n = snprintf(filename, sizeof filename, "%s/guest-file-%03u.bin",
                           machine.asset_capture_dir, machine.asset_captures);
    if (n < 0 || (size_t)n >= sizeof filename) stop("asset-capture-path-too-long", 0);
    FILE *file = fopen(filename, "wb");
    if (!file) stop("asset-capture-open-failed", 0);
    const size_t bytes = fwrite(machine.bus.ram + offset, 1, byte_count, file);
    const int closed = fclose(file);
    if (bytes != byte_count || closed) stop("asset-capture-write-failed", bytes);
    printf("ASSET captured id=%03u bytes=%" PRIu32 " offset=%" PRIu32
           " address=%08" PRIx32 " path=%s\n",
           machine.asset_captures++, byte_count, file_offset, buffer, name);
}

#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline void war_step_clock(uint32_t pc)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    ++machine.instructions;
    /* Slow step owns the current tick at its original post-device point. */
    if(machine.deferred_count)machine.count_epoch=machine.instructions;
    if (machine.profile && (machine.instructions & 0x3ffffu) == 0 &&
        machine.profile_count < sizeof machine.profile_pc / sizeof machine.profile_pc[0]) {
        machine.profile_pc[machine.profile_count++] = pc;
    }
    if (machine.instructions > machine.instruction_limit) {
        stop("instruction-budget", machine.instructions);
    }
    if ((machine.instructions & 0xffffu) == 0) {
#if WAR_GUEST_FIBERS
        if (machine.live_enabled && !war_live_pace(&machine.live_view,machine.instructions))
            stop("host-live-pacing-unavailable",machine.instructions);
#endif
        advance_devices();
    }
    if ((machine.instructions & 1) == 0) {
        r5000_timer_tick(&machine.timer);
    }
    refresh_fast_step_boundary();
}

#if defined(__GNUC__)
__attribute__((noinline, cold))
#endif
static void war_step_observed(uint32_t pc, unsigned delay_slot)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    machine.pc = pc;
#if !WAR_IMAGE_IS_FIXTURE
    trace_scene_calls(pc);
    if (!delay_slot && pc==0x80039160u && machine.position_audit &&
        (!machine.campaign_capture_only || machine.manual_session.gameplay) &&
        machine.instructions>=machine.position_after && machine.instructions>=machine.aim_next &&
        machine.aim_reports<machine.position_limit) {
        size_t sp,x,y;
        if (war_position_span(machine.bus.ram,VEGAS_RAM_SIZE,U32(machine.cpu.r29),0x4cu,&sp)) {
            const uint32_t xp=audit_ram_word((uint32_t)sp+0x44u), yp=audit_ram_word((uint32_t)sp+0x48u);
            if (war_position_span(machine.bus.ram,VEGAS_RAM_SIZE,xp,4,&x) &&
                war_position_span(machine.bus.ram,VEGAS_RAM_SIZE,yp,4,&y)) {
                ++machine.aim_reports;
                machine.aim_next=machine.instructions+UINT64_C(10000000);
                printf("AIM original-output pc=%08" PRIx32 " instructions=%" PRIu64
                       " caller-return=%08" PRIx32 " adc-x=%u adc-y=%u normalized-x=%08" PRIx32
                       " normalized-y=%08" PRIx32 " x-pointer=%08" PRIx32 " y-pointer=%08" PRIx32
                       " x-float=%08" PRIx32 " y-float=%08" PRIx32 " demo=%08" PRIx32 "\n",
                       pc,machine.instructions,audit_ram_word((uint32_t)sp+0x28u),
                       machine.bus.adc_inputs[0],machine.bus.adc_inputs[1],
                       audit_ram_word(0x13cc98u),audit_ram_word(0x13cc9cu),xp,yp,
                       audit_ram_word((uint32_t)x),audit_ram_word((uint32_t)y),audit_ram_word(0x12c598u));
            }
        }
    }
    if (!delay_slot && pc==0x80012460u && machine.manual_session.world_seen && !machine.manual_session.gameplay) {
        size_t offset;
        const uint32_t actor=U32(machine.cpu.r17);
        if (war_position_span(machine.bus.ram,VEGAS_RAM_SIZE,actor,0x18u,&offset) &&
            war_manual_actor(&machine.manual_session,war_position_word(machine.bus.ram+offset+0x14u))) {
            printf("CONTEXT original-campaign-actor pc=%08" PRIx32 " instructions=%" PRIu64 " actor=%08" PRIx32 " class=5 owner=0\n",pc,machine.instructions,actor);
#if WAR_GUEST_FIBERS
            if (machine.live_enabled) win32_input_set_positional_mouse(&machine.live_view.input,true);
#endif
        }
    }
    if (!delay_slot && pc==0x80012460u) trace_original_position();
    if (!delay_slot && machine.position_audit &&
        (pc==0x8007697cu || pc==0x800769b8u)) trace_original_motion(pc);
    if (!delay_slot && pc==0x80085ac8u) trace_emitter_source();
    if (!delay_slot && pc == 0x80012284u && machine.entity_kind_reports < 16u) {
        const uint32_t record = U32(machine.cpu.r17), offset = record & 0x1fffffffu;
        ++machine.entity_kind_reports;
        if (offset <= VEGAS_RAM_SIZE - 0x18u) {
            const uint32_t fields = audit_ram_word(offset + 0x14u);
            printf("ENTITY original-kind pc=%08" PRIx32 " instructions=%" PRIu64
                   " record=%08" PRIx32 " flags=%02x kind=%02x class=%02x owner=%02x\n",
                   pc, machine.instructions, record, fields & 0xffu, (fields >> 8)&0xffu,
                   (fields >> 16)&0xffu, fields >> 24);
        } else {
            printf("ENTITY original-kind unreadable record=%08" PRIx32 "\n", record);
        }
    }
    /* Read-only observations at the original selection update and queue call.
       Addresses follow the original stores at 8005772C and 80057788. */
    if (!delay_slot && machine.replay_enabled && pc == 0x80057794u &&
        machine.selection_reports < 64u) {
        const uint32_t group = audit_ram_word(0x121bb8u);
        const uint32_t character = audit_ram_word(0x1c8374u);
        if (!machine.selection_reports || group != machine.last_selection_group ||
            character != machine.last_selection_character) {
            machine.last_selection_group = group;
            machine.last_selection_character = character;
            ++machine.selection_reports;
            printf("SELECTION original-state pc=%08" PRIx32 " instructions=%" PRIu64
                   " group=%08" PRIx32 " character=%08" PRIx32 " input=%08" PRIx32 "\n",
                   pc, machine.instructions, group, character,
                   audit_ram_word(WAR_GUTS_FILTERED_INPUT_OFFSET));
            printf("SELECTION original-ADC raw-x=%u raw-y=%u x-sample=%u x-min=%u x-max=%u"
                   " y-sample=%u y-min=%u y-max=%u flags=%08" PRIx32 "\n",
                   machine.bus.adc_inputs[0], machine.bus.adc_inputs[1],
                   (unsigned)(audit_ram_word(0x12bc48u)>>16),
                   (unsigned)(audit_ram_word(0x12bc50u)>>16),
                   (unsigned)(audit_ram_word(0x12bc4cu)&0xffffu),
                   (unsigned)(audit_ram_word(0x12bc58u)>>16),
                   (unsigned)(audit_ram_word(0x12bc60u)>>16),
                   (unsigned)(audit_ram_word(0x12bc5cu)&0xffffu), audit_ram_word(0x13b53cu));
        }
    }
    if (!delay_slot && machine.replay_enabled && pc == 0x800578dcu &&
        machine.selection_submit_reports < 8u) {
        ++machine.selection_submit_reports;
        printf("SELECTION original-submit pc=%08" PRIx32 " instructions=%" PRIu64
               " packet=%08" PRIx32 " group=%08" PRIx32 " character=%08" PRIx32
               " input=%08" PRIx32 "\n", pc, machine.instructions, U32(machine.cpu.r4),
               audit_ram_word(0x121bb8u), audit_ram_word(0x1c8374u),
               audit_ram_word(WAR_GUTS_FILTERED_INPUT_OFFSET));
    }
    if (pc == 0x80054430u && !delay_slot) {
        const uint32_t mode = U32(machine.cpu.r4), target = U32(machine.cpu.r2);
        war_manual_scene(&machine.manual_session,mode);
#if WAR_GUEST_FIBERS
        if(machine.live_enabled)win32_input_set_character_selection(&machine.live_view.input,mode==6u);
#endif
#if WAR_GUEST_FIBERS
        if (machine.live_enabled && !machine.manual_session.world_seen)
            win32_input_set_positional_mouse(&machine.live_view.input,false);
#endif
        if (machine.scene_dispatch_reports < 128u &&
            (mode != machine.last_scene_mode || target != machine.last_scene_target)) {
            machine.last_scene_mode = mode; machine.last_scene_target = target;
            ++machine.scene_dispatch_reports;
            printf("SCENE original-dispatch mode=%08" PRIx32 " target=%08" PRIx32
                   " pc=%08" PRIx32 " caller-return=80054438 instructions=%" PRIu64 "\n",
                   mode, target, pc, machine.instructions);
        }
    }
    if (pc == 0x800b44acu && !delay_slot && machine.replay_enabled &&
        machine.input_replay.next && machine.input_filtered_reports < 256u) {
        const uint32_t filtered = audit_ram_word(WAR_GUTS_FILTERED_INPUT_OFFSET);
        if (filtered != machine.last_filtered_input) {
            machine.last_filtered_input = filtered; ++machine.input_filtered_reports;
            printf("INPUT original-filtered pc=%08" PRIx32 " instructions=%" PRIu64
                   " active-word=%08" PRIx32 " active-in1=%04x active-system=%04x\n",
                   pc, machine.instructions, filtered, filtered & 0xffffu, filtered >> 16);
        }
    }
#if WAR_GUEST_FIBERS
    if (pc == 0x800b43ecu && !delay_slot && machine.live_enabled) {
        /* Cabinet mode follows the original session; pointer ownership spans
           original menus and gameplay independently of camera/demo flags. */
        war_live_gameplay(&machine.live_view,machine.manual_session.gameplay);
        war_live_pump(&machine.live_view);
        WarLiveSample sample = war_live_sample(&machine.live_view);
        if ((machine.calibration_sweep && machine.calibration_frames < 40u) ||
            war_calibration_active(&machine.calibration_stimulus)) {
            sample.player1.x = machine.bus.adc_inputs[0];
            sample.player1.y = machine.bus.adc_inputs[1];
        }
        if (!vegas_set_cabinet_input(&machine.bus, sample.player1)) stop("invalid-live-cabinet-input", 0);
        const CabinetInput now=sample.player1;
        if (!machine.live_sample_seen || now.digital!=machine.last_live_sample.digital ||
            now.system!=machine.last_live_sample.system || now.x!=machine.last_live_sample.x || now.y!=machine.last_live_sample.y) {
            if (machine.live_sample_reports<4096u) {
                printf("INPUT manual-cabinet event=%u instructions=%" PRIu64 " pc=%08" PRIx32
                       " ra=%08" PRIx32 " in1=%04x system=%04x adc-x=%u adc-y=%u gameplay=%u\n",
                       machine.live_sample_reports++,machine.instructions,pc,U32(machine.cpu.r31),
                       now.digital,now.system,now.x,now.y,machine.manual_session.gameplay);
                if (machine.live_sample_reports==4096u)
                    puts("INPUT manual-cabinet transition capture ended at 4096; original execution continues.");
            }
            machine.last_live_sample=now;
            machine.live_sample_seen=true;
        }
    }
#endif
    if (pc == 0x800b43ecu && !delay_slot && machine.replay_enabled) {
        CabinetInput sample;
        ++machine.cabinet_polls;
        const bool changed = war_input_replay_sample(&machine.input_replay, machine.instructions, &sample);
        /* Before the first scripted event leave original startup calibration
           stimuli intact. Replay starts only at its explicit threshold. */
        if (machine.input_replay.next && !vegas_set_cabinet_input(&machine.bus, sample))
            stop("invalid-cabinet-input", 0);
        if (changed)
            printf("INPUT modeled-cabinet event=%u poll=%" PRIu64 " instructions=%" PRIu64
                   " pc=%08" PRIx32 " ra=%08" PRIx32 " in1=%04x system=%04x adc-x=%u adc-y=%u\n",
                   machine.input_replay.next-1, machine.cabinet_polls, machine.instructions, pc,
                   U32(machine.cpu.r31), sample.digital, sample.system, sample.x, sample.y);
    }
    if (!delay_slot && !machine.exception_active && (machine.status & 7u) == 1u &&
        ((machine.cause & machine.status & 0x300u) ||
         pc == 0x80011050u || machine.instructions >= machine.next_irq_poll)) {
        machine.next_irq_poll = machine.instructions + 0x10000u;
        enter_interrupt(pc);
    }
#else
    (void)delay_slot;
#endif
    if (pc == 0x800b53bcu) report_qio_open(machine.cpu.r5);
    if (machine.asset_capture_dir && (pc == 0x80089ea8u || pc == 0x80089ed0u || pc == 0x80089f24u)) {
        const uint32_t pid = U32(war_load(S32(0x8012a9ccu),4));
        if (pid >= 32) stop("asset-capture-invalid-process",pid);
        if (pc != 0x80089f24u) machine.direct_asset_names[pid] = U32(machine.cpu.r4);
        else {
            /* This original whole-file reader seeks to EOF, saves the length
               in s0, rewinds, and reads one item into s1 before fclose. */
            const uint32_t length = U32(machine.cpu.r16);
            if (length && U32(machine.cpu.r2) != 1) stop("original-asset-short-read",machine.cpu.r2);
            capture_asset_read(machine.direct_asset_names[pid],U32(machine.cpu.r17),length,0);
        }
    }
    if (pc == 0x80039e38u) {
        machine.asset_address = U32(machine.cpu.r4);
        machine.asset_bytes = U32(machine.cpu.r5);
        machine.asset_offset = U32(war_load(S32(0x8013b148u), 4));
        if (machine.asset_capture_dir && machine.loader_read_reports < 256) {
            printf("LOADER read-request id=%u buffer=%08" PRIx32 " capacity=%" PRIu32 " offset=%" PRIu32 "\n",
                   machine.loader_read_reports,machine.asset_address,machine.asset_bytes,machine.asset_offset);
            report_qio_open(S32(0x80182ea0u));
        }
    }
    if (pc == 0x80039e48u && machine.asset_capture_dir) {
        const uint32_t position = U32(machine.cpu.r2);
        if (machine.loader_read_reports++ < 256)
            printf("LOADER read-position id=%u position=%" PRIu32 " capacity=%" PRIu32 "\n",
                   machine.loader_read_reports-1,position,machine.asset_bytes);
        if (position < machine.asset_offset || position - machine.asset_offset > machine.asset_bytes)
            stop("asset-capture-invalid-file-position", position);
        machine.asset_bytes = position - machine.asset_offset;
        capture_asset_read(0x80182ea0u,machine.asset_address,machine.asset_bytes,machine.asset_offset);
    }
    if (pc == 0x800bc46cu && (machine.cpu.r2 & 0xffu) == 0) {
        machine.afsys_mounted = true;
        machine.dma_reads_at_mount = machine.bus.ide.dma_reads;
        printf("AFSYS mount device=/rd0 volume=/d0 status=%08" PRIx32 "\n", U32(machine.cpu.r2));
    }
    if (pc == 0x8001014cu && machine.cpu.r2 == 0) {
        printf("IOASIC return branch=8001014c target=80010170 v0=00000000\n");
    }
    if (pc == 0x80010114u) {
        printf("FPGA return branch=%08" PRIx32 " v0=%08" PRIx32
               " nile.010=%08" PRIx32 " nile.110=%08" PRIx32 "\n",
               pc, U32(machine.cpu.r2), machine.bus.nile[0x10 / 4],
               machine.bus.nile[0x110 / 4]);
    }
    if (pc == 0x800a0e60u && machine.calibration_complete && !delay_slot &&
        war_calibration_start(&machine.calibration_stimulus))
        puts("ADC complete physical sweep started through original calibration UI.");
    if (pc == 0x800a1244u && machine.calibration_complete && !delay_slot &&
        war_calibration_active(&machine.calibration_stimulus)) {
        const unsigned poll = machine.calibration_stimulus.polls;
        CabinetInput sample = {.digital=UINT16_MAX, .system=UINT16_MAX};
        if (!war_calibration_sample(&machine.calibration_stimulus, &sample))
            stop("invalid-calibration-stimulus", poll);
        machine.bus.adc_inputs[0] = sample.x;
        machine.bus.adc_inputs[1] = sample.y;
        if (poll % WAR_CALIBRATION_STAGE_POLLS == 0)
            printf("ADC complete physical input step=%u poll=%u x=%u y=%u instructions=%" PRIu64 "\n",
                   poll / WAR_CALIBRATION_STAGE_POLLS, poll, sample.x, sample.y, machine.instructions);
        if (!war_calibration_active(&machine.calibration_stimulus))
            puts("ADC complete physical sweep finished at center; original guest records unchanged by host.");
    }
    if (pc == 0x800a133cu && machine.calibration_complete && !delay_slot &&
        machine.calibration_stimulus.started &&
        machine.calibration_stimulus.polls == WAR_CALIBRATION_TOTAL_POLLS &&
        !machine.calibration_complete_reported) {
        machine.calibration_complete_reported = true;
        printf("ADC original-complete state instructions=%" PRIu64
               " raw-x=%u raw-y=%u x-sample=%u x-min=%u x-max=%u"
               " y-sample=%u y-min=%u y-max=%u flags=%08" PRIx32 "\n",
               machine.instructions, machine.bus.adc_inputs[0], machine.bus.adc_inputs[1],
               (unsigned)(audit_ram_word(0x12bc48u)>>16),
               (unsigned)(audit_ram_word(0x12bc50u)>>16),
               (unsigned)(audit_ram_word(0x12bc4cu)&0xffffu),
               (unsigned)(audit_ram_word(0x12bc58u)>>16),
               (unsigned)(audit_ram_word(0x12bc60u)>>16),
               (unsigned)(audit_ram_word(0x12bc5cu)&0xffffu), audit_ram_word(0x13b53cu));
    }
    if (pc == 0x800a0e60u && machine.calibration_sweep) {
        static const uint8_t positions[][2] = {
            {0x10, 0x80}, {0xf0, 0x80}, {0x80, 0x10}, {0x80, 0xf0}, {0x80, 0x80}
        };
        const unsigned frame = machine.calibration_frames++;
        const unsigned stage = frame / 8u;
        if (stage < sizeof positions / sizeof positions[0] && frame % 8u == 0) {
            machine.bus.adc_inputs[0] = positions[stage][0];
            machine.bus.adc_inputs[1] = positions[stage][1];
            printf("ADC calibration input step=%u x=%02x y=%02x\n", stage,
                   machine.bus.adc_inputs[0], machine.bus.adc_inputs[1]);
        }
    }
    if (pc == 0x800a0eb8u) {
        printf("ADC original range check pc=800a0eb8 result=%08" PRIx32 "\n", U32(machine.cpu.r2));
    }
    if (pc == 0x800ab9fcu) {
        printf("VOODOO2 original Glide window branch=%08" PRIx32 " result=%08" PRIx32 "\n",
               pc, U32(machine.cpu.r2));
    }
    if (pc == 0x800d8148u || pc == 0x800d8154u) {
        printf("VOODOO2 original process sample branch=%08" PRIx32 " result=%08" PRIx32
               " oscillator=%04x\n", pc, U32(machine.cpu.r2), machine.bus.voodoo_osc_counter);
    }
    if (pc == 0x800d7434u && war_voodoo_stats(machine.bus.voodoo_renderer).draws == 1) {
        puts("VOODOO2 original first triangle returned pc=800d7434");
    }
    if (pc == 0x800d7ae0u || pc == 0x800d7af0u ||
        pc == 0x800d7b1cu || pc == 0x800d7b50u) {
        printf("VOODOO2 original probe branch=%08" PRIx32 " result=%08" PRIx32 "\n",
               pc, U32(machine.cpu.r2));
    }
    if (pc == 0x800d7a24u && U32(machine.cpu.r2) == U32(machine.cpu.r3)) {
        printf("VOODOO2 original 4MiB bank accepted index=%u rgb565-pair=%08" PRIx32 "\n",
               machine.tmu_reports++, U32(machine.cpu.r2));
    }
    war_step_clock(pc);
}

void war_step_unobserved(uint32_t pc, unsigned delay_slot)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    machine.pc=pc;
#if !WAR_IMAGE_IS_FIXTURE
    if (!delay_slot && !machine.exception_active && (machine.status & 7u) == 1u &&
        ((machine.cause & machine.status & 0x300u) ||
         pc == 0x80011050u || machine.instructions >= machine.next_irq_poll)) {
        machine.next_irq_poll = machine.instructions + 0x10000u;
        enter_interrupt(pc);
    }
#else
    (void)delay_slot;
#endif
    war_step_clock(pc);
}

void war_step(uint32_t pc, unsigned delay_slot)
{
    if (war_step_has_observation(pc)) war_step_observed(pc,delay_slot);
    else war_step_unobserved(pc,delay_slot);
}

void war_check_fr(unsigned register_index)
{
    if ((register_index & 1u) && !(machine.status & (1u << 26))) {
        stop("odd-fpr-without-fr", register_index);
    }
}

void war_check_fp(double value)
{
    if (!isfinite(value)) {
        stop("non-finite-cop1-operand", machine.fcsr);
    }
}

uint32_t war_trunc_w_s(float value)
{
    if (!isfinite(value) || value < -0x1p31f || value >= 0x1p31f) {
        stop("unmodeled-cop1-conversion", machine.fcsr);
    }
    return (uint32_t)(int32_t)value;
}

static void apply_fpu_rounding(uint32_t value)
{
    if (!war_host_set_rounding(value)) {
        stop("host-fpu-rounding-unavailable", value);
    }
}

#if WAR_GUEST_FIBERS
static VOID CALLBACK start_guest_process(void *opaque)
{
    const GuestFiber *thread = opaque;
    apply_fpu_rounding(machine.fcsr);
    war_lookup(S32(thread->pc))(machine.bus.ram, &machine.cpu);
    const uint32_t target = U32(machine.cpu.r31);
    war_lookup(S32(target))(machine.bus.ram, &machine.cpu);
    stop("guest-process-returned", target);
}

static void switch_guest_process(uint32_t from, uint32_t to, uint32_t pc, uint32_t sp)
{
    if (from >= XINU_MAX_PROCESSES || to >= XINU_MAX_PROCESSES)
        stop("guest-process-out-of-range", ((uint64_t)from << 32) | to);
    GuestFiber *old = &guest_fibers[from], *next = &guest_fibers[to];
    void *current = GetCurrentFiber();
    if (old->fiber && old->fiber != current)
        stop("guest-fiber-owner-mismatch", from);
    old->fiber = current;
    old->pc = machine.exception_resume_pc;
    old->sp = machine.exception_sp;

    if (!next->fiber) {
        next->pc = pc;
        next->sp = sp;
        next->fiber = CreateFiberEx(0, 0, FIBER_FLAG_FLOAT_SWITCH, start_guest_process, next);
        if (!next->fiber) stop("guest-fiber-create", GetLastError());
    } else if (next->pc != pc || next->sp != sp) {
        stop("guest-fiber-continuation-mismatch", ((uint64_t)pc << 32) | sp);
    }

    if (session_trace_take(2)) printf("XINU switch from=%u to=%u save-pc=%08" PRIx32 " resume-pc=%08" PRIx32
           " sp=%08" PRIx32 "\n", from, to, old->pc, pc, sp);
    SwitchToFiber(next->fiber);
    apply_fpu_rounding(machine.fcsr);
}
#endif

void war_eret(void)
{
    const uint32_t target = machine.cp0[14];
    if (!machine.exception_active || !(machine.status & 2u))
        stop("unmodeled-exception-return", target);
#if WAR_GUEST_FIBERS
    const uint32_t next_process = (uint32_t)war_load(S32(XINU_CURRENT_PID), 4);
    const uint32_t prior_process = machine.exception_process;
    const bool switched = next_process != prior_process;
#else
    const bool switched = false;
#endif
    if (!switched && target != machine.exception_resume_pc)
        stop("unmodeled-exception-return", target);
    machine.status &= ~2u;
    machine.exception_active = false;
    refresh_fast_step_boundary();
    if ((machine.syscall_active || machine.trace_detail || machine.irq_reports <= 3) &&
        (!machine.syscall_active || session_trace_take(1)))
        printf("%s return epc=%08" PRIx32 " status=%08" PRIx32 "\n",
               machine.syscall_active ? "SYSCALL" : "IRQ", target, machine.status);
    machine.syscall_active = false;
#if WAR_GUEST_FIBERS
    if (switched)
        switch_guest_process(prior_process, next_process, target, U32(machine.cpu.r29));
#endif
}

void switch_error(const char *function, uint32_t branch, uint32_t table)
{
    printf("JUMP-TABLE function=%s branch=%08" PRIx32 " table=%08" PRIx32 "\n",
           function, branch, table);
    stop("unsupported-jump-table-target", branch);
}

void do_break(uint8_t *rdram, recomp_context *ctx, uint32_t pc)
{
    (void)rdram;
    (void)ctx;
    stop("original-mips-break", pc);
}

void war_sync(void)
{
    atomic_thread_fence(memory_order_seq_cst);
}

void war_cache_tag(unsigned operation, gpr address)
{
    uint32_t ram_offset;
    if (!vegas_ram_offset(&machine.bus, physical(address, 1, false), 1, &ram_offset))
        stop("cache-operation-outside-ram", address);
    if (operation == 0x11u || operation == 0x13u || operation == 0x15u) {
        /* The host uses one coherent RAM backing for the guest CPU and PCI DMA.
           The backing already reflects writes before a guest writeback or invalidation. */
        ++machine.invalidated_dma;
        return;
    }
    if (machine.tag_lo || machine.tag_hi)
        stop("unsupported-cache-tag-state", address);
    switch (operation) {
    case 0: case 8: ++machine.invalidated_i; return;
    case 1: case 9: ++machine.invalidated_d; return;
    default: stop("unmodeled-cache-operation", operation);
    }
}

static bool report_required_mmio(uint32_t address, uint64_t value, unsigned width, bool write)
{
    /* Preserve first real boot observations even when a generic accessor
       or framebuffer aperture has exhausted its ordinary logging quota. */
    static const struct {
        uint32_t pc, address;
        uint64_t value;
        unsigned width;
        bool write;
    } required[] = {
        {0x800cbf40u, 0x08000124u, 0, 4, true},
        {0x800cbf40u, 0x08432100u, 0xdeadu, 4, true},
        {0x800cbf40u, 0x08000080u, 0, 4, true},
        {0x8009c41cu, 0x01002000u, 0x10u, 1, false}
    };
    if (machine.required_mmio_seen == 0x0fu) return false;
    for (unsigned i = 0; i < sizeof required / sizeof required[0]; ++i) {
        const uint32_t bit = UINT32_C(1) << i;
        if (!(machine.required_mmio_seen & bit) && machine.pc == required[i].pc &&
            address == required[i].address && value == required[i].value &&
            width == required[i].width && write == required[i].write) {
            machine.required_mmio_seen |= bit;
            return true;
        }
    }
    return false;
}

static bool report_mmio_site(void)
{
    if (machine.trace_detail) return true;
    const unsigned site = (machine.pc & 0x1fffffu) / 4u;
    if (machine.mmio_log_counts[site] >= 64) return false;
    ++machine.mmio_log_counts[site];
    return true;
}

/* Called only after the complete guest span is validated. memcpy keeps
 * C alignment/aliasing rules intact and permits fixed-size native transfers on
 * the Windows x64 little-endian host. Other hosts retain explicit byte order. */
static uint64_t read_checked_ram(const uint8_t *ram, unsigned width)
{
#if defined(_WIN32) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    switch (width) {
    case 1: return ram[0];
    case 2: { uint16_t v; memcpy(&v,ram,sizeof v); return v; }
    case 4: { uint32_t v; memcpy(&v,ram,sizeof v); return v; }
    case 8: { uint64_t v; memcpy(&v,ram,sizeof v); return v; }
    default: stop("invalid-memory-width",width); return 0;
    }
#else
    uint64_t value=0;
    for (unsigned byte=0;byte<width;++byte) value|=(uint64_t)ram[byte]<<(byte*8);
    return value;
#endif
}

static void write_checked_ram(uint8_t *ram, unsigned width, uint64_t value)
{
#if defined(_WIN32) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    switch (width) {
    case 1: ram[0]=(uint8_t)value; return;
    case 2: { const uint16_t v=(uint16_t)value; memcpy(ram,&v,sizeof v); return; }
    case 4: { const uint32_t v=(uint32_t)value; memcpy(ram,&v,sizeof v); return; }
    case 8: memcpy(ram,&value,sizeof value); return;
    default: stop("invalid-memory-width",width); return;
    }
#else
    for (unsigned byte=0;byte<width;++byte) ram[byte]=(uint8_t)(value>>(byte*8));
#endif
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static uint64_t read_device_memory(gpr address,uint32_t bus_addr,unsigned width)
{
    uint64_t value=0;
    machine.fifo_read743=machine.pc==0x800d53c0u && bus_addr==0x080001e8u && width==4;
    advance_devices();
    machine.fifo_read743=false;
    if (!vegas_read_mmio(&machine.bus, bus_addr, width, &value)) {
        stop("unmodeled-read", address);
    }
    ++machine.mmio_reads;
    const bool repeated_dcs_poll = machine.pc == 0x800a2570u &&
                                  machine.dcs_poll_seen && machine.last_dcs_poll == value;
    if (machine.pc == 0x800a2570u) {
        machine.dcs_poll_seen = true;
        machine.last_dcs_poll = value;
    }
    const bool repetitive = repeated_dcs_poll || (machine.pc == 0x80011f68u && machine.bus.fpga_bits) ||
                            (machine.pc == 0x80010c7cu && machine.bus.ioasic_port2_writes > 0 &&
                             machine.bus.ioasic_port2_writes < 0x4000);
    const bool beam = bus_addr == 0x08000204u || bus_addr == 0x08000240u ||
                      (bus_addr == 0x08000248u && machine.bus.voodoo_fifo_packets == 0);
    const bool trace_mmio = machine.trace_detail || (bus_addr != 0x08000000u &&
                            (!beam || machine.beam_reports++ < 24u));
    const bool required_mmio = report_required_mmio(bus_addr, value, width, false);
    if (required_mmio || (!repetitive && trace_mmio && report_mmio_site())) {
        printf("MMIO read%u pc=%08" PRIx32 " pa=%08" PRIx32 " value=%016" PRIx64 "\n",
               width * 8, machine.pc, bus_addr, value);
    }
    return value;
}

uint64_t war_load(gpr address, unsigned width)
{
    uint32_t direct_offset;
    if(war_direct_ram_span(address,width,machine.bus.nile[0],&direct_offset))
        return read_checked_ram(machine.bus.ram+direct_offset,width);
    const uint32_t bus_addr = physical(address, width, false);
    uint32_t offset;
    if (vegas_ram_offset(&machine.bus, bus_addr, width, &offset)) {
        return read_checked_ram(machine.bus.ram+offset,width);
    }
    return read_device_memory(address,bus_addr,width);
}

void war_store_word_lanes(gpr aligned, uint32_t value, unsigned mask)
{
    if (!mask || (mask & ~15u)) stop("invalid-word-lane-mask",mask);
    uint32_t offset;
    if(!war_direct_ram_span(aligned,4,machine.bus.nile[0],&offset)) {
        const uint32_t address=physical(aligned,4,true);
        if(!vegas_ram_offset(&machine.bus,address,4,&offset))
            stop("unmodeled-partial-word-store",aligned);
    }
    for (unsigned byte = 0; byte < 4; ++byte)
        if (mask & (1u << byte)) machine.bus.ram[offset + byte] = (uint8_t)(value >> (byte * 8u));
}

static bool save_framebuffer(const char *path, const uint16_t *pixels,
                             unsigned width, unsigned height, unsigned stride)
{
    const unsigned padded_width = (width + 1u) & ~1u;
    const uint32_t image_bytes = padded_width * height * 2u;
    if (!pixels || !height || !width || stride < width) return false;
    FILE *out = fopen(path, "wb");
    if (!out) return false;
    const uint32_t header[] = {
        66 + image_bytes, 0, 66, 40, width, 0u - height,
        0x00100001, 3, image_bytes, 0, 0, 0, 0, 0xf800, 0x07e0, 0x001f
    };
    bool ok = fwrite("BM", 1, 2, out) == 2 && fwrite(header, sizeof(*header), 16, out) == 16;
    const uint16_t zero = 0;
    for (unsigned y = 0; ok && y < height; ++y) {
        ok = fwrite(pixels + y * stride, sizeof(*pixels), width, out) == width;
        if (ok && padded_width != width) ok = fwrite(&zero, sizeof(zero), 1, out) == 1;
    }
    return fclose(out) == 0 && ok;
}

static bool save_scanout(const char *path,const uint16_t *pixels,
                         unsigned width,unsigned height,unsigned stride)
{
    if (!path || !pixels || !machine.scanout.ready || !width || !height ||
        width>1024 || height>1024 || stride<width) return false;
    const uint32_t image_bytes=width*height*4u;
    const uint32_t header[]={54+image_bytes,0,54,40,width,0u-height,
        0x00200001,0,image_bytes,0,0,0,0};
    FILE *out=fopen(path,"wbx");
    if (!out) return false;
    bool ok=fwrite("BM",1,2,out)==2 && fwrite(header,sizeof(*header),13,out)==13;
    uint32_t row[1024];
    for (unsigned y=0;ok && y<height;++y) {
        for (unsigned x=0;x<width;++x) row[x]=machine.scanout.pens[pixels[(size_t)y*stride+x]];
        ok=fwrite(row,sizeof(*row),width,out)==width;
    }
    return fclose(out)==0 && ok;
}

static bool write_fixture_blob(const char *path,const void *data,size_t bytes)
{
    FILE *out=fopen(path,"wbx");
    if (!out) return false;
    const bool ok=fwrite(data,1,bytes,out)==bytes;
    return fclose(out)==0 && ok;
}

static void capture_texture_fixture(const VegasBus *bus)
{
    uint8_t *ram=malloc(WAR_TMU_FIXTURE_BYTES);
    if (!ram) stop("texture-fixture-allocation-failed",WAR_TMU_FIXTURE_BYTES);
    for (unsigned unit=0;unit<2;++unit) {
        uint32_t metadata[774]={0x46554d54u,1,unit,WAR_TMU_FIXTURE_BYTES,256,512};
        char ram_path[1024],metadata_path[1024];
        const int a=snprintf(ram_path,sizeof ram_path,"%s/tmu%u-upload-bytes.bin",machine.texture_fixture_dir,unit);
        const int b=snprintf(metadata_path,sizeof metadata_path,"%s/tmu%u-registers-palette.bin",machine.texture_fixture_dir,unit);
        const bool valid=a>=0 && (unsigned)a<sizeof ram_path && b>=0 && (unsigned)b<sizeof metadata_path &&
            war_voodoo_copy_texture_fixture(bus->voodoo_renderer,unit,ram,WAR_TMU_FIXTURE_BYTES,metadata+6,256,metadata+262,512);
        if (!valid || !write_fixture_blob(ram_path,ram,WAR_TMU_FIXTURE_BYTES) ||
            !write_fixture_blob(metadata_path,metadata,sizeof metadata)) {
            free(ram);stop("texture-fixture-capture-failed",unit);
        }
        printf("TEXTURE original-upload-fixture unit=%u bytes=%u instructions=%" PRIu64 " path=%s\n",
               unit,WAR_TMU_FIXTURE_BYTES,machine.instructions,ram_path);
    }
    free(ram);
    uint32_t clut[39]={0x54554c43u,1,33,bus->voodoo_fbi_init[5],
                      (uint32_t)bus->voodoo_clut_written_mask,(uint32_t)(bus->voodoo_clut_written_mask>>32)};
    for (unsigned n=0;n<33;++n) clut[6+n]=bus->voodoo_clut[n];
    char clut_path[1024];
    const int clut_length=snprintf(clut_path,sizeof clut_path,"%s/clut-before-packets.bin",machine.texture_fixture_dir);
    if (clut_length<0 || (unsigned)clut_length>=sizeof clut_path || !write_fixture_blob(clut_path,clut,sizeof clut))
        stop("clut-fixture-capture-failed",0);
    uint32_t render[WAR_RENDER_FIXTURE_WORDS];
    char color_path[1024],render_path[1024];
    const int a=snprintf(color_path,sizeof color_path,"%s/framebuffer-before-packets.bin",machine.texture_fixture_dir);
    const int b=snprintf(render_path,sizeof render_path,"%s/render-before-packets.bin",machine.texture_fixture_dir);
    if (!bus->voodoo_framebuffer || a<0 || (unsigned)a>=sizeof color_path || b<0 || (unsigned)b>=sizeof render_path ||
        !war_voodoo_copy_render_fixture(bus->voodoo_renderer,render,WAR_RENDER_FIXTURE_WORDS))
        stop("render-fixture-capture-invalid",0);
    /* Bus front/init state is current even before the renderer's next layout call. */
    render[340]=bus->voodoo_front; render[341]=bus->voodoo_swaps;
    render[342]=bus->voodoo_fbi_draw[0x20c/4];
    for (unsigned n=0;n<8;++n) render[343+n]=bus->voodoo_fbi_init[n];
    render[351]=bus->voodoo_setup_count;
    if (render[3]!=1024u*1024u || !write_fixture_blob(color_path,bus->voodoo_framebuffer,2u*render[3]) ||
        !write_fixture_blob(render_path,render,sizeof render)) stop("render-fixture-write-failed",0);
    printf("GPU read-only-render-fixture instructions=%" PRIu64 " framebuffer-words=%u front=%u swaps=%u\n",
           machine.instructions,render[3],render[340],render[341]);
}

static void capture_render_after_packets(const VegasBus *bus)
{
    if (!machine.texture_fixture_dir || machine.render_after_captured || !machine.packet_window_enabled ||
        machine.packet_window.reports!=machine.packet_window.limit) return;
    uint32_t metadata[WAR_RENDER_FIXTURE_WORDS]; char frame_path[1024],meta_path[1024];
    const int a=snprintf(frame_path,sizeof frame_path,"%s/framebuffer-after-packets.bin",machine.texture_fixture_dir);
    const int b=snprintf(meta_path,sizeof meta_path,"%s/render-after-packets.bin",machine.texture_fixture_dir);
    if (a<0 || (unsigned)a>=sizeof frame_path || b<0 || (unsigned)b>=sizeof meta_path || !bus->voodoo_framebuffer ||
        !war_voodoo_copy_render_fixture(bus->voodoo_renderer,metadata,WAR_RENDER_FIXTURE_WORDS) || metadata[3]!=1024u*1024u)
        stop("render-after-fixture-invalid",0);
    metadata[340]=bus->voodoo_front; metadata[341]=bus->voodoo_swaps;
    metadata[342]=bus->voodoo_fbi_draw[0x20c/4];
    for (unsigned n=0;n<8;++n) metadata[343+n]=bus->voodoo_fbi_init[n];
    metadata[351]=bus->voodoo_setup_count;
    if (!write_fixture_blob(frame_path,bus->voodoo_framebuffer,2u*metadata[3]) ||
        !write_fixture_blob(meta_path,metadata,sizeof metadata)) stop("render-after-fixture-write-failed",0);
    machine.render_after_captured=true;
    printf("GPU read-only-render-after instructions=%" PRIu64 " packets=%u front=%u swaps=%u\n",
           machine.instructions,machine.packet_window.reports,bus->voodoo_front,bus->voodoo_swaps);
}

static void audit_triangle_packet(const VegasBus *bus, const uint32_t *words, unsigned length)
{
    if (!machine.packet_audit || !words || !length || length > WAR_TYPE3_MAX_WORDS) return;
    const bool rejected = bus->voodoo_fifo_failed;
    if (machine.campaign_capture_only && !machine.manual_session.gameplay && !rejected) return;
    if (machine.packet_window_enabled &&
        !war_packet_audit_window_take(&machine.packet_window, machine.instructions, rejected)) return;
    if (machine.packet_window_enabled && machine.packet_window.reports==1 && !rejected && machine.texture_fixture_dir)
        capture_texture_fixture(bus);
    if (!machine.packet_window_enabled) {
        unsigned variant = 0;
        while (variant < machine.packet_header_count && machine.packet_headers[variant] != words[0]) ++variant;
        if (variant == machine.packet_header_count) {
            if (variant >= 64) { if (!rejected) return; }
            else machine.packet_headers[machine.packet_header_count++] = words[0];
        }
        if (!rejected && variant < 64 && machine.packet_header_hits[variant] >= 4) return;
        if (variant < 64) ++machine.packet_header_hits[variant];
    }
    FILE *out = machine.packet_audit;
    if (machine.packet_window_enabled)
        fprintf(out, "WINDOW instructions=%" PRIu64 " swaps=%u setup-count=%u front=%u\n",
                machine.instructions, bus->voodoo_swaps, bus->voodoo_setup_count, bus->voodoo_front);
    if (machine.packet_window_enabled) {
        static const uint32_t reset[8]={0x410,0x201102,0x80000040,0x1e4000,1,0,0,0};
        for (unsigned i=0;i<8;++i)
            fprintf(out," INIT%u=%08" PRIx32 "\n",i,(bus->voodoo_fbi_written&(1u<<i)) ? bus->voodoo_fbi_init[i] : reset[i]);
        fprintf(out," dimensions=%08" PRIx32 "\n",bus->voodoo_fbi_draw[0x20c/4]);
    }
    fprintf(out, "PACKET3 index=%u header-pc=%08" PRIx32 " ra=%08" PRIx32
            " completion-pc=%08" PRIx32 " fifo=%08x header=%08" PRIx32 " words=%u\n",
            bus->voodoo_type3_packets, bus->voodoo_packet_pc, bus->voodoo_packet_ra,
            machine.pc, bus->voodoo_fifo_read, words[0], length);
    fprintf(out, " rejected=%u\n", rejected);
    for (unsigned i = 0; i < length; ++i) fprintf(out, " word[%u]=%08" PRIx32 "\n", i, words[i]);
    /* Compare the actual packet to its original FIFO stores; diagnostic only.
       Payload corruption must stay visible, never be repaired by this metadata. */
    const unsigned span=bus->voodoo_fifo_end-bus->voodoo_fifo_first;
    if (bus->voodoo_fifo_source && span && span<=0x40000u && !(span&3u) &&
        bus->voodoo_fifo_read>=bus->voodoo_fifo_first && bus->voodoo_fifo_read<bus->voodoo_fifo_end) {
        for (unsigned i=0;i<length;++i) {
            const unsigned index=((bus->voodoo_fifo_read-bus->voodoo_fifo_first+i*4u)%span)/4u;
            fprintf(out," origin[%u] pc=%08" PRIx32 " ra=%08" PRIx32
                    " stored=%08" PRIx32 " matches=%u\n",i,bus->voodoo_fifo_source[index].pc,
                    bus->voodoo_fifo_source[index].ra,bus->voodoo_fifo_source[index].written_value,
                    bus->voodoo_fifo_source[index].written_value==words[i]);
        }
    }
    const unsigned registers[] = {0x104,0x108,0x10c,0x110,0x118,0x11c,0x12c,0x130,0x134,0x140,0x144,0x148,
                                  0x260,0x264,0x268,0x26c,0x270,0x274,0x278,0x27c,0x280,0x284,0x288,0x28c,0x290,0x294,0x298,0x29c};
    for (unsigned i = 0; i < sizeof registers / sizeof registers[0]; ++i)
        fprintf(out, " FBI[%03x]=%08" PRIx32 "\n", registers[i], bus->voodoo_fbi_draw[registers[i]/4]);
    if (machine.packet_window_enabled)
        for (unsigned reg=0x160;reg<=0x1dc;reg+=4)
            fprintf(out," FBI[%03x]=%08" PRIx32 "\n",reg,bus->voodoo_fbi_draw[reg/4]);
    for (unsigned tmu = 0; tmu < 2; ++tmu) for (unsigned reg = 0x300; reg <= (machine.packet_window_enabled ? 0x380u : 0x320u); reg += 4)
        fprintf(out, " TMU%u[%03x]=%08" PRIx32 "\n", tmu, reg, bus->voodoo_trex[tmu][reg/4]);
    if (machine.packet_window_enabled) {
        /* The callback precedes assembly; these are prior continuation vertices. */
        for (unsigned i = 0; i < 3; ++i) {
            const WarSetupVertex *v = &bus->voodoo_setup_vertex[i];
            fprintf(out, " prior-vertex[%u] x=%.9g y=%.9g z=%.9g wb=%.9g w0=%.9g w1=%.9g r=%.9g g=%.9g b=%.9g a=%.9g s0=%.9g t0=%.9g s1=%.9g t1=%.9g\n",
                    i, (double)v->x, (double)v->y, (double)v->z, (double)v->wb, (double)v->w0, (double)v->w1,
                    (double)v->r,(double)v->g,(double)v->b,(double)v->a,(double)v->s0,(double)v->t0,(double)v->s1,(double)v->t1);
        }
    }
    fflush(out);
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void write_observed_ram(gpr address,uint64_t value,unsigned width,uint32_t offset)
{
        if (machine.audio_transfer_audit && machine.audio_inner_pending && width==2 &&
            U32(address)==machine.audio_inner_packet+0x30u && (uint16_t)value) {
            audit_original_audio(machine.pc,"request-completion",(uint16_t)value);
            machine.audio_inner_pending=false;
        }
        if (machine.audio_transfer_audit && machine.audio_transfer_pending && width==4 &&
            U32(address)==machine.audio_transfer_status_address) {
            audit_original_audio(machine.pc,"load-completion",U32(value));
            /* The caller may reuse this stack address after completion. */
            if (U32(value)) machine.audio_transfer_pending=false;
        }
        const bool loader_state = width == 4 &&
            (U32(address) == 0x8013b154u || U32(address) == 0x8011acecu);
        const bool intro_state = width == 4 && U32(address) == 0x8013b164u &&
            (machine.pc == 0x8003c174u || machine.pc == 0x8003c17cu ||
             machine.pc == 0x8003c284u || machine.pc == 0x8003c288u);
        const uint32_t previous = loader_state ? U32(war_load(address, width)) :
                                  intro_state ? audit_ram_word(offset) : 0;
#if !WAR_IMAGE_IS_FIXTURE
        WarSourceStoreSample source_before={0};
        const bool observe_source=machine.position_audit &&
            prepare_original_source_store(offset,width,&source_before);
#endif
        write_checked_ram(machine.bus.ram+offset,width,value);
#if !WAR_IMAGE_IS_FIXTURE
        if (observe_source) complete_original_source_store(&source_before,value);
#endif
        if (intro_state && previous != U32(value)) {
            static unsigned intro_reports;
            if (intro_reports < 32u) {
                ++intro_reports;
                const uint32_t object = U32(machine.pc < 0x8003c200u ? machine.cpu.r16 : machine.cpu.r17);
                uint32_t handle = 0, time = 0, duration = 0;
                if (object >= 0x80000000u && object <= 0x807fffc8u)
                    handle = audit_ram_word(object - 0x80000000u + 0x30u);
                if (handle >= 0x80000000u && handle <= 0x807fffe4u) {
                    time = audit_ram_word(handle - 0x80000000u + 0x18u);
                    duration = audit_ram_word(handle - 0x80000000u + 0x14u);
                }
                printf("INTRO original-camera-flag pc=%08" PRIx32 " object=%08" PRIx32
                       " previous=%08" PRIx32 " value=%08" PRIx32 " time-bits=%08" PRIx32
                       " duration-bits=%08" PRIx32 " instructions=%" PRIu64 "\n",
                       machine.pc, object, previous, U32(value), time, duration, machine.instructions);
            }
        }
        if (loader_state && previous != U32(value) && machine.loader_state_reports++ < 128u) {
            printf("LOADER write pc=%08" PRIx32 " address=%08" PRIx32
                   " previous=%08" PRIx32 " value=%08" PRIx32 "\n",
                   machine.pc, U32(address), previous, U32(value));
        }
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void write_device_memory(gpr address,uint64_t value,unsigned width,uint32_t bus_addr)
{
    const bool repetitive = (machine.pc == 0x80011f94u && machine.bus.fpga_bits) ||
                            (machine.pc == 0x80010c9cu && machine.bus.ioasic_port2_writes > 0 &&
                             machine.bus.ioasic_port2_writes < 0x4000);
    const bool lfb = bus_addr >= 0x08400000u && bus_addr < 0x08800000u;
    const bool required_mmio = report_required_mmio(bus_addr, value, width, true);
    if (required_mmio || (!repetitive && (machine.trace_detail || !lfb || machine.lfb_log_writes++ < 16u) && report_mmio_site())) {
        printf("MMIO write%u pc=%08" PRIx32 " pa=%08" PRIx32 " value=%016" PRIx64 "\n",
               width * 8, machine.pc, bus_addr, value);
    }
    if (machine.packet_audit && machine.pc == 0x80085000 && !machine.bus.voodoo_type3_packets) {
        fprintf(machine.packet_audit, "GUEST call-pc=8007d2e0 function=80084f78 header-pc=%08" PRIx32
                " ra=%08" PRIx32 " a0=%08" PRIx32 " a1=%08" PRIx32 " a2=%08" PRIx32
                " destination=%08" PRIx32 " header=%08" PRIx32 "\n",
                machine.pc, U32(machine.cpu.r31), U32(machine.cpu.r4), U32(machine.cpu.r5),
                U32(machine.cpu.r6), U32(address), U32(value));
        const gpr pointers[] = {machine.cpu.r4,machine.cpu.r5,machine.cpu.r6};
        for (unsigned vertex = 0; vertex < 3; ++vertex) for (unsigned word = 0; word < 6; ++word)
            fprintf(machine.packet_audit, " guest-vertex[%u][%u]=%08" PRIx32 "\n",
                    vertex,word,U32(war_load(pointers[vertex] + word * 4u,4)));
        fflush(machine.packet_audit);
    }
    advance_devices();
    machine.bus.voodoo_guest_pc = machine.pc;
    machine.bus.voodoo_guest_ra = U32(machine.cpu.r31);
    if (machine.packet_audit && width == 4 && U32(value) == 0x0080a90bu &&
        bus_addr >= 0x08200000u && bus_addr < 0x08280000u &&
        machine.instructions >= UINT64_C(3829000000)) {
        static unsigned observed;
        if (observed++ < 8u) {
            printf("PACKET observed-header pc=%08" PRIx32 " ra=%08" PRIx32
                   " pa=%08" PRIx32 " instructions=%" PRIu64 " header=%08" PRIx32 "\n",
                   machine.pc, U32(machine.cpu.r31), bus_addr, machine.instructions, U32(value));
            if (machine.pc == 0x8008810cu) {
                const uint32_t sp = U32(machine.cpu.r29);
                if (sp >= 0x80000000u && sp <= 0x807fff8cu)
                    printf("PACKET observed-writer sp=%08" PRIx32 " saved-ra=%08" PRIx32 "\n",
                           sp, audit_ram_word(sp - 0x80000000u + 0x70u));
            }
        }
    }
    const bool was_reset = machine.bus.dcs_reset_asserted;
    machine.board_deadline743=0; /* Every write invalidates predicted event state. */
    if (!vegas_write_mmio(&machine.bus, bus_addr, width, value)) {
        if (machine.bus.voodoo_fifo_failed) stop("voodoo-command-packet", machine.bus.voodoo_fifo_fault);
        stop("unmodeled-write", address);
    }
    ++machine.mmio_writes;
    if (machine.capture_path && machine.pc == 0x800cbf40u && bus_addr == 0x08000080u &&
        war_voodoo_stats(machine.bus.voodoo_renderer).textured_draws == 1) {
        if (!war_voodoo_flush(machine.bus.voodoo_renderer)) stop("host-raster-drain-failure",0);
        const unsigned tiles = ((machine.bus.voodoo_fbi_init[1] >> 3) & 30u) |
                               ((machine.bus.voodoo_fbi_init[1] >> 19) & 32u) |
                               ((machine.bus.voodoo_fbi_init[6] >> 30) & 1u);
        /* The first 4x4 triangle is at the origin of this capture. */
        if (!save_framebuffer(machine.capture_path, machine.bus.voodoo_framebuffer, 64, 64, tiles * 32u)) {
            stop("framebuffer-capture-failed", address);
        }
        printf("VOODOO2 captured original textured diagnostic rgb565 crop=64x64\n");
        machine.capture_path = NULL;
    }
    if (machine.bus.dcs_reset_asserted != was_reset) {
        printf("DCS2 reset=%s pc=%08" PRIx32 " count=%08" PRIx32 "\n",
               machine.bus.dcs_reset_asserted ? "asserted" : "released",
               machine.pc, machine.timer.count);
    }
}

void war_store(gpr address, uint64_t value, unsigned width)
{
    uint32_t offset;
    const bool direct=war_direct_ram_span(address,width,machine.bus.nile[0],&offset);
    const uint32_t bus_addr=direct?offset:physical(address,width,true);
    if (direct || vegas_ram_offset(&machine.bus,bus_addr,width,&offset)) {
        bool observed=machine.audio_transfer_audit;
#if !WAR_IMAGE_IS_FIXTURE
        observed=observed || machine.position_audit;
#endif
        if (width==4 && (U32(address)==0x8013b154u || U32(address)==0x8011acecu ||
                        U32(address)==0x8013b164u)) observed=true;
        if (observed) write_observed_ram(address,value,width,offset);
        else write_checked_ram(machine.bus.ram+offset,width,value);
        return;
    }
    write_device_memory(address,value,width,bus_addr);
}

#if !WAR_IMAGE_IS_FIXTURE
static void return_to_translated_caller(uint8_t *rdram, recomp_context *ctx)
{
    (void)rdram;
    (void)ctx;
}


#endif

#if !WAR_IMAGE_IS_FIXTURE
void guts_pool_error_boundary(uint8_t *rdram, recomp_context *ctx)
{
    (void)rdram;
    machine.pc = 0x8009e040u;
    stop("original-guts-break", ctx->r4);
}

static void read_guest_string(gpr address, char *buffer, size_t capacity)
{
    for (size_t i = 0; i < capacity; ++i) {
        buffer[i] = (char)war_load(address + i, 1);
        if (!buffer[i]) {
            return;
        }
    }
    stop("unterminated-libc-input", address);
}

void glide_scan_integer_libc_boundary(uint8_t *rdram, recomp_context *ctx)
{
    (void)rdram;
    machine.pc = 0x800eb204u;
    char input[128], format[16];
    read_guest_string(ctx->r4, input, sizeof input);
    read_guest_string(ctx->r5, format, sizeof format);
    if (strcmp(format, "%i%n") != 0) {
        stop("unsupported-glide-scanf-format", ctx->r5);
    }
    int number = 0, consumed = -1;
    const int matched = sscanf(input, "%i%n", &number, &consumed);
    if (matched == 1) {
        war_store(ctx->r6, (uint32_t)number, 4);
        if (consumed >= 0) war_store(ctx->r7, (uint32_t)consumed, 4);
    }
    ctx->r2 = S32(matched);
    puts("LIBC glide integer scan");
}

void glide_strtol_libc_boundary(uint8_t *rdram, recomp_context *ctx)
{
    (void)rdram;
    machine.pc = 0x800ebc38u;
    char input[128], *end;
    if (ctx->r5 || U32(ctx->r6) != 10) {
        stop("unsupported-glide-strtol-arguments", ctx->r6);
    }
    read_guest_string(ctx->r4, input, sizeof input);
    errno = 0;
    const long number = strtol(input, &end, 10);
    if (errno == ERANGE) {
        stop("glide-strtol-out-of-range", ctx->r4);
    }
    ctx->r2 = S32(number);
}

static void untranslated_guts_call(uint32_t address, const recomp_context *ctx)
{
    printf("UNTRANSLATED target=%08" PRIx32 " ra=%08" PRIx32 "\n", address, U32(ctx->r31));
    machine.pc = address;
    stop("untranslated-guts-call", address);
}

#define GUTS_BOUNDARY(name, address) \
    void name(uint8_t *rdram, recomp_context *ctx) \
    { \
        (void)rdram; \
        untranslated_guts_call(address, ctx); \
    }


GUTS_BOUNDARY(guts_service_device_irq_boundary, 0x800a9624u)
GUTS_BOUNDARY(guts_fpga_error_boundary, 0x8001011cu)
GUTS_BOUNDARY(guts_ioasic_error_boundary, 0x80010154u)
GUTS_BOUNDARY(glide_parse_logging_boundary, 0x800d608cu)
GUTS_BOUNDARY(glide_debug_print_boundary, 0x800d5d90u)
GUTS_BOUNDARY(glide_release_boundary, 0x800cf3a4u)
GUTS_BOUNDARY(guts_unmapped_8009c614_boundary, 0x8009c614u)
GUTS_BOUNDARY(guts_unmapped_8009ca58_boundary, 0x8009ca58u)
GUTS_BOUNDARY(guts_exception_fatal_boundary, 0x800114d8u)
GUTS_BOUNDARY(guts_unmapped_800950b0_boundary, 0x800950b0u)
GUTS_BOUNDARY(guts_unmapped_80095574_boundary, 0x80095574u)
GUTS_BOUNDARY(guts_unmapped_800979d4_boundary, 0x800979d4u)
GUTS_BOUNDARY(guts_unmapped_80097c28_boundary, 0x80097c28u)
GUTS_BOUNDARY(guts_unmapped_80099260_boundary, 0x80099260u)
GUTS_BOUNDARY(guts_unmapped_800c58c0_boundary, 0x800c58c0u)
GUTS_BOUNDARY(guts_unmapped_800c59a8_boundary, 0x800c59a8u)
GUTS_BOUNDARY(guts_unmapped_800168b8_boundary, 0x800168b8u)
GUTS_BOUNDARY(guts_unmapped_800168cc_boundary, 0x800168ccu)
GUTS_BOUNDARY(guts_unmapped_80016d74_boundary, 0x80016d74u)
GUTS_BOUNDARY(guts_unmapped_8001b6e0_boundary, 0x8001b6e0u)
GUTS_BOUNDARY(guts_unmapped_8001c644_boundary, 0x8001c644u)
GUTS_BOUNDARY(guts_unmapped_8001c6d8_boundary, 0x8001c6d8u)
GUTS_BOUNDARY(guts_unmapped_8001c784_boundary, 0x8001c784u)
GUTS_BOUNDARY(guts_unmapped_8001cc18_boundary, 0x8001cc18u)
GUTS_BOUNDARY(guts_unmapped_80020af4_boundary, 0x80020af4u)
GUTS_BOUNDARY(guts_unmapped_800242b4_boundary, 0x800242b4u)
GUTS_BOUNDARY(guts_unmapped_800247f4_boundary, 0x800247f4u)
GUTS_BOUNDARY(guts_unmapped_80025658_boundary, 0x80025658u)
GUTS_BOUNDARY(guts_unmapped_80025a24_boundary, 0x80025a24u)
GUTS_BOUNDARY(guts_unmapped_8002838c_boundary, 0x8002838cu)
GUTS_BOUNDARY(guts_unmapped_80028560_boundary, 0x80028560u)
GUTS_BOUNDARY(guts_unmapped_80028a18_boundary, 0x80028a18u)
GUTS_BOUNDARY(guts_unmapped_80028df0_boundary, 0x80028df0u)
GUTS_BOUNDARY(guts_unmapped_800348a4_boundary, 0x800348a4u)
GUTS_BOUNDARY(guts_unmapped_8003497c_boundary, 0x8003497cu)
GUTS_BOUNDARY(guts_unmapped_80034a58_boundary, 0x80034a58u)
GUTS_BOUNDARY(guts_unmapped_800386dc_boundary, 0x800386dcu)
GUTS_BOUNDARY(guts_unmapped_80038740_boundary, 0x80038740u)
GUTS_BOUNDARY(guts_unmapped_800391e0_boundary, 0x800391e0u)
GUTS_BOUNDARY(guts_unmapped_80039ea8_boundary, 0x80039ea8u)
GUTS_BOUNDARY(guts_unmapped_8003a274_boundary, 0x8003a274u)
GUTS_BOUNDARY(guts_unmapped_8003a3e8_boundary, 0x8003a3e8u)
GUTS_BOUNDARY(guts_unmapped_8003a650_boundary, 0x8003a650u)
GUTS_BOUNDARY(guts_unmapped_8003af7c_boundary, 0x8003af7cu)
GUTS_BOUNDARY(guts_unmapped_8003aff0_boundary, 0x8003aff0u)
GUTS_BOUNDARY(guts_unmapped_8003b1d8_boundary, 0x8003b1d8u)
GUTS_BOUNDARY(guts_unmapped_8003b29c_boundary, 0x8003b29cu)
GUTS_BOUNDARY(guts_unmapped_8003ba2c_boundary, 0x8003ba2cu)
GUTS_BOUNDARY(guts_unmapped_8003ba64_boundary, 0x8003ba64u)
GUTS_BOUNDARY(guts_unmapped_8003bb38_boundary, 0x8003bb38u)
GUTS_BOUNDARY(guts_unmapped_8003c2c4_boundary, 0x8003c2c4u)
GUTS_BOUNDARY(guts_unmapped_8003c630_boundary, 0x8003c630u)
GUTS_BOUNDARY(guts_unmapped_8003c80c_boundary, 0x8003c80cu)
GUTS_BOUNDARY(guts_unmapped_8003ec10_boundary, 0x8003ec10u)
GUTS_BOUNDARY(guts_unmapped_8003ec4c_boundary, 0x8003ec4cu)
GUTS_BOUNDARY(guts_unmapped_8003ecf0_boundary, 0x8003ecf0u)
GUTS_BOUNDARY(guts_unmapped_8003f65c_boundary, 0x8003f65cu)
GUTS_BOUNDARY(guts_unmapped_8003f714_boundary, 0x8003f714u)
GUTS_BOUNDARY(guts_unmapped_80044b18_boundary, 0x80044b18u)
GUTS_BOUNDARY(guts_unmapped_800451fc_boundary, 0x800451fcu)
GUTS_BOUNDARY(guts_unmapped_800459d4_boundary, 0x800459d4u)
GUTS_BOUNDARY(guts_unmapped_80046b90_boundary, 0x80046b90u)
GUTS_BOUNDARY(guts_unmapped_80046bf0_boundary, 0x80046bf0u)
GUTS_BOUNDARY(guts_unmapped_80046ef0_boundary, 0x80046ef0u)
GUTS_BOUNDARY(guts_unmapped_80046f0c_boundary, 0x80046f0cu)
GUTS_BOUNDARY(guts_unmapped_80047294_boundary, 0x80047294u)
GUTS_BOUNDARY(guts_unmapped_80047760_boundary, 0x80047760u)
GUTS_BOUNDARY(guts_unmapped_8004ca04_boundary, 0x8004ca04u)
GUTS_BOUNDARY(guts_unmapped_8004cee0_boundary, 0x8004cee0u)
GUTS_BOUNDARY(guts_unmapped_8004cfac_boundary, 0x8004cfacu)
GUTS_BOUNDARY(guts_unmapped_8004d33c_boundary, 0x8004d33cu)
GUTS_BOUNDARY(guts_unmapped_8004d38c_boundary, 0x8004d38cu)
GUTS_BOUNDARY(guts_unmapped_8004d5c8_boundary, 0x8004d5c8u)
GUTS_BOUNDARY(guts_unmapped_8004d7b8_boundary, 0x8004d7b8u)
GUTS_BOUNDARY(guts_unmapped_8004db60_boundary, 0x8004db60u)
GUTS_BOUNDARY(guts_unmapped_80053548_boundary, 0x80053548u)
GUTS_BOUNDARY(guts_unmapped_800567ec_boundary, 0x800567ecu)
GUTS_BOUNDARY(guts_unmapped_800579a0_boundary, 0x800579a0u)
GUTS_BOUNDARY(guts_unmapped_80057a2c_boundary, 0x80057a2cu)
GUTS_BOUNDARY(guts_unmapped_80057b84_boundary, 0x80057b84u)
GUTS_BOUNDARY(guts_unmapped_80059614_boundary, 0x80059614u)
GUTS_BOUNDARY(guts_unmapped_8005a254_boundary, 0x8005a254u)
GUTS_BOUNDARY(guts_unmapped_8005a3cc_boundary, 0x8005a3ccu)
GUTS_BOUNDARY(guts_unmapped_8005a510_boundary, 0x8005a510u)
GUTS_BOUNDARY(guts_unmapped_8005a538_boundary, 0x8005a538u)
GUTS_BOUNDARY(guts_unmapped_8005a6e4_boundary, 0x8005a6e4u)
GUTS_BOUNDARY(guts_unmapped_8005a910_boundary, 0x8005a910u)
GUTS_BOUNDARY(guts_unmapped_8005aa3c_boundary, 0x8005aa3cu)
GUTS_BOUNDARY(guts_unmapped_8005aaf4_boundary, 0x8005aaf4u)
GUTS_BOUNDARY(guts_unmapped_8005adf0_boundary, 0x8005adf0u)
GUTS_BOUNDARY(guts_unmapped_8005b2b8_boundary, 0x8005b2b8u)
GUTS_BOUNDARY(guts_unmapped_8005b330_boundary, 0x8005b330u)
GUTS_BOUNDARY(guts_unmapped_8005b7ec_boundary, 0x8005b7ecu)
GUTS_BOUNDARY(guts_unmapped_8005c208_boundary, 0x8005c208u)
GUTS_BOUNDARY(guts_unmapped_8005e0d8_boundary, 0x8005e0d8u)
GUTS_BOUNDARY(guts_unmapped_8005ff5c_boundary, 0x8005ff5cu)
GUTS_BOUNDARY(guts_unmapped_8006fd68_boundary, 0x8006fd68u)
GUTS_BOUNDARY(guts_unmapped_8006fe2c_boundary, 0x8006fe2cu)
GUTS_BOUNDARY(guts_unmapped_8006fefc_boundary, 0x8006fefcu)
GUTS_BOUNDARY(guts_unmapped_8006ff20_boundary, 0x8006ff20u)
GUTS_BOUNDARY(guts_unmapped_8006ff78_boundary, 0x8006ff78u)
GUTS_BOUNDARY(guts_unmapped_80070f3c_boundary, 0x80070f3cu)
GUTS_BOUNDARY(guts_unmapped_800721c8_boundary, 0x800721c8u)
GUTS_BOUNDARY(guts_unmapped_800721f0_boundary, 0x800721f0u)
GUTS_BOUNDARY(guts_unmapped_80074f80_boundary, 0x80074f80u)
GUTS_BOUNDARY(guts_unmapped_8007b694_boundary, 0x8007b694u)
GUTS_BOUNDARY(guts_unmapped_8007b9fc_boundary, 0x8007b9fcu)
GUTS_BOUNDARY(guts_unmapped_8007dbd0_boundary, 0x8007dbd0u)
GUTS_BOUNDARY(guts_unmapped_8007e634_boundary, 0x8007e634u)
GUTS_BOUNDARY(guts_unmapped_8007f9b0_boundary, 0x8007f9b0u)
GUTS_BOUNDARY(guts_unmapped_80081a00_boundary, 0x80081a00u)
GUTS_BOUNDARY(guts_unmapped_80081f64_boundary, 0x80081f64u)
GUTS_BOUNDARY(guts_unmapped_80082628_boundary, 0x80082628u)
GUTS_BOUNDARY(guts_unmapped_80089e80_boundary, 0x80089e80u)
GUTS_BOUNDARY(guts_unmapped_80089f9c_boundary, 0x80089f9cu)
GUTS_BOUNDARY(guts_unmapped_8008b348_boundary, 0x8008b348u)
GUTS_BOUNDARY(guts_unmapped_8008cf20_boundary, 0x8008cf20u)
GUTS_BOUNDARY(guts_unmapped_8008ebfc_boundary, 0x8008ebfcu)
GUTS_BOUNDARY(guts_unmapped_80090374_boundary, 0x80090374u)
GUTS_BOUNDARY(guts_unmapped_80098a38_boundary, 0x80098a38u)
GUTS_BOUNDARY(guts_unmapped_800a3a00_boundary, 0x800a3a00u)
GUTS_BOUNDARY(guts_unmapped_800a7fa4_boundary, 0x800a7fa4u)
GUTS_BOUNDARY(guts_unmapped_800bc814_boundary, 0x800bc814u)
GUTS_BOUNDARY(guts_unmapped_800e5014_boundary, 0x800e5014u)
GUTS_BOUNDARY(guts_unmapped_800e6140_boundary, 0x800e6140u)
GUTS_BOUNDARY(guts_unmapped_800e61d8_boundary, 0x800e61d8u)
GUTS_BOUNDARY(guts_unmapped_800e6690_boundary, 0x800e6690u)
GUTS_BOUNDARY(guts_unmapped_800e764c_boundary, 0x800e764cu)
GUTS_BOUNDARY(guts_unmapped_800e6bb4_boundary, 0x800e6bb4u)
GUTS_BOUNDARY(guts_unmapped_800e9014_boundary, 0x800e9014u)
GUTS_BOUNDARY(guts_unverified_800f01c8_boundary, 0x800f01c8u)
#undef GUTS_BOUNDARY
#endif

RecompFunction *war_lookup(gpr target)
{
    const uint32_t pc = (uint32_t)target;
    if (log_site(machine.dispatch_log_counts, machine.pc) || pc == 0x80094728u)
        printf("DISPATCH from=%08" PRIx32 " target=%08" PRIx32 "\n", machine.pc, pc);
#if !WAR_IMAGE_IS_FIXTURE
    if (target == S32(pc)) {
        switch (pc) {
        case 0x800aac7cu: return guts_video_edge_callback;
        case 0x800ab03cu: return guts_vsync_irq;
        case 0x800ab0b8u: return guts_video_clock_callback;
        case 0x800a06c8u: return guts_adc_callback;
        case 0x800a55c0u: return guts_service_sound_callback;
        case 0x800a1324u: return guts_cabinet_poll_callback;
        case 0x800add4cu: return guts_console_flush;
        case 0x800ab22cu: return guts_original_800ab22c;
        case 0x80077180u: return guts_original_80077180;
        case 0x800c46d8u: return guts_initialize_smc;
        case 0x80094728u: return guts_pre_start_game;
        case 0x800c88f4u: return guts_format_output;
        case 0x800c51bcu: return guts_network_device_start;
        case 0x800c35d8u: return guts_smc_open_worker;
        case 0x800c368cu: return guts_smc_open;
        case 0x800c2ee0u: return guts_smc_ioctl;
        case 0x800956d8u: return xinu_queue_insert;
        case 0x800a9b50u: return guts_syscall_dispatch;
        case 0x8008d518u: return guts_smc_ioctl_completion;
        case 0x800e7900u: return guts_original_800e7900;
        case 0x800c47bcu: return guts_smc_config_worker;
        case 0x800e8aa0u: return guts_original_800e8aa0;
        case 0x80092a84u: return guts_original_80092a84;
        case 0x800c6c28u: return guts_original_800c6c28;
        case 0x80093288u: return guts_original_80093288;
        case 0x80092ed4u: return guts_original_80092ed4;
        case 0x800943c4u: return guts_original_800943c4;
        case 0x800940fcu: return guts_original_800940fc;
        case 0x80091f5cu: return guts_original_80091f5c;
        case 0x80098030u: return guts_original_80098030;
        case 0x800c3410u: return guts_smc_write;
        case 0x800c2e64u: return guts_smc_write_worker;
        case 0x800c3d80u: return guts_smc_tx_worker;
        case 0x800c4688u: return guts_smc_irq;
        case 0x800c3f58u: return guts_smc_rx_worker;
        case 0x800c417cu: return guts_smc_irq_worker;
        case 0x80092db0u: return guts_original_80092db0;
        case 0x800c3bbcu: return guts_original_800c3bbc;
        case 0x800c3a4cu: return guts_original_800c3a4c;
        case 0x800c3944u: return guts_original_800c3944;
        case 0x80099dd8u: return guts_original_80099dd8;
        case 0x80092774u: return guts_original_80092774;
        case 0x80091778u: return guts_original_80091778;
        case 0x800c53f4u: return guts_original_800c53f4;
        case 0x800c555cu: return guts_original_800c555c;
        case 0x8005ea2cu: return guts_original_8005ea2c;
        case 0x800bcfc4u: return guts_original_800bcfc4;
        case 0x8005e9d4u: return guts_original_8005e9d4;
        case 0x800bf410u: return guts_original_800bf410;
        case 0x800bd204u: return guts_original_800bd204;
        case 0x800bf490u: return guts_original_800bf490;
        case 0x800bf220u: return guts_original_800bf220;
        case 0x800bf1c0u: return guts_original_800bf1c0;
        case 0x800b830cu: return guts_original_800b830c;
        case 0x800bed18u: return guts_original_800bed18;
        case 0x800be884u: return guts_original_800be884;
        case 0x800bd468u: return guts_original_800bd468;
        case 0x800bf2c8u: return guts_original_800bf2c8;
        case 0x800bf18cu: return guts_original_800bf18c;
        case 0x800bf3d4u: return guts_original_800bf3d4;
        case 0x800bee94u: return guts_original_800bee94;
        case 0x800be6f8u: return guts_original_800be6f8;
        case 0x800beb7cu: return guts_original_800beb7c;
        case 0x800bf368u: return guts_original_800bf368;
        case 0x800be548u: return guts_original_800be548;
        case 0x800bd94cu: return guts_original_800bd94c;
        case 0x8009c1c4u: return guts_nile_ide_irq;
        case 0x800bd2ccu: return ata_interrupt;
        case 0x800bd8ecu: return guts_original_800bd8ec;
        case 0x800b8278u: return guts_original_800b8278;
        case 0x80039d10u: return guts_original_80039d10;
        case 0x800967b0u: return guts_original_800967b0;
        case 0x80081268u: return guts_original_80081268;
        case 0x800e63f8u: return guts_original_800e63f8;
        case 0x8008a0c8u: return guts_original_8008a0c8;
        case 0x80081d5cu: return guts_original_80081d5c;
        case 0x80081df4u: return guts_original_80081df4;
        case 0x80081cfcu: return guts_original_80081cfc;
        case 0x8008c5f4u: return guts_original_8008c5f4;
        case 0x8008ab84u: return guts_original_8008ab84;
        case 0x800ed7fcu: return guts_original_800ed7fc;
        case 0x800e8b74u: return guts_original_800e8b74;
        case 0x800ed688u: return guts_original_800ed688;
        case 0x8008d560u: return guts_original_8008d560;
        case 0x800b738cu: return guts_original_800b738c;
        case 0x800b70f0u: return guts_original_800b70f0;
        case 0x800e9904u: return guts_original_800e9904;
        case 0x800b9df0u: return guts_original_800b9df0;
        case 0x800eb27cu: return guts_original_800eb27c;
        case 0x800b9204u: return guts_original_800b9204;
        case 0x800b9640u: return guts_original_800b9640;
        case 0x800b9bc0u: return guts_original_800b9bc0;
        case 0x800b9b24u: return guts_original_800b9b24;
        case 0x800b9da8u: return guts_original_800b9da8;
        case 0x800b9008u: return guts_original_800b9008;
        case 0x800b87b0u: return guts_original_800b87b0;
        case 0x800b97fcu: return guts_original_800b97fc;
        case 0x800b912cu: return guts_original_800b912c;
        case 0x800b8804u: return guts_original_800b8804;
        case 0x800eb3c0u: return guts_original_800eb3c0;
        case 0x800b9ac4u: return guts_original_800b9ac4;
        case 0x800b9a34u: return guts_original_800b9a34;
        case 0x8008df58u: return guts_original_8008df58;
        case 0x800b960cu: return guts_original_800b960c;
        case 0x800be9f4u: return guts_original_800be9f4;
        case 0x800b9274u: return guts_original_800b9274;
        case 0x800ec128u: return guts_original_800ec128;
        case 0x800a8d44u: return guts_board_start;
        case 0x8009bd08u: return register_irq_handler;
        case 0x8009bd38u: return set_nile_irq_route;
        case 0x8009bd94u: return enable_ioasic_irq_source;
        case 0x8009be28u: return enable_sio_irq_source;
        case 0x8009c0d8u: return guts_nile_irq1_handler;
        case 0x8009c168u: return guts_nile_irq2_handler;
        case 0x8009c2a8u: return guts_ioasic_irq_handler;
        case 0x8009c408u: return guts_sio_irq_handler;
        case 0x800a2f90u: return guts_complete_sound_packet;
        case 0x800a3004u: return guts_sound_diagnostic_reply;
        case 0x800a5a68u: return guts_dcs_soundout_irq;
        case 0x800a5d90u: return guts_dcs_soundin_irq;
        case 0x800a5f5cu: return guts_dcs_fifo_irq;
        case 0x800a9114u: return guts_watchdog_handler;
        case 0x800a9bd4u: return guts_exception_dispatch;
        case 0x800d52bcu: return glide_fifo_write_register;
        case 0x800d5358u: return glide_direct_read_register;
        case 0x800b469cu: return guts_initialize_device_callback;
        case 0xa0010048u: return start_uncached;
        case 0xa009b280u: return initialize_cache_tags;
        case 0x800100e8u: return resume_cached;
        case 0xa009b9b0u: return invalidate_tlb_slot;
        case 0x800101ecu:
            if (machine.pc == 0x800116f4u) return return_to_translated_caller;
            break;
        case 0x8001014cu:
            /* The assembly routine returns through saved a3. Re-enter the
               generated host caller after its normal MIPS delay slot. */
            if (machine.pc == 0x80010d0cu || machine.pc == 0x80010db0u ||
                machine.pc == 0x80010e68u) {
                return return_to_translated_caller;
            }
            break;
        }
        switch (pc) {
#define WAR_DISPATCH(address, function) case address: return function;
#include "dispatch.inc"
#undef WAR_DISPATCH
        }
    }
#endif
    stop("untranslated-indirect-target", target);
    return NULL;
}

gpr cop0_reg_read(recomp_context *ctx, int reg)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    (void)ctx;
    uint32_t value;
    switch (reg) {
    case 0: case 2: case 3: case 5: case 6: case 8: case 10: case 14: case 17: case 18: case 30:
        return S32(machine.cp0[reg]);
    case 4: return S32(machine.context);
    case 20: return S32(machine.xcontext);
    case 9:
        if (!machine.first_count) {
            printf("CP0 read Count pc=%08" PRIx32 " value=%08" PRIx32 "\n",
                   machine.pc, machine.timer.count);
            machine.first_count = true;
        }
        return S32(machine.timer.count);
    case 11: value = machine.timer.compare; break;
    case 12: value = machine.status; break;
    case 13:
        advance_devices();
        value = pending_cause();
        break;
    case 15: value = CPU_PRID_REFERENCE; break;
    case 16: value = machine.config; break;
    default: stop("unmodeled-cp0-read", (uint64_t)reg); return 0;
    }
    if (!machine.bus.fpga_bits || (reg != 15 && reg != 16)) {
        if (log_site(machine.cp0_log_counts, machine.pc))
            printf("CP0 read reg=%d pc=%08" PRIx32 " value=%08" PRIx32 "\n", reg, machine.pc, value);
    }
    return S32(value);
}

void cop0_reg_write(recomp_context *ctx, int reg, gpr value)
{
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    (void)ctx;
    if (machine.pc < 0xa009b9b0u || machine.pc >= 0xa009ba38u) {
        if (log_site(machine.cp0_log_counts, machine.pc))
            printf("CP0 write reg=%d pc=%08" PRIx32 " value=%08" PRIx32 "\n", reg, machine.pc, U32(value));
    }
    switch (reg) {
    case 0: machine.cp0[0] = U32(value) & 0x3fu; return;
    case 2: case 3: machine.cp0[reg] = U32(value) & 0x3fffffffu; return;
    case 4: machine.context = (machine.context & UINT64_C(0xffffffff00000000)) |
                              (U32(value) & 0xff800000u) | (machine.context & 0x007ffff0u); return;
    case 5: machine.cp0[5] = U32(value) & 0x01ffe000u; return;
    case 6: machine.cp0[6] = U32(value) & 0x3fu; return;
    case 10: machine.cp0[10] = U32(value) & 0xffffe0ffu; return;
    case 14: case 17: case 18: case 30: machine.cp0[reg] = U32(value); return;
    case 20: machine.xcontext = U32(value) & 0xffffff80u; return;
    case 9: machine.timer.count = U32(value); return;
    case 11: r5000_timer_write_compare(&machine.timer, U32(value)); return;
    case 12:
        if ((U32(value) & 7) == 1 && machine.pc != 0x8001104cu) {
            stop("interrupt-delivery-unimplemented", value);
        }
        machine.status = U32(value);
        refresh_fast_step_boundary();
        machine.cpu.f_odd = &machine.cpu.fpr_words[(machine.status & (1u << 26)) ? 2 : 1];
        return;
    case 13:
        machine.cause = (machine.cause & ~0x300u) | (U32(value) & 0x300u);
        refresh_fast_step_boundary();return;
    case 28: machine.tag_lo = U32(value); return;
    case 29: machine.tag_hi = U32(value); return;
    case 16:
        machine.config = (machine.config & ~U32(CPU_CONFIG_WRITE_MASK)) |
                         (U32(value) & CPU_CONFIG_WRITE_MASK);
        return;
    default: stop("unmodeled-cp0-write", (uint64_t)reg);
    }
}

void cop0_reg_write64(recomp_context *ctx, int reg, gpr value)
{
    if (reg == 4 || reg == 20) {
        if (log_site(machine.cp0_log_counts, machine.pc))
            printf("CP0 write64 reg=%d pc=%08" PRIx32 " value=%016" PRIx64 "\n", reg, machine.pc, value);
        if (reg == 4) machine.context = value & UINT64_C(0xffffffffff800000);
        else machine.xcontext = value & UINT64_C(0xfffffffe00000000);
        return;
    }
    cop0_reg_write(ctx, reg, value);
}

void cop0_status_write(recomp_context *ctx, gpr value)
{
    cop0_reg_write(ctx, 12, value);
}

gpr cop0_status_read(recomp_context *ctx)
{
    return cop0_reg_read(ctx, 12);
}

gpr get_cop1_cs(void)
{
    return S32(war_fcsr_with_cc(&machine.cpu, machine.fcsr));
}

void set_cop1_cs(gpr value)
{
    apply_fpu_rounding(U32(value));
    machine.fcsr = U32(value);
    war_fcsr_set_cc(&machine.cpu, U32(value));
    if (log_site(machine.cp0_log_counts, machine.pc))
        printf("COP1 write FCSR pc=%08" PRIx32 " value=%08" PRIx32 "\n", machine.pc, machine.fcsr);
}

static bool load_payload(const char *path)
{
    const uint32_t offset = WAR_IMAGE_PADDR & 0x1fffffffu;
    if (offset > VEGAS_RAM_SIZE || WAR_IMAGE_MEMORY_SIZE > VEGAS_RAM_SIZE - offset) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    uint8_t *image = machine.bus.ram + offset;
    const size_t count = fread(image, 1, WAR_IMAGE_FILE_SIZE, file);
    const bool exact = count == WAR_IMAGE_FILE_SIZE && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!exact) {
        return false;
    }
    for (size_t i = WAR_IMAGE_FILE_SIZE; i < WAR_IMAGE_MEMORY_SIZE; ++i) {
        if (image[i] != 0) {
            return false;
        }
    }
    return true;
}

static int compare_pc(const void *left, const void *right)
{
    const uint32_t a = *(const uint32_t *)left, b = *(const uint32_t *)right;
    return (a > b) - (a < b);
}

static void report_profile(void)
{
    if (!machine.profile_count) return;
    qsort(machine.profile_pc, machine.profile_count, sizeof *machine.profile_pc, compare_pc);
    unsigned top_count[6] = {0};
    uint32_t top_pc[6] = {0};
    for (unsigned first = 0; first < machine.profile_count;) {
        unsigned end = first + 1;
        while (end < machine.profile_count && machine.profile_pc[end] == machine.profile_pc[first]) ++end;
        for (unsigned rank = 0; rank < 6; ++rank) {
            if (end - first <= top_count[rank]) continue;
            for (unsigned j = 5; j > rank; --j) {
                top_count[j] = top_count[j - 1];
                top_pc[j] = top_pc[j - 1];
            }
            top_count[rank] = end - first;
            top_pc[rank] = machine.profile_pc[first];
            break;
        }
        first = end;
    }
    for (unsigned i = 0; i < 6 && top_count[i]; ++i)
        printf("PROFILE pc=%08" PRIx32 " samples=%u total=%u stride=262144\n",
               top_pc[i], top_count[i], machine.profile_count);
}

static void run_initial_guest(void)
{
    recomp_entrypoint(machine.bus.ram, &machine.cpu);
#if !WAR_IMAGE_IS_FIXTURE
    war_lookup(machine.cpu.r31)(machine.bus.ram, &machine.cpu);
    if (machine.pc == 0x80010118u && machine.cpu.r31 == S32(0x80010114u)) {
        printf("RETURN next=80010114 fpga-result=%08" PRIx32 "\n", U32(machine.cpu.r2));
        stop("fpga-guest-timeout", machine.cpu.r2);
    }
    stop("unexpected-original-return", machine.cpu.r2);
#endif
}

#if WAR_GUEST_FIBERS
static VOID CALLBACK start_boot_fiber(void *unused)
{
    (void)unused;
    run_initial_guest();
    abort();
}
#endif

static bool parse_unsigned_option(const char *digits, uint64_t maximum, uint64_t *result)
{
    if (!digits || *digits < '0' || *digits > '9') return false;
    unsigned length = 0;
    while (digits[length]) {
        if (length >= 20 || digits[length] < '0' || digits[length] > '9') return false;
        ++length;
    }
    char *end;
    errno = 0;
    const uint64_t value = strtoull(digits, &end, 10);
    if (errno || *end || value > maximum) return false;
    *result = value;
    return true;
}

int main(int argc, char **argv)
{
    bool timeout = false;
#if WAR_GUEST_FIBERS
    bool instruction_limit_explicit = false;
#endif
    machine.instruction_limit = default_instruction_limit;
    machine.frame_capture_limit = 128;
    machine.position_limit = 4096;
    machine.packet_window.limit = 512u;
    machine.frame_capture_stride = 1;
    machine.audio_frame_limit = 1000000u;
#if WAR_GUEST_FIBERS
    machine.swap_performance_limit=4096u;
#endif
    bool audio_transfer_after_set=false;
    bool dsp_direct_requested=false,dsp_static_requested=false;
    const char *sound_rom = NULL, *disk_image = NULL, *packet_audit_path = NULL;
    for (int i = 2; i < argc && !WAR_IMAGE_IS_FIXTURE; ++i) {
        if (strcmp(argv[i], "--fpga-timeout") == 0) {
            timeout = true;
        } else if (strcmp(argv[i], "--audio-transfer-audit") == 0) {
            machine.audio_transfer_audit=true;
        } else if (strcmp(argv[i], "--audio-transfer-audit-after-instructions") == 0 && i+1<argc) {
            audio_transfer_after_set=true;
            if (!parse_unsigned_option(argv[++i],UINT64_C(50000000000),&machine.audio_transfer_after)) return 2;
#if WAR_GUEST_FIBERS
        } else if (strcmp(argv[i], "--nvram-file") == 0 && i+1<argc) {
            if (machine.nvram_path || !*argv[i+1] || strlen(argv[i+1])>=MAX_PATH) return 2;
            machine.nvram_path=argv[++i];
        } else if (strcmp(argv[i], "--phase-audit") == 0) {
            if(machine.phase_audit)return 2;
            machine.phase_audit=true;
        } else if (strcmp(argv[i], "--live-window") == 0) {
            machine.live_enabled = true;
        } else if (strcmp(argv[i], "--prefer-performance-cores") == 0) {
            if(prefer_cpu_cores)return 2;
            prefer_cpu_cores=true;
        } else if (strcmp(argv[i],"--owner-cpu-audit")==0) {
            if(machine.owner_cpu_audit)return 2;
            machine.owner_cpu_audit=true;machine.performance_audit=true;
        } else if (strcmp(argv[i],"--owner-cpu-audit-after-instructions")==0 && i+1<argc) {
            if(machine.owner_cpu_after_set ||
                !parse_unsigned_option(argv[++i],UINT64_C(50000000000),&machine.owner_cpu_after))return 2;
            machine.owner_cpu_after_set=true;
        } else if (strcmp(argv[i], "--no-live-audio") == 0) {
            if (machine.no_live_audio) return 2;
            machine.no_live_audio = true;
        } else if (strcmp(argv[i],"--headless-host-maintenance")==0 ||
                   strcmp(argv[i],"--headless-host-maintenance-legacy")==0 ||
                   strcmp(argv[i],"--headless-display-maintenance")==0) {
            if(machine.hidden_host_maintenance)return 2;
            machine.hidden_host_maintenance=true;
            machine.hidden_display_maintenance=!strcmp(argv[i],"--headless-display-maintenance");
            machine.hidden_legacy_maintenance=!strcmp(argv[i],"--headless-host-maintenance-legacy");
        } else if (strcmp(argv[i], "--headless-live-pacing") == 0 ||
                   strcmp(argv[i], "--headless-live-pacing-legacy") == 0) {
            if(machine.realtime_cpu_pacing || headless_guest_pacing)return 2;
            headless_guest_pacing=true;machine.realtime_cpu_pacing=true;
            headless_legacy_pacing=strcmp(argv[i],"--headless-live-pacing-legacy")==0;
        } else if (strcmp(argv[i], "--realtime-cpu-pacing") == 0) {
            if(headless_guest_pacing)return 2;
            machine.realtime_cpu_pacing=true;
        } else if (strcmp(argv[i], "--realtime-dsp-diagnostic") == 0) {
            machine.offscreen_realtime_audio=true;machine.live_realtime_audio=true;
        } else if (strcmp(argv[i], "--cpu-gpu-profile") == 0) {
            if(machine.cpu_gpu_profile)return 2;
            machine.cpu_gpu_profile=true;machine.performance_audit=true;
            machine.bus.voodoo_renderer_profiling=true;
        } else if (strcmp(argv[i], "--cpu-gpu-profile-after-instructions") == 0 && i+1<argc) {
            if(machine.cpu_gpu_profile_after_set || !parse_unsigned_option(argv[++i],UINT64_MAX,&machine.cpu_gpu_profile_after) ||
               !machine.cpu_gpu_profile_after)return 2;
            machine.cpu_gpu_profile_after_set=true;
        } else if (strcmp(argv[i], "--self-owner-profile") == 0) {
            if(owner_self_enabled318)return 2;
            owner_self_enabled318=true;
        } else if (strcmp(argv[i], "--dsp-direct-ops") == 0) {
            if(dsp_direct_requested || dsp_static_requested)return 2;
            dsp_direct_requested=true;dcs_set_direct_ops(true);
        } else if (strcmp(argv[i], "--dsp-static-ops") == 0) {
            if(dsp_direct_requested || dsp_static_requested)return 2;
            dsp_static_requested=true;dcs_set_static_ops327(true);
        } else if (strcmp(argv[i], "--fifo-header-cache") == 0) {
            vegas_set_fifo_header_cache(true);
        } else if (strcmp(argv[i], "--zero-pixel-beam-fast") == 0) {
            vegas_set_zero_pixel_fast(true);
        } else if (strcmp(argv[i], "--renderer-profile") == 0) {
            machine.bus.voodoo_renderer_profiling=true;
        } else if (strcmp(argv[i], "--performance-audit") == 0) {
            machine.performance_audit=true;
        } else if (strcmp(argv[i], "--swap-performance-audit") == 0) {
            machine.swap_performance_audit=true;machine.performance_audit=true;
        } else if (strcmp(argv[i], "--swap-work-audit") == 0) {
            if(machine.swap_work_audit)return 2;
            machine.swap_work_audit=true;machine.performance_audit=true;
        } else if (strcmp(argv[i], "--work-audit-after-instructions") == 0 && i+1<argc) {
            if(machine.swap_work_after_set ||
               !parse_unsigned_option(argv[++i],UINT64_C(70500000000),&machine.swap_work_after))return 2;
            machine.swap_work_after_set=true;
        } else if (strcmp(argv[i], "--swap-audit-after-instructions") == 0 && i+1<argc) {
            if (!parse_unsigned_option(argv[++i],UINT64_MAX,&machine.swap_performance_after)) return 2;
        } else if (strcmp(argv[i], "--swap-audit-limit") == 0 && i+1<argc) {
            uint64_t limit;
            if (!parse_unsigned_option(argv[++i],4096u,&limit) || !limit) return 2;
            machine.swap_performance_limit=(unsigned)limit;
        } else if (strcmp(argv[i], "--inverted-mouse-y") == 0) {
            machine.inverted_mouse_y=true;machine.inverted_mouse_y_override=true;
        } else if (strcmp(argv[i], "--normal-mouse-y") == 0) {
            machine.inverted_mouse_y=false;machine.inverted_mouse_y_override=true;
        } else if (strcmp(argv[i], "--live-audio-clock") == 0 && i + 1 < argc) {
            const char *clock_mode=argv[++i];
            if (strcmp(clock_mode,"realtime") && strcmp(clock_mode,"guest")) return 2;
            machine.live_realtime_audio=strcmp(clock_mode,"realtime")==0;
        } else if (strcmp(argv[i], "--mouse-sensitivity") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i], WAR_MOUSE_SENSITIVITY_MAX, &value) || !value) return 2;
            machine.mouse_sensitivity = (unsigned)value;
        } else if (strcmp(argv[i], "--menu-mouse-sensitivity") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i],WAR_MOUSE_SENSITIVITY_MAX,&value) || !value) return 2;
            machine.menu_mouse_sensitivity=(unsigned)value;
        } else if ((strcmp(argv[i], "--mouse-divisor") == 0 || strcmp(argv[i], "--menu-mouse-divisor") == 0) && i + 1 < argc) {
            const bool menu=strcmp(argv[i],"--menu-mouse-divisor")==0;
            uint64_t value;
            if (!parse_unsigned_option(argv[++i],WAR_MOUSE_DIVISOR_MAX,&value) || !value) return 2;
            if (menu) machine.menu_mouse_divisor=(unsigned)value;
            else machine.mouse_divisor=(unsigned)value;
#endif
        } else if (strcmp(argv[i], "--host-settings") == 0 && i+1<argc) {
#if WAR_GUEST_FIBERS
            if (machine.settings_path) return 2;
            machine.settings_path=argv[++i];
#else
            return 2;
#endif
        } else if (strcmp(argv[i], "--calibration-sweep") == 0) {
            if (machine.calibration_complete) return 2;
            machine.calibration_sweep = true;
        } else if(strcmp(argv[i],"--renderer")==0 && i+1<argc) {
            const char *name=argv[++i];
            if(strcmp(name,"software") && strcmp(name,"gpu") && strcmp(name,"dx12"))return 2;
            machine.bus.voodoo_gpu_requested=strcmp(name,"software")!=0;
            machine.bus.voodoo_backend_requested=!strcmp(name,"dx12")?WAR_GPU_D3D12:WAR_GPU_D3D11;
        } else if (strcmp(argv[i], "--renderer-threads") == 0 && i+1<argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i],8,&value) || (value!=1 && value!=2 && value!=4 && value!=8)) return 2;
            machine.bus.voodoo_renderer_threads=(unsigned)value;
        } else if (strcmp(argv[i], "--calibration-sweep-complete") == 0) {
            if (machine.calibration_sweep) return 2;
            machine.calibration_complete = true;
        } else if (strcmp(argv[i], "--input-replay") == 0 && i + 1 < argc) {
            if (machine.replay_enabled || !war_input_replay_load(&machine.input_replay, argv[++i])) {
                fputs("Invalid bounded cabinet input replay.\n", stderr); return 2;
            }
            machine.replay_enabled = true;
        } else if (strcmp(argv[i], "--instruction-limit") == 0 && i + 1 < argc) {
#if WAR_GUEST_FIBERS
            instruction_limit_explicit = true;
#endif
            char *end;
            const char *digits = argv[++i];
            errno = 0;
            const uint64_t limit = strtoull(digits, &end, 10);
            if (errno || end == digits || *end || *digits == '-' || !limit) return 2;
            machine.instruction_limit = limit;
        } else if (strcmp(argv[i], "--unbatched-delay") == 0) {
            machine.unbatched_delay = true;
        } else if (strcmp(argv[i], "--profile") == 0) {
            machine.profile = true;
        } else if (strcmp(argv[i], "--trace-detail") == 0) {
            machine.trace_detail = true;
        } else if (strcmp(argv[i], "--capture-bmp") == 0 && i + 1 < argc) {
            machine.capture_path = argv[++i];
        } else if (strcmp(argv[i], "--scanout-bmp") == 0 && i + 1 < argc) {
            machine.scanout_path = argv[++i];
        } else if (strcmp(argv[i], "--console-bmp") == 0 && i + 1 < argc) {
            machine.console_path = argv[++i];
        } else if (strcmp(argv[i], "--audio-wav") == 0 && i + 1 < argc) {
            machine.audio_path = argv[++i];
        } else if (strcmp(argv[i], "--audio-frame-limit") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i], 10000000u, &value) || !value) return 2;
            machine.audio_frame_limit = (unsigned)value;
        } else if (strcmp(argv[i], "--audio-after-instructions") == 0 && i + 1 < argc) {
            if (!parse_unsigned_option(argv[++i], UINT64_MAX, &machine.audio_capture_after)) return 2;
        } else if (strcmp(argv[i], "--emitter-audit-after-instructions") == 0 && i + 1 < argc) {
            if (!parse_unsigned_option(argv[++i],UINT64_C(100000000000),&machine.emitter_after)) return 2;
            machine.emitter_audit=true;
        } else if (strcmp(argv[i], "--position-audit-after-instructions") == 0 && i + 1 < argc) {
            if (!parse_unsigned_option(argv[++i],UINT64_C(100000000000),&machine.position_after)) return 2;
            machine.position_audit=true;
        } else if (strcmp(argv[i], "--position-audit-limit") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i],4096u,&value) || !value) return 2;
            machine.position_limit=(unsigned)value;
            machine.position_audit=true;
        } else if (strcmp(argv[i], "--packet-audit-after-instructions") == 0 && i + 1 < argc) {
            if (!parse_unsigned_option(argv[++i], UINT64_C(100000000000), &machine.packet_window.after)) return 2;
            machine.packet_window_enabled = true;
        } else if (strcmp(argv[i], "--packet-audit-limit") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i], 4096u, &value) || !value) return 2;
            machine.packet_window.limit = (unsigned)value;
            machine.packet_window_enabled = true;
        } else if (strcmp(argv[i], "--packet-audit") == 0 && i + 1 < argc) {
            packet_audit_path = argv[++i];
        } else if (strcmp(argv[i], "--texture-fixture-dir") == 0 && i + 1 < argc) {
            machine.texture_fixture_dir=argv[++i];
        } else if (strcmp(argv[i], "--game-frame-dir") == 0 && i + 1 < argc) {
            machine.game_frame_dir = argv[++i];
        } else if (strcmp(argv[i], "--frame-aux-dir") == 0 && i + 1 < argc) {
            machine.frame_aux_dir=argv[++i];
        } else if (strcmp(argv[i], "--campaign-capture-only") == 0) {
            machine.campaign_capture_only = true;
        } else if (strcmp(argv[i], "--continue-after-capture-limit") == 0) {
            machine.continue_after_capture_limit = true;
        } else if (strcmp(argv[i], "--bounded-session-trace") == 0) {
            machine.bounded_session_trace = true;
        } else if (strcmp(argv[i], "--game-frame-limit") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i], 4096, &value) || !value) return 2;
            machine.frame_capture_limit = (unsigned)value;
        } else if (strcmp(argv[i], "--game-frame-stride") == 0 && i + 1 < argc) {
            uint64_t value;
            if (!parse_unsigned_option(argv[++i], 600, &value) || !value) return 2;
            machine.frame_capture_stride = (unsigned)value;
        } else if (strcmp(argv[i], "--game-frame-after-instructions") == 0 && i + 1 < argc) {
            if (!parse_unsigned_option(argv[++i], UINT64_MAX, &machine.frame_capture_after)) return 2;
        } else if (strcmp(argv[i], "--game-frame-resume-after-instructions") == 0 && i+1<argc) {
            if(machine.frame_resume_after || !parse_unsigned_option(argv[++i],UINT64_C(84000000000),
                &machine.frame_resume_after) || !machine.frame_resume_after)return 2;
        } else if (strcmp(argv[i], "--asset-capture-dir") == 0 && i + 1 < argc) {
            machine.asset_capture_dir = argv[++i];
        } else if (strcmp(argv[i], "--disk-image") == 0 && i + 1 < argc) {
            disk_image = argv[++i];
        } else if (strcmp(argv[i], "--sound-rom") == 0 && i + 1 < argc) {
            sound_rom = argv[++i];
        } else {
            fputs("Unknown argument or missing sound ROM path.\n", stderr);
            return 2;
        }
    }
    if (argc < 2 || (WAR_IMAGE_IS_FIXTURE && argc != 2)) {
        fputs("Usage: diagnostic.exe <payload.bin> [--fpga-timeout] [--sound-rom path] [--disk-image path] [--trace-detail] [--unbatched-delay] [--profile] [--instruction-limit steps] [--capture-bmp path] [--scanout-bmp path] [--console-bmp path] [--audio-wav path] [--calibration-sweep | --calibration-sweep-complete]\n", stderr);
        return 2;
    }
    if (audio_transfer_after_set && (!machine.audio_transfer_audit ||
        machine.audio_transfer_after>=machine.instruction_limit)) return 2;
    if (machine.frame_aux_dir && !machine.game_frame_dir) return 2;
    if(machine.frame_resume_after && (!machine.game_frame_dir || !machine.continue_after_capture_limit ||
       !machine.frame_capture_limit || machine.frame_capture_limit>2048u ||
       machine.frame_resume_after<=machine.frame_capture_after ||
       machine.frame_resume_after>=machine.instruction_limit))return 2;
    if (machine.frame_aux_dir) machine.bus.voodoo_swap_audit=audit_swap_aux;
#if WAR_GUEST_FIBERS
    /* No external PID,thread,output path or guest-controlled context is accepted. */
    if(owner_self_enabled318 && (machine.live_enabled || !machine.no_live_audio ||
       !machine.hidden_host_maintenance || !machine.performance_audit || !sound_rom ||
       !machine.replay_enabled || !instruction_limit_explicit ||
       !machine.instruction_limit || machine.instruction_limit>UINT64_C(84000000000) ||
       machine.live_realtime_audio || machine.offscreen_realtime_audio ||
       machine.realtime_cpu_pacing || machine.cpu_gpu_profile || headless_guest_pacing))return 2;
    if(!war_deferred_count_preference(&machine.deferred_count))return 2;
    if(!war_count_execution_options_valid(machine.deferred_count,machine.instruction_limit))return 2;
    printf("FEATURE deferred-count requested=%u selected=%u\n",
        machine.deferred_count,machine.deferred_count);
    if(!war_phase_start(machine.phase_audit))return 2;
    if(machine.swap_work_after_set && !machine.swap_work_audit)return 2;
    if(machine.swap_work_audit) {
        if(machine.live_enabled || !machine.no_live_audio || !sound_rom ||
           !instruction_limit_explicit || !machine.instruction_limit ||
           machine.instruction_limit>UINT64_C(70500000000) ||
           machine.swap_work_after>=machine.instruction_limit ||
           machine.live_realtime_audio || machine.offscreen_realtime_audio ||
           machine.realtime_cpu_pacing)return 2;
        machine.bus.voodoo_swap_audit=audit_swap_aux;
    }
    if((machine.cpu_gpu_profile_after_set && !machine.cpu_gpu_profile) ||
       (machine.cpu_gpu_profile && machine.cpu_gpu_profile_after>=machine.instruction_limit))return 2;
    if (machine.swap_performance_audit) {
        if (!machine.instruction_limit || machine.instruction_limit>UINT64_C(50000000000) ||
            machine.swap_performance_after>=machine.instruction_limit) return 2;
        machine.bus.voodoo_swap_audit=audit_swap_aux;
    } else if (machine.swap_performance_after || machine.swap_performance_limit!=4096u) return 2;
    if(machine.hidden_host_maintenance && (machine.live_enabled || !machine.no_live_audio ||
       !machine.performance_audit || !instruction_limit_explicit || !sound_rom ||
       !machine.instruction_limit || machine.instruction_limit>UINT64_C(84000000000) ||
       machine.live_realtime_audio || machine.offscreen_realtime_audio || machine.realtime_cpu_pacing))return 2;
    if(headless_guest_pacing && (machine.live_enabled || !machine.no_live_audio ||
       !machine.performance_audit || !sound_rom || !instruction_limit_explicit ||
       !machine.instruction_limit || machine.instruction_limit>UINT64_C(50000000000) ||
       machine.live_realtime_audio || machine.offscreen_realtime_audio))return 2;
    if (!headless_guest_pacing && !war_cpu_pace_options_valid(machine.realtime_cpu_pacing,machine.live_enabled,
        machine.offscreen_realtime_audio,machine.live_realtime_audio,sound_rom!=NULL,
        instruction_limit_explicit ? machine.instruction_limit : 0)) {
        fputs("CPU pacing requires explicit independent DSP mode, a sound ROM and a positive limit <=50 billion.\n",stderr);return 2;
    }
    if (machine.offscreen_realtime_audio && (machine.live_enabled || !sound_rom || !machine.live_realtime_audio ||
        machine.instruction_limit>UINT64_C(50000000000))) {
        fputs("Offscreen DSP diagnostic requires a sound ROM, a bounded limit <=50 billion, and no live window.\n",stderr);return 2;
    }
    if (machine.live_realtime_audio && !machine.live_enabled && !machine.offscreen_realtime_audio) {
        fputs("Live sound clock requires a live window.\n",stderr);return 2;
    }
    if (machine.live_enabled && machine.replay_enabled) {
        fputs("Choose live input or synthetic replay, not both.\n", stderr); return 2;
    }
#endif
    if (machine.packet_window_enabled && !packet_audit_path) {
        fputs("Packet window requires an audit output path.\n", stderr); return 2;
    }
    if (machine.texture_fixture_dir && (!packet_audit_path || !machine.packet_window_enabled)) {
        fputs("Texture upload fixtures require a bounded packet window.\n",stderr);return 2;
    }
#if WAR_GUEST_FIBERS
    if(prefer_cpu_cores) {
        const bool ok=war_cpu_preference_open(&cpu_preference);
        printf("HOST CPU preference requested=1 applied=%u mask=%" PRIx64 " error=%lu\n",
            cpu_preference.applied,(uint64_t)cpu_preference.selected,(unsigned long)cpu_preference.error);
        if(!ok)fputs("WAR-PC performance-core preference unavailable; retaining OS scheduling.\n",stderr);
    }
#endif
    if (sound_rom) {
        if (!war_dcs_load(sound_rom)) {
            fputs("Expected the verified 32 KiB WAR sound ROM.\n", stderr);
            return 2;
        }
        vegas_attach_dcs(&machine.bus);
    }
    if (disk_image && !war_ide_attach(&machine.bus.ide, disk_image)) {
        fputs("Could not open the read-only, sector-aligned IDE disk image.\n", stderr);
        return 2;
    }
#if WAR_GUEST_FIBERS
    if (machine.nvram_path) {
        if (!war_nvram_load(machine.nvram_path,machine.bus.timekeeper)) {
            fputs("Invalid or inaccessible local NVRAM file.\n",stderr);
            vegas_release(&machine.bus);return 2;
        }
        printf("HOST NVRAM persistence=enabled battery-backed-bytes=%u volatile-registers=excluded\n",WAR_NVRAM_BYTES);
    }
#endif
    machine.bus.ram = calloc(VEGAS_RAM_SIZE, 1);
    if (!machine.bus.ram || !load_payload(argv[1])) {
        fputs("Failed to load the exact-size prepared PT_LOAD payload.\n", stderr);
        free(machine.bus.ram);
        vegas_release(&machine.bus);
        return 2;
    }
    machine.config = UINT32_C(0xb00264b0);
    machine.cpu.f_odd = &machine.cpu.fpr_words[1];
    machine.bus.fpga_expected_bits = WAR_FPGA_BITS;
    machine.bus.fpga_expected_hash = WAR_FPGA_HASH;
    machine.bus.fpga_stall_done = timeout;
    if (packet_audit_path) {
        machine.packet_audit = fopen(packet_audit_path, "w");
        if (!machine.packet_audit) { fputs("Could not open packet audit.\n", stderr); vegas_release(&machine.bus); return 2; }
        machine.bus.voodoo_packet_audit = audit_triangle_packet;
        if (machine.texture_fixture_dir) machine.bus.voodoo_packet_complete=capture_render_after_packets;
    }
    if (!WAR_IMAGE_IS_FIXTURE) {
        printf("FPGA profile=%s\n", timeout ? "injected-done-timeout" : "vegas-functional");
    }
    /* Firmware already loaded this ELF into SDRAM before handing off. */
    machine.bus.nile[0] = 0xdu;
    machine.bus.dip_switches = 0xffffu;
    memset(machine.bus.adc_inputs, 0x80, sizeof machine.bus.adc_inputs);
    machine.pc = WAR_IMAGE_ENTRY;
    refresh_fast_step_boundary();
    printf("MODE %s entry=%08x file=%x memory=%x bss=%x\n",
           WAR_IMAGE_IS_FIXTURE ? "synthetic" : "original-elf-handoff",
           WAR_IMAGE_ENTRY, WAR_IMAGE_FILE_SIZE, WAR_IMAGE_MEMORY_SIZE,
           WAR_IMAGE_MEMORY_SIZE - WAR_IMAGE_FILE_SIZE);
#if WAR_GUEST_FIBERS
    if (machine.performance_audit || machine.offscreen_realtime_audio || machine.realtime_cpu_pacing) {
        LARGE_INTEGER frequency,now;
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0 ||
            !QueryPerformanceCounter(&now) || now.QuadPart<0) {
            fputs("Headless timing unavailable.\n",stderr);vegas_release(&machine.bus);return 2;
        }
        machine.performance_frequency=(uint64_t)frequency.QuadPart;
        machine.performance_start_tick=(uint64_t)now.QuadPart;
        if (machine.realtime_cpu_pacing) {
            uint64_t due;
            if (!(headless_guest_pacing?
                war_precision_deadline(machine.performance_start_tick,machine.instructions,machine.performance_frequency,&due):
                war_cpu_pace_deadline(&machine.cpu_pace_clock,(uint64_t)now.QuadPart,
                machine.performance_frequency,machine.instructions,&due))) {
                fputs("CPU pacing experiment clock unavailable.\n",stderr);vegas_release(&machine.bus);return 2;
            }
        }
        printf("PERF begin tick=%" PRIu64 " frequency=%" PRIu64 " offscreen-realtime-dsp=%u\n",
            machine.performance_start_tick,machine.performance_frequency,machine.offscreen_realtime_audio);
    }
    if (machine.live_enabled) {
        if (!war_live_open(&machine.live_view, true) ||
            !win32_input_set_sensitivity(&machine.live_view.input,
                machine.menu_mouse_sensitivity ? machine.menu_mouse_sensitivity : 1) ||
            !win32_input_set_divisors(&machine.live_view.input,
                machine.menu_mouse_divisor ? machine.menu_mouse_divisor : 4,
                machine.mouse_divisor ? machine.mouse_divisor : 16) ||
            !win32_input_set_gameplay_sensitivity(&machine.live_view.input,
                machine.mouse_sensitivity ? machine.mouse_sensitivity : WAR_GAMEPLAY_MOUSE_SENSITIVITY_DEFAULT)) {
            fputs("Could not open the optional manual guest view.\n", stderr);
            war_live_close(&machine.live_view); free(machine.bus.ram); vegas_release(&machine.bus); return 2;
        }
        machine.live_view.input.gameplay_y_inverted=machine.inverted_mouse_y;
        if (machine.settings_path && !war_live_configure(&machine.live_view,machine.settings_path)) {
            fputs("Invalid or inaccessible local host settings.\n",stderr);
            war_live_close(&machine.live_view); free(machine.bus.ram); vegas_release(&machine.bus); return 2;
        }
        if (!war_live_input_options(&machine.live_view,
            machine.mouse_divisor?machine.mouse_divisor:machine.live_view.options.mouse_divisor,
            machine.menu_mouse_divisor?machine.menu_mouse_divisor:machine.live_view.options.menu_mouse_divisor,
            machine.inverted_mouse_y_override?machine.inverted_mouse_y:machine.live_view.options.look.invert_y)) return 2;
        if (machine.inverted_mouse_y_override)
            (void)war_look_set_invert_y(&machine.live_view.options.look,machine.inverted_mouse_y);
        printf("INPUT manual-Windows coin=1 start=2 camera=Ctrl gameplay-gain=%u/%u menu-gain=%u/%u inverted-y=%u\n",
            machine.live_view.input.gameplay_sensitivity,machine.live_view.input.gameplay_divisor,
            machine.live_view.input.mouse_sensitivity,machine.live_view.input.menu_divisor,machine.live_view.input.gameplay_y_inverted);
        printf("HOST sound-clock mode=%s dsp-hz=16000000 mouse=transient-rate\n",
            machine.live_realtime_audio?"independent-realtime":"guest-instruction-clock");
    }
    if(machine.hidden_host_maintenance) {
        if(!war_live_open(&machine.live_view,false))return 2;
        if(machine.live_view.visible || machine.live_view.captured ||
           machine.live_view.clip_owned || IsWindowVisible(machine.live_view.window)) {
            war_live_close(&machine.live_view);return 2;
        }
    }
    /* war_live_open clears the view. Apply this fixed experiment afterwards,
       before any DSP drain. Headless use exercises the same discard path. */
    machine.live_view.audio.playback_disabled=machine.no_live_audio;
    if(machine.live_enabled && !machine.no_live_audio) {
        LARGE_INTEGER begin={0},end={0};
        const bool timed=QueryPerformanceCounter(&begin) && begin.QuadPart>=0;
        SetWindowTextA(machine.live_view.window,"WAR-PC v" WAR_PC_VERSION " - Preparing audio");
        const bool ready=war_audio_warmup(&machine.live_view.audio,15625u);
        const bool ended=timed && QueryPerformanceCounter(&end) && end.QuadPart>=begin.QuadPart;
        printf("HOST audio-warmup ready=%u failed=%u rate=15625 ticks=%llu frequency=%llu\n",
            ready,machine.live_view.audio.failed,
            (unsigned long long)(ended?end.QuadPart-begin.QuadPart:0),
            (unsigned long long)machine.live_view.display_frequency);
        SetWindowTextA(machine.live_view.window,"WAR-PC v" WAR_PC_VERSION);
    }
    if (machine.live_enabled || machine.no_live_audio)
        printf("HOST audio-routing playback=%s wav=%s original-DSP=enabled drain=enabled\n",
            machine.no_live_audio?"disabled-test":"enabled",
            machine.audio_path?"bounded-capture":"disabled");
    control_fiber = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (control_fiber)
        boot_fiber = CreateFiberEx(0, 0, FIBER_FLAG_FLOAT_SWITCH, start_boot_fiber, NULL);
    if (!boot_fiber) {
        fprintf(stderr, "Failed to create the Windows guest fiber (%lu)\n", GetLastError());
        if (control_fiber) ConvertFiberToThread();
        if (machine.live_enabled || machine.hidden_host_maintenance) war_live_close(&machine.live_view);
        free(machine.bus.ram);
        vegas_release(&machine.bus);
        return 2;
    }
    if(owner_self_enabled318 && !war_owner_self_begin(&owner_self318)) {
        fputs("Own-thread diagnostic initialization unavailable.\n",stderr);
        DeleteFiber(boot_fiber);ConvertFiberToThread();control_fiber=NULL;
        war_live_close(&machine.live_view);free(machine.bus.ram);vegas_release(&machine.bus);
        return 2;
    }
    SwitchToFiber(boot_fiber);
    if(owner_self_enabled318) {
        owner_self_ok318=war_owner_self_end(&owner_self318);
        printf("HOST owner-self completed=%u samples=%u failure=%u overflow=%u\n",
            owner_self_ok318,owner_self318.count,owner_self318.failure,owner_self318.overflow);
    }
    for (unsigned i = 0; i < XINU_MAX_PROCESSES; ++i) {
        if (guest_fibers[i].fiber && guest_fibers[i].fiber != boot_fiber)
            DeleteFiber(guest_fibers[i].fiber);
    }
    DeleteFiber(boot_fiber);
    ConvertFiberToThread();
    control_fiber = NULL;
    if(headless_guest_pacing) {
        printf("HOST headless-guest-pacing private-timer=%u legacy=%u failed=%u no-window=%u no-playback=%u timeouts=%" PRIu64 " last-wait=%08lx last-error=%lu\n",
            headless_pacing_wait.available,headless_legacy_pacing,headless_pacing_wait.failed,
            !machine.live_enabled,machine.live_view.audio.playback_disabled,headless_pacing_wait.timeouts,
            (unsigned long)headless_pacing_wait.last_wait,(unsigned long)headless_pacing_wait.last_error);
        if(!war_precision_close(&headless_pacing_wait))fputs("HOST headless pacing cleanup failed.\n",stderr);
    }
    if (machine.performance_audit || machine.offscreen_realtime_audio || machine.realtime_cpu_pacing) {
        LARGE_INTEGER now;
        audit_video_clock(&machine.bus,"end");
        if (QueryPerformanceCounter(&now) && now.QuadPart>=0)
            printf("PERF end tick=%" PRIu64 " instructions=%" PRIu64 " samples=%u\n",
                (uint64_t)now.QuadPart,machine.instructions,machine.performance_reports);
        if (machine.realtime_cpu_pacing)
            printf("HOST local-cpu-pacing intervals=%" PRIu64 " wait-ticks=%" PRIu64 " frequency=%" PRIu64 "\n",
                machine.cpu_pace_intervals,machine.cpu_pace_wait_ticks,machine.performance_frequency);
        printf("HOST offscreen-dsp cycles=%" PRIu64 " discontinuities=%" PRIu64
            " discarded-host-ticks=%" PRIu64 " no-window=%u no-playback=%u\n",
            machine.live_dsp_clock.cycles,machine.live_dsp_clock.discontinuities,
            machine.live_dsp_clock.discarded_ticks,!machine.live_enabled,!machine.live_enabled);
    }
    if(machine.live_enabled)
        printf("HOST live-maintenance cadence=65536 calls=%" PRIu64 "\n",machine.host_maintenance_calls);
    if(machine.hidden_display_maintenance)
        printf("HOST hidden-display frames=%llu paint-calls=%llu paint-ticks=%llu paint-max=%llu paint-valid=%u GPU-active=%u no-visible=1 no-audio=1\n",
            (unsigned long long)machine.live_view.display_frames,(unsigned long long)machine.live_view.paint_calls,
            (unsigned long long)machine.live_view.paint_ticks,(unsigned long long)machine.live_view.paint_max_ticks,
            machine.live_view.paint_timing_valid,machine.live_view.presenter_frame);
    if(machine.hidden_host_maintenance)
        printf("HOST hidden-maintenance legacy=%u calls=%" PRIu64 " visible=%u captured=%u device-opens=%" PRIu64 " playback-disabled=%u\n",
            machine.hidden_legacy_maintenance,machine.host_maintenance_calls,machine.live_view.visible,
            machine.live_view.captured,machine.live_view.audio.device_opens,machine.live_view.audio.playback_disabled);
    if (machine.live_enabled || machine.hidden_host_maintenance) {
        printf("HOST sound-clock mode=%s dsp-cycles=%" PRIu64 " discontinuities=%" PRIu64
            " discarded-host-ticks=%" PRIu64 " frequency=%" PRIu64 "\n",
            machine.live_realtime_audio?"independent-realtime":"guest-instruction-clock",
            machine.live_dsp_clock.cycles,machine.live_dsp_clock.discontinuities,
            machine.live_dsp_clock.discarded_ticks,machine.live_dsp_clock.frequency);
        printf("HOST input raw-packets=%" PRIu64 " absolute=%" PRIu64 " relative=%" PRIu64
               " read-failures=%" PRIu64 " legacy-packets=%" PRIu64 " fallback-samples=%" PRIu64 "\n",
               machine.live_view.input.raw_packets,machine.live_view.input.absolute_packets,
               machine.live_view.input.relative_packets,machine.live_view.input.raw_failures,
               machine.live_view.input.legacy_packets,machine.live_view.input.fallback_samples);
        printf("HOST pointer capture-failures=%" PRIu64 " captured=%u requested=%u\n",
            machine.live_view.capture_failures,machine.live_view.captured,machine.live_view.capture_requested);
        printf("HOST pointer repairs=%" PRIu64 " last-failure=%u absolute-recenter=%u\n",
            machine.live_view.capture_repairs,machine.live_view.capture_last_failure,
            machine.live_view.input.absolute_recenter);
        printf("HOST pointer edge-attempts=%" PRIu64 " raw-x=%d raw-y=%d raw-valid=%u split=%u window-ms=%u full-speed=%u\n",
            machine.live_view.edge_recenter_attempts,machine.live_view.input.absolute_x,
            machine.live_view.input.absolute_y,machine.live_view.input.absolute_valid,
            machine.live_view.input.split_axes,machine.live_view.input.split_window_ms,
            machine.live_view.input.split_full_speed);
        printf("HOST video presented-frames=%" PRIu64 " start-tick=%" PRIu64 " last-tick=%" PRIu64 " frequency=%" PRIu64 "\n",
               machine.live_view.display_frames,machine.live_view.display_first_tick,
               machine.live_view.display_last_tick,machine.live_view.display_frequency);
        printf("HOST audio submitted-frames=%" PRIu64 " dropped-frames=%" PRIu64 " rate-changes=%" PRIu64
               " underruns=%" PRIu64 " restarts=%" PRIu64 " priming=%u failed=%u\n",
            machine.live_view.audio.submitted_frames,machine.live_view.audio.dropped_frames,
            machine.live_view.audio.rate_changes,machine.live_view.audio.underruns,
            machine.live_view.audio.restarts,machine.live_view.audio.priming,machine.live_view.audio.failed);
        war_live_close(&machine.live_view);
    }
#else
    if (setjmp(machine.boundary) == 0) run_initial_guest();
#endif
#if WAR_GUEST_FIBERS
    if (machine.live_enabled || machine.no_live_audio)
        printf("HOST audio-routing disabled=%u device-opens=%" PRIu64 " submitted-frames=%" PRIu64
               " discarded-host-frames=%" PRIu64 " failed=%u\n",
            machine.no_live_audio,machine.live_view.audio.device_opens,
            machine.live_view.audio.submitted_frames,machine.live_view.audio.disabled_frames,
            machine.live_view.audio.failed);
#endif
    if(!commit_deferred_count())stop("deferred-count-epoch-invalid",machine.count_epoch);
    printf("SUMMARY instructions=%" PRIu64 " count=%08" PRIx32 " mmio-reads=%" PRIu64
           " mmio-writes=%" PRIu64 " led=%02x pc=%08" PRIx32 " v0=%08" PRIx32 "\n",
           machine.instructions, machine.timer.count, machine.mmio_reads, machine.mmio_writes,
           (unsigned)machine.bus.system_led, machine.pc, (uint32_t)machine.cpu.r2);
    printf("FIFO743 board-cached=%" PRIu64 " board-full=%" PRIu64 " DSP-slices-original=1\n",
        machine.board_cached743,machine.board_full743);
    printf("FPGA bits=%" PRIu32 " fnv1a64=%016" PRIx64 " delay-calls=%" PRIu64 "\n",
           machine.bus.fpga_bits, machine.bus.fpga_hash, machine.delay_calls);
    printf("CACHE index-invalidations instruction=%u data=%u\n",
           machine.invalidated_i, machine.invalidated_d);
    if (machine.invalidated_dma) printf("CACHE DMA-hit-operations=%u\n", machine.invalidated_dma);
    if (!WAR_IMAGE_IS_FIXTURE) {
        printf("IOASIC unlocked=%u port2-writes=%" PRIu32 " port3-writes=%" PRIu32
               " irq-control=%04x dcs-reset-releases=%u\n",
               (unsigned)machine.bus.ioasic_unlocked, machine.bus.ioasic_port2_writes,
               machine.bus.ioasic_port3_writes, (unsigned)machine.bus.ioasic_interrupt_control,
               machine.bus.dcs_reset_releases);
    }
    if (!WAR_IMAGE_IS_FIXTURE) {
        printf("VEGAS uart=%04x watchdog=%02x tlb-writes=%u sp=%08" PRIx32 "\n",
               (unsigned)machine.bus.ioasic_uart_control, (unsigned)machine.bus.timekeeper[0x7ff7],
               machine.tlb_writes, U32(machine.cpu.r29));
    }
    machine.shutting_down = true;
    if (machine.bus.dcs_firmware) {
        advance_devices();
        printf("DCS2 firmware active mailbox=%04x irq-pins=%02x\n",
               (unsigned)dcs_control_r(), (unsigned)machine.bus.dcs_irq);
    }
    if (machine.bus.voodoo_fill_count) {
        printf("VOODOO2 accepted fastfills=%u last-pixels=%u\n",
               machine.bus.voodoo_fill_count, machine.bus.voodoo_fill_pixels);
    }
    if (machine.bus.voodoo_sgram_fills || machine.bus.voodoo_swaps) {
        printf("VOODOO2 sgram-fills=%u swaps=%u front=%u\n", machine.bus.voodoo_sgram_fills,
               machine.bus.voodoo_swaps, machine.bus.voodoo_front);
    }
    if (machine.bus.voodoo_console_writes)
        printf("VOODOO2 guest console packed writes=%u\n", machine.bus.voodoo_console_writes);
    if (machine.bus.voodoo_fifo_packets) {
        printf("VOODOO2 command-packets=%u fifo-read=%08x\n",
               machine.bus.voodoo_fifo_packets, machine.bus.voodoo_fifo_read);
    }
    const WarRasterStats raster=war_voodoo_raster_stats(machine.bus.voodoo_renderer);
    const WarGpuStats hardware=war_voodoo_gpu_stats(machine.bus.voodoo_renderer);
    printf("HOST GPU active=%u pending-pixels=%u pending-jobs=%u hardware-batches=%" PRIu64
        " hardware-pixels=%" PRIu64 " recovery-batches=%" PRIu64 " unsupported=%" PRIu64
        " texture-transfer-bytes=%" PRIu64 " framebuffer-transfer-bytes=%" PRIu64 "\n",
        hardware.active,hardware.pending_pixels,hardware.pending_jobs,hardware.hardware_batches,
        hardware.hardware_pixels,hardware.software_batches,hardware.unsupported,
        hardware.texture_transfer_bytes,hardware.frame_transfer_bytes);
    printf("HOST GPU resident-readbacks=%" PRIu64 " readback-bytes=%" PRIu64 " pending-batches=%u\n",
        hardware.framebuffer_readbacks,hardware.framebuffer_readback_bytes,hardware.pending_batches);
    printf("HOST GPU compact-spans=%" PRIu64 " tile-references=%" PRIu64 " command-transfer-bytes=%" PRIu64 "\n",
        hardware.submission_spans,hardware.submission_references,hardware.command_transfer_bytes);
    printf("HOST GPU device-syncs=%" PRIu64 " device-sync-failures=%" PRIu64 " device-sync-elisions=%" PRIu64 "\n",
        hardware.device_syncs,hardware.device_sync_failures,hardware.device_sync_elisions);
    printf("HOST GPU counter-readbacks=%" PRIu64 " counter-readback-bytes=%" PRIu64 "\n",
        hardware.counter_readbacks,hardware.counter_readback_bytes);
    const WarRenderStats commands=war_voodoo_render_stats(machine.bus.voodoo_renderer);
    printf("HOST renderer-commands draws=%" PRIu64 " syncs=%" PRIu64 " rejected=%" PRIu64
        " profile=%u clock-valid=%u frequency=%" PRIu64 " draw-ticks=%" PRIu64 " sync-ticks=%" PRIu64 "\n",
        commands.draw_commands,commands.sync_commands,commands.rejected_commands,
        commands.profiling,commands.clock_valid,commands.clock_frequency,commands.draw_ticks,commands.sync_ticks);
    for(unsigned reason=0;reason<WAR_BARRIER_COUNT;++reason)
        printf("HOST renderer-barrier reason=%u calls=%" PRIu64 " readbacks=%" PRIu64 " ticks=%" PRIu64 "\n",
            reason,commands.barrier_calls[reason],commands.barrier_readbacks[reason],commands.barrier_ticks[reason]);
    printf("HOST raster workers=%u pending=%u queued=%" PRIu64 " fallbacks=%" PRIu64
           " batches=%" PRIu64 " failed=%u\n",raster.workers,raster.pending,raster.queued,
           raster.fallbacks,raster.batches,raster.failed);
    const WarVoodooStats gpu = war_voodoo_stats(machine.bus.voodoo_renderer);
    if (gpu.draws || gpu.texture_uploads) {
        printf("VOODOO2 draws=%" PRIu64 " textured=%" PRIu64 " config=%" PRIu64
               " uploads=%" PRIu64 " pixels-out=%" PRIu32 "\n",
               gpu.draws, gpu.textured_draws, gpu.config_draws, gpu.texture_uploads,
               war_voodoo_counter(machine.bus.voodoo_renderer, 0x15c));
    }
    if (disk_image) {
        printf("IDE image sectors=%" PRIu32 " sectors-read=%" PRIu64
               " dma-reads=%" PRIu64 " last-lba=%" PRIu32 "\n",
               machine.bus.ide.sectors, machine.bus.ide.sectors_read,
               machine.bus.ide.dma_reads, machine.bus.ide.last_lba);
    }
    if (machine.batched_delay_steps)
        printf("ACCEL count-delay instructions=%" PRIu64 "\n", machine.batched_delay_steps);
    report_profile();
    const bool capture_ok = finish_sound_capture();
    bool nvram_ok=true;
#if WAR_GUEST_FIBERS
    if (machine.nvram_path) {
        nvram_ok=war_nvram_save(machine.nvram_path,machine.bus.timekeeper);
        if (!nvram_ok) fputs("Could not preserve local NVRAM.\n",stderr);
        printf("HOST NVRAM saved=%u battery-backed-bytes=%u\n",nvram_ok,WAR_NVRAM_BYTES);
    }
#endif

#if WAR_GUEST_FIBERS
    if(machine.phase_audit) { note_phase_context221();war_phase_dump(stdout,&machine.live_view.audio); }
#endif
    if (machine.packet_audit && fclose(machine.packet_audit) != 0) return 2;
    vegas_release(&machine.bus);
    free(machine.frame_aux);
#if WAR_GUEST_FIBERS
    free(machine.swap_progress.pixels);
#endif
    free(machine.bus.ram);
#if WAR_GUEST_FIBERS
    if(!war_cpu_preference_close(&cpu_preference))return 2;
    if(!owner_self_ok318)return 2;
#endif
    if (!capture_ok || !nvram_ok) return 2;
#if WAR_IMAGE_IS_FIXTURE
    return machine.stopped || machine.cpu.r2 != 43 || machine.instructions != 11 ||
           machine.cpu.r5 != S32(0x8000000cu) || machine.cpu.r31 != 0;
#else
    return machine.stopped ? 3 : 1;
#endif
}
