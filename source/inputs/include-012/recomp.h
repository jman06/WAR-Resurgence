#ifndef WAR_RECOMP_ABI_H
#define WAR_RECOMP_ABI_H

#include <math.h>
#include <stdint.h>
#include <stdbool.h>
enum { WAR_GUTS_FILTERED_INPUT_OFFSET = 0x13b534u };

typedef uint64_t gpr;
typedef union {
    uint64_t u64;
    double d;
    struct { float fl, fh; };
    struct { uint32_t u32l, u32h; };
} RecompFpr;

typedef struct {
    gpr r0, r1, r2, r3, r4, r5, r6, r7;
    gpr r8, r9, r10, r11, r12, r13, r14, r15;
    gpr r16, r17, r18, r19, r20, r21, r22, r23;
    gpr r24, r25, r26, r27, r28, r29, r30, r31;
    union {
        struct {
            RecompFpr f0, f1, f2, f3, f4, f5, f6, f7;
            RecompFpr f8, f9, f10, f11, f12, f13, f14, f15;
            RecompFpr f16, f17, f18, f19, f20, f21, f22, f23;
            RecompFpr f24, f25, f26, f27, f28, f29, f30, f31;
        };
        uint32_t fpr_words[64];
    };
    uint32_t *f_odd;
    gpr hi, lo;
    uint32_t fcc[8];
} recomp_context;

/* MIPS IV FCC0 is FCSR bit 23; FCC1..7 occupy bits 25..31. */
static inline uint32_t war_fcsr_with_cc(const recomp_context *ctx, uint32_t value)
{
    value &= ~UINT32_C(0xfe800000);
    for (unsigned cc = 0; cc < 8; ++cc) {
        const unsigned shift = cc ? 24u + cc : 23u;
        value |= (ctx->fcc[cc] != 0 ? UINT32_C(1) : UINT32_C(0)) << shift;
    }
    return value;
}

static inline void war_fcsr_set_cc(recomp_context *ctx, uint32_t value)
{
    for (unsigned cc = 0; cc < 8; ++cc)
        ctx->fcc[cc] = (value >> (cc ? 24u + cc : 23u)) & 1u;
}

typedef void RecompFunction(uint8_t *rdram, recomp_context *ctx);

#define RECOMP_FUNC
#define RECOMP_SYNC() war_sync()
#define S32(value) ((gpr)(int64_t)(int32_t)(uint32_t)(value))
#define U32(value) ((uint32_t)(value))
#define U64(value) ((uint64_t)(value))
#define S64(value) ((int64_t)(value))
#define SIGNED(value) S64(value)
#define ADD32(a, b) S32(U32(a) + U32(b))
#define SUB32(a, b) S32(U32(a) - U32(b))
#define LD(base, offset) war_load((gpr)(base) + (gpr)(offset), 8)
#define MEM_W(base, offset) S32(war_load((gpr)(base) + (gpr)(offset), 4))
#define MEM_B(base, offset) S32((int8_t)war_load((gpr)(base) + (gpr)(offset), 1))
#define MEM_BU(base, offset) ((uint8_t)war_load((gpr)(base) + (gpr)(offset), 1))
#define MEM_H(base, offset) S32((int16_t)war_load((gpr)(base) + (gpr)(offset), 2))
#define MEM_HU(base, offset) ((uint16_t)war_load((gpr)(base) + (gpr)(offset), 2))
#define SH(value, offset, base) war_store((gpr)(base) + (gpr)(offset), (uint16_t)(value), 2)
#define SW(value, offset, base) war_store((gpr)(base) + (gpr)(offset), (uint32_t)(value), 4)
#define SD(value, offset, base) war_store((gpr)(base) + (gpr)(offset), (value), 8)
#define SB(value, offset, base) war_store((gpr)(base) + (gpr)(offset), (uint8_t)(value), 1)
#define LOOKUP_FUNC(target) war_lookup((target))

void war_enter(uint32_t pc);
void war_check_fr(unsigned register_index);
void recomp_syscall_handler(uint8_t *rdram, recomp_context *ctx, uint32_t pc);
void war_eret(void);
void switch_error(const char *function, uint32_t branch, uint32_t table);
void do_break(uint8_t *rdram, recomp_context *ctx, uint32_t pc);
#define CHECK_FR(ctx, reg) war_check_fr(reg)
#define NAN_CHECK(value) war_check_fp(value)
#define CVT_S_W(value) ((float)(int32_t)(value))
#define CVT_D_S(value) ((double)(value))
#define CVT_D_W(value) ((double)(int32_t)(value))
#define CVT_S_D(value) ((float)(value))
#define DIV_S(left, right) ((left) / (right))
#define MUL_S(left, right) ((left) * (right))
#define TRUNC_W_S(value) war_trunc_w_s(value)
void war_check_fp(double value);
uint32_t war_trunc_w_s(float value);
void war_batch_count_delay(recomp_context *ctx);
void war_step(uint32_t pc, unsigned delay_slot);
void war_step_unobserved(uint32_t pc, unsigned delay_slot);
#if defined(WAR_INLINE_FAST_STEP_CLOCK) && WAR_INLINE_FAST_STEP_CLOCK
#include "fast_step_clock.h"
#endif
#if defined(WAR_INLINE_STEP_DISPATCH)
#include "step_observation_sites.h"
/* Generated PCs are literals. Resolve observation membership at compile time;
   runtime still advances every instruction and performs the same IRQ checks. */
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline void war_step_constant(uint32_t pc,unsigned delay_slot)
{
    if (war_step_has_observation(pc)) war_step(pc,delay_slot);
#if defined(WAR_INLINE_FAST_STEP_CLOCK) && WAR_INLINE_FAST_STEP_CLOCK
    else war_step_fast(pc,delay_slot);
#else
    else war_step_unobserved(pc,delay_slot);
#endif
}
#define war_step(pc, delay_slot) war_step_constant((pc), (delay_slot))
#endif
#if defined(WAR_INLINE_STEP_DISPATCH) && defined(WAR_INLINE_FAST_STEP_CLOCK) && WAR_INLINE_FAST_STEP_CLOCK
#include "fast_step_group.h"
#else
static inline bool war_step_try_group(uint32_t first,unsigned count)
{ (void)first;(void)count;return false; }
#endif
void war_cache_tag(unsigned operation, gpr address);
void war_sync(void);
void war_tlb(unsigned op);
uint64_t war_load(gpr address, unsigned width);
void war_store(gpr address, uint64_t value, unsigned width);
void war_store_word_lanes(gpr aligned, uint32_t value, unsigned mask);

static inline gpr do_lwl(uint8_t *rdram, gpr old, gpr base, gpr offset)
{
    (void)rdram;
    const gpr address = base + offset;
    const unsigned shift = (3u - (U32(address) & 3u)) * 8u;
    const uint32_t memory = U32(war_load(address & ~UINT64_C(3), 4));
    return S32((memory << shift) | (U32(old) & ~(UINT32_MAX << shift)));
}

static inline gpr do_lwr(uint8_t *rdram, gpr old, gpr base, gpr offset)
{
    (void)rdram;
    const gpr address = base + offset;
    const unsigned shift = (U32(address) & 3u) * 8u;
    const uint32_t memory = U32(war_load(address & ~UINT64_C(3), 4));
    return S32((memory >> shift) | (U32(old) & ~(UINT32_MAX >> shift)));
}

static inline void do_swl(uint8_t *rdram, gpr offset, gpr base, gpr value)
{
    (void)rdram;
    const gpr address = base + offset;
    const unsigned lanes = (U32(address) & 3u) + 1u;
    war_store_word_lanes(address & ~UINT64_C(3), U32(value) >> ((4u - lanes) * 8u),
                         (1u << lanes) - 1u);
}

static inline void do_swr(uint8_t *rdram, gpr offset, gpr base, gpr value)
{
    (void)rdram;
    const gpr address = base + offset;
    const unsigned first = U32(address) & 3u;
    war_store_word_lanes(address & ~UINT64_C(3), U32(value) << (first * 8u), 15u & (15u << first));
}

RecompFunction *war_lookup(gpr target);
int war_dma_tail_jump_origin(void);
void cop0_reg_write(recomp_context *ctx, int reg, gpr value);
void cop0_reg_write64(recomp_context *ctx, int reg, gpr value);
gpr cop0_reg_read(recomp_context *ctx, int reg);
void cop0_status_write(recomp_context *ctx, gpr value);
gpr cop0_status_read(recomp_context *ctx);
gpr get_cop1_cs(void);
void set_cop1_cs(gpr value);

#endif

