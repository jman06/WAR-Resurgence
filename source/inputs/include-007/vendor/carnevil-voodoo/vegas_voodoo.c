/* SPDX-License-Identifier: BSD-3-Clause
 *
 * Ported from MAME (https://github.com/mamedev/mame):
 * src/devices/video/voodoo.cpp, voodoo.h, voodoo_regs.h,
 * voodoo_render.cpp/.h and voodoo_pci.cpp, src/devices/video/poly.h and
 * src/emu/video/rgbutil.h/.cpp, which carry this licence:
 *
 *   license:BSD-3-Clause
 *   copyright-holders:Aaron Giles, Ted Green (voodoo_pci), Ville Linde (poly.h), Vas Crabb and Ryan Holtz (rgbutil)
 *
 *   Redistribution and use in source and binary forms, with or without
 *   modification, are permitted provided that the following conditions are
 *   met: (1) Redistributions of source code must retain the above copyright
 *   notice, this list of conditions and the following disclaimer. (2)
 *   Redistributions in binary form must reproduce the above copyright
 *   notice, this list of conditions and the following disclaimer in the
 *   documentation and/or other materials provided with the distribution.
 *   (3) Neither the name of the copyright holder nor the names of its
 *   contributors may be used to endorse or promote products derived from
 *   this software without specific prior written permission.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
 *   IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 *   TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 *   PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 *   HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 *   SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 *   TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 *   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 *   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 *   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 *   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * The port and the changes made to it are distributed under the same terms.
 */
/* CarnEvil SST-1 scan conversion and pixel pipeline, adapted for Vegas Voodoo 2. */
#include "vegas_voodoo.h"
#include "voodoo_integer_row.h"
#include "renderer_environment_guard.h"
#include "renderer_owned_environment235.h"

#include <math.h>
#include <fenv.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#include <intrin.h>
static int clz64(uint64_t v) { unsigned long i; return _BitScanReverse64(&i, v) ? 63 - (int)i : 64; }
#else
static int clz64(uint64_t v) { return v ? __builtin_clzll(v) : 64; }
#endif

#define TMU_MB  4
#define BIT(x, n, w) (((x) >> (n)) & ((1u << (w)) - 1))

static int32_t sext(uint32_t v, int bits) {
    const uint64_t modulus = UINT64_C(1) << bits;
    const uint32_t value = v & (uint32_t)(modulus - 1u);
    return (int32_t)((int64_t)value - ((value & (modulus >> 1)) ? (int64_t)modulus : 0));
}
static int64_t signed64(uint64_t value) {
    return value <= INT64_MAX ? (int64_t)value : -(int64_t)(~value) - 1;
}
/* Raw IEEE conversion follows bundled voodoo-reference.txt:173. Retain the
 * same low 64 bits as floating S/T/W registers, including finite coefficients
 * wider than host INT64_MAX. All shifting and sign application are unsigned;
 * nonfinite values and the reference's extreme-shift saturation domain remain
 * explicitly unsupported. No out-of-range float cast or signed negation. */
static bool checked_float_to_int64(uint32_t raw, int fixedbits, int64_t *output)
{
    if (!output || fixedbits<0 || fixedbits>32 || ((raw>>23)&255u)==255u) return false;
    const int exponent=(int)((raw>>23)&255u)-127-23+fixedbits;
    if (exponent>=64) return false;
    uint64_t magnitude=(raw&0x7fffffu)|0x800000u;
    if (exponent<0) magnitude=exponent>-64 ? magnitude>>-exponent : 0;
    else magnitude<<=exponent;
    if (raw&0x80000000u) magnitude=UINT64_C(0)-magnitude;
    *output=signed64(magnitude);
    return true;
}

/* Preserve the existing fixed-width subpixel accumulators with explicit
 * modulo-64 products/sum and arithmetic shift. Wide coefficients must never
 * introduce signed overflow into the modeled hardware path. */
static int64_t subpixel64(int64_t start, int32_t dx, int32_t dy,
                         int64_t gradient_x, int64_t gradient_y)
{
    const uint64_t sum=(uint64_t)(int64_t)dx*(uint64_t)gradient_x+
                       (uint64_t)(int64_t)dy*(uint64_t)gradient_y;
    const uint64_t shifted=(sum>>4)|((sum>>63) ? UINT64_C(0xf000000000000000) : 0);
    return signed64((uint64_t)start+shifted);
}

static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint32_t bswap32(uint32_t v) { return (v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24); }

/* ---------------------------------------------------------------------
 * Register numbers (word index into the 1 KB register space)
 * --------------------------------------------------------------------- */
enum {
    r_status = 0x000/4, r_vertexAx = 0x008/4, r_vertexAy, r_vertexBx, r_vertexBy, r_vertexCx, r_vertexCy,
    r_startR = 0x020/4, r_startG, r_startB, r_startZ, r_startA, r_startS, r_startT, r_startW,
    r_dRdX = 0x040/4, r_dGdX, r_dBdX, r_dZdX, r_dAdX, r_dSdX, r_dTdX, r_dWdX,
    r_dRdY = 0x060/4, r_dGdY, r_dBdY, r_dZdY, r_dAdY, r_dSdY, r_dTdY, r_dWdY,
    r_triangleCMD = 0x080/4,
    r_ftriangleCMD = 0x100/4, r_fbzColorPath, r_fogMode, r_alphaMode, r_fbzMode, r_lfbMode,
    r_clipLeftRight, r_clipLowYHighY, r_nopCMD, r_fastfillCMD, r_swapbufferCMD, r_fogColor,
    r_zaColor, r_chromaKey, r_chromaRange, r_userIntrCMD,
    r_stipple = 0x140/4, r_color0, r_color1, r_fbiPixelsIn, r_fbiChromaFail, r_fbiZfuncFail,
    r_fbiAfuncFail, r_fbiPixelsOut, r_fogTable,
    r_fbiInit4 = 0x200/4, r_vRetrace, r_backPorch, r_videoDimensions, r_fbiInit0, r_fbiInit1,
    r_fbiInit2, r_fbiInit3, r_hSync, r_vSync, r_clutData, r_dacData, r_maxRgbDelta,
    r_fbiSwapHistory = 0x258/4, r_fbiTrianglesOut = 0x25c/4,
    r_textureMode = 0x300/4, r_tLOD, r_tDetail, r_texBaseAddr, r_texBaseAddr_1, r_texBaseAddr_2,
    r_texBaseAddr_3_8, r_trexInit0, r_trexInit1, r_nccTable
};

/* first 64 registers as seen through the alternate (triangle-remap) mapping */
static const uint8_t s_alias_map[0x40] = {
    r_status, 0x004/4, r_vertexAx, r_vertexAy, r_vertexBx, r_vertexBy, r_vertexCx, r_vertexCy,
    r_startR, r_dRdX, r_dRdY, r_startG, r_dGdX, r_dGdY, r_startB, r_dBdX,
    r_dBdY, r_startZ, r_dZdX, r_dZdY, r_startA, r_dAdX, r_dAdY, r_startS,
    r_dSdX, r_dSdY, r_startT, r_dTdX, r_dTdY, r_startW, r_dWdX, r_dWdY,
    r_triangleCMD, 0x084/4, 0x088/4, 0x08c/4, 0x090/4, 0x094/4, 0x098/4, 0x09c/4,
    0x0a0/4, 0x0c0/4, 0x0e0/4, 0x0a4/4, 0x0c4/4, 0x0e4/4, 0x0a8/4, 0x0c8/4,
    0x0e8/4, 0x0ac/4, 0x0cc/4, 0x0ec/4, 0x0b0/4, 0x0d0/4, 0x0f0/4, 0x0b4/4,
    0x0d4/4, 0x0f4/4, 0x0b8/4, 0x0d8/4, 0x0f8/4, 0x0bc/4, 0x0dc/4, 0x0fc/4
};

/* register table: write mask, chips, FIFO flag, handlers */
enum { W_INV, W_UNIMP, W_PASS, W_FP4, W_FP12, W_ST, W_FST, W_W, W_FW, W_TRI, W_NOP, W_FASTFILL,
       W_SWAP, W_FOG, W_FBIINIT, W_VIDEO, W_CLUT, W_DAC, W_TEX, W_PAL };
enum { R_INV, R_PASS, R_STATUS, R_FBIINIT2, R_VRETRACE, R_STATS };
enum { C_FBI = 1, C_TREX = 6, C_ALL = 7 };

typedef struct { uint32_t mask; uint8_t chips, fifo, wk, rk; } regent_t;
static regent_t s_regs[256];

static void regdef(int byteoff, int bits, int chips, int fifo, int wk, int rk) {
    regent_t* e = &s_regs[byteoff / 4];
    e->mask = bits == 32 ? 0xffffffffu : (1u << bits) - 1;
    e->chips = (uint8_t)chips; e->fifo = (uint8_t)fifo; e->wk = (uint8_t)wk; e->rk = (uint8_t)rk;
}

static void init_regtable(void) {
    for (int i = 0; i < 256; i++) regdef(i * 4, 32, C_FBI, 1, W_INV, R_INV);
    regdef(0x000, 32, C_FBI, 1, W_UNIMP, R_STATUS);
    for (int o = 0x008; o <= 0x01c; o += 4) regdef(o, 16, C_ALL, 1, W_PASS, R_INV);
    for (int base = 0x020; base <= 0x060; base += 0x20) {          /* start, d?dX, d?dY */
        regdef(base + 0x00, 24, C_FBI, 1, W_PASS, R_INV);
        regdef(base + 0x04, 24, C_FBI, 1, W_PASS, R_INV);
        regdef(base + 0x08, 24, C_FBI, 1, W_PASS, R_INV);
        regdef(base + 0x0c, 32, C_FBI, 1, W_PASS, R_INV);
        regdef(base + 0x10, 24, C_FBI, 1, W_PASS, R_INV);
        regdef(base + 0x14, 32, C_TREX, 1, W_ST, R_INV);
        regdef(base + 0x18, 32, C_TREX, 1, W_ST, R_INV);
        regdef(base + 0x1c, 32, C_ALL, 1, W_W, R_INV);
        regdef(base + 0x80, 32, C_FBI, 1, W_FP12, R_INV);
        regdef(base + 0x84, 32, C_FBI, 1, W_FP12, R_INV);
        regdef(base + 0x88, 32, C_FBI, 1, W_FP12, R_INV);
        regdef(base + 0x8c, 32, C_FBI, 1, W_FP12, R_INV);
        regdef(base + 0x90, 32, C_FBI, 1, W_FP12, R_INV);
        regdef(base + 0x94, 32, C_TREX, 1, W_FST, R_INV);
        regdef(base + 0x98, 32, C_TREX, 1, W_FST, R_INV);
        regdef(base + 0x9c, 32, C_ALL, 1, W_FW, R_INV);
    }
    regdef(0x080, 32, C_ALL, 1, W_TRI, R_INV);
    for (int o = 0x088; o <= 0x09c; o += 4) regdef(o, 32, C_ALL, 1, W_FP4, R_INV);
    regdef(0x100, 32, C_ALL, 1, W_TRI, R_INV);
    /* Voodoo 2 retains RGB/Z/W clamp (28) and antialias (29).
       Bundled voodoo2-reference.txt register table at 0x104 uses 30 bits.
       The inherited SST-1 mask discarded clamp before the pixel pipeline. */
    regdef(0x104, 30, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x108, 8, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x10c, 32, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x110, 22, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x114, 17, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x118, 26, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x11c, 26, C_ALL, 1, W_PASS, R_PASS);
    regdef(0x120, 2, C_ALL, 1, W_NOP, R_INV);
    regdef(0x124, 0, C_FBI, 1, W_FASTFILL, R_INV);
    regdef(0x128, 9, C_FBI, 1, W_SWAP, R_INV);
    regdef(0x12c, 24, C_FBI, 1, W_PASS, R_INV);
    regdef(0x130, 32, C_FBI, 1, W_PASS, R_INV);
    regdef(0x134, 24, C_FBI, 1, W_PASS, R_INV);
    regdef(0x140, 32, C_FBI, 1, W_PASS, R_PASS);
    regdef(0x144, 32, C_FBI, 1, W_PASS, R_PASS);
    regdef(0x148, 32, C_FBI, 1, W_PASS, R_PASS);
    for (int o = 0x14c; o <= 0x15c; o += 4) regdef(o, 24, C_FBI, 0, W_INV, R_STATS);
    for (int o = 0x160; o <= 0x1dc; o += 4) regdef(o, 32, C_FBI, 1, W_FOG, R_INV);
    regdef(0x200, 28, C_FBI, 0, W_FBIINIT, R_PASS);
    regdef(0x204, 12, C_FBI, 0, W_INV, R_VRETRACE);
    regdef(0x208, 24, C_FBI, 0, W_VIDEO, R_PASS);
    regdef(0x20c, 26, C_FBI, 0, W_VIDEO, R_PASS);
    regdef(0x210, 31, C_FBI, 0, W_FBIINIT, R_PASS);
    regdef(0x214, 32, C_FBI, 0, W_FBIINIT, R_PASS);
    regdef(0x218, 32, C_FBI, 0, W_FBIINIT, R_FBIINIT2);
    regdef(0x21c, 32, C_FBI, 0, W_FBIINIT, R_PASS);
    regdef(0x220, 26, C_FBI, 0, W_VIDEO, R_INV);
    regdef(0x224, 28, C_FBI, 0, W_VIDEO, R_INV);
    regdef(0x228, 30, C_FBI, 0, W_CLUT, R_INV);
    regdef(0x22c, 12, C_FBI, 0, W_DAC, R_INV);
    regdef(0x230, 24, C_FBI, 0, W_UNIMP, R_INV);
    regdef(0x300, 32, C_TREX, 1, W_TEX, R_INV);
    regdef(0x304, 32, C_TREX, 1, W_TEX, R_INV);
    regdef(0x308, 17, C_TREX, 1, W_TEX, R_INV);
    for (int o = 0x30c; o <= 0x318; o += 4) regdef(o, 19, C_TREX, 1, W_TEX, R_INV);
    regdef(0x31c, 32, C_TREX, 1, W_PASS, R_INV);
    regdef(0x320, 32, C_TREX, 1, W_PASS, R_INV);
    for (int o = 0x324; o <= 0x380; o += 4) regdef(o, 32, C_TREX, 1, W_PAL, R_INV);
}

/* ---------------------------------------------------------------------
 * Colour helpers (rgbaint_t equivalent: four signed ints)
 * --------------------------------------------------------------------- */
typedef struct { int32_t a, r, g, b; } rgba_t;

static rgba_t rgba_u32(uint32_t c) { rgba_t v = { (int32_t)(c >> 24), (int32_t)((c >> 16) & 0xff), (int32_t)((c >> 8) & 0xff), (int32_t)(c & 0xff) }; return v; }
static uint32_t rgba_pack(rgba_t c) { return ((uint32_t)(c.a & 0xff) << 24) | ((uint32_t)(c.r & 0xff) << 16) | ((uint32_t)(c.g & 0xff) << 8) | (uint32_t)(c.b & 0xff); }
static rgba_t rgba_all(int32_t v) { rgba_t c = { v, v, v, v }; return c; }
static rgba_t rgba_alpha(rgba_t c) { return rgba_all(c.a); }
static int32_t clamp8(int32_t v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static rgba_t rgba_clamp8(rgba_t c) { c.a = clamp8(c.a); c.r = clamp8(c.r); c.g = clamp8(c.g); c.b = clamp8(c.b); return c; }
static rgba_t scale_add_clamp(rgba_t c, rgba_t s, rgba_t add) {
    c.a = clamp8(((c.a * s.a) >> 8) + add.a); c.r = clamp8(((c.r * s.r) >> 8) + add.r);
    c.g = clamp8(((c.g * s.g) >> 8) + add.g); c.b = clamp8(((c.b * s.b) >> 8) + add.b);
    return c;
}

static uint8_t expand_bits(uint32_t v, int bits) {
    switch (bits) {
        case 1: return v ? 0xff : 0;
        case 2: return (uint8_t)(v * 0x55);
        case 3: return (uint8_t)((v << 5) | (v << 2) | (v >> 1));
        case 4: return (uint8_t)(v * 0x11);
        case 5: return (uint8_t)((v << 3) | (v >> 2));
        case 6: return (uint8_t)((v << 2) | (v >> 4));
        default: return (uint8_t)v;
    }
}

/* abits == 0: alpha comes from 'alpha' */
static uint32_t argb_expand(uint32_t d, int ab, int as, int rb, int rs, int gb, int gs, int bb, int bs, uint32_t alpha) {
    uint32_t a = ab ? expand_bits(BIT(d, as, ab), ab) : alpha;
    return (a << 24) | ((uint32_t)expand_bits(BIT(d, rs, rb), rb) << 16) |
           ((uint32_t)expand_bits(BIT(d, gs, gb), gb) << 8) | expand_bits(BIT(d, bs, bb), bb);
}

/* shared texel lookup tables */
static uint32_t t_rgb332[256], t_alpha8[256], t_int8[256], t_ai44[256];
static uint32_t t_rgb565[65536], t_argb1555[65536], t_argb4444[65536];
static const uint32_t* t_texel[16];

/* dithering (hardware-verified equations from MAME) */
static const uint8_t s_dither4x4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
static const uint8_t s_dither2x2[16] = { 8, 10, 8, 10, 11, 9, 11, 9, 8, 10, 8, 10, 11, 9, 11, 9 };
static uint8_t s_dither4_lookup[256 * 4 * 4 * 2], s_dither2_lookup[256 * 4 * 4 * 2], s_nodither_lookup[256 * 4 * 2];

static void init_tables(void) {
    for (int v = 0; v < 256; v++) {
        t_rgb332[v] = argb_expand(v, 0, 0, 3, 5, 3, 2, 2, 0, 0xff);
        t_alpha8[v] = ((uint32_t)v << 24) | ((uint32_t)v << 16) | ((uint32_t)v << 8) | v;
        t_int8[v] = 0xff000000u | ((uint32_t)v << 16) | ((uint32_t)v << 8) | v;
        t_ai44[v] = argb_expand(v, 4, 4, 4, 0, 4, 0, 4, 0, 0);
    }
    for (int v = 0; v < 65536; v++) {
        t_rgb565[v] = argb_expand(v, 0, 0, 5, 11, 6, 5, 5, 0, 0xff);
        t_argb1555[v] = argb_expand(v, 1, 15, 5, 10, 5, 5, 5, 0, 0);
        t_argb4444[v] = argb_expand(v, 4, 12, 4, 8, 4, 4, 4, 0, 0);
    }
    t_texel[0] = t_rgb332; t_texel[2] = t_alpha8; t_texel[3] = t_int8; t_texel[4] = t_ai44;
    t_texel[8] = t_rgb332; t_texel[10] = t_rgb565; t_texel[11] = t_argb1555; t_texel[12] = t_argb4444;
    t_texel[13] = t_int8;

    for (int val = 0; val < 256 * 4 * 4 * 2; val++) {
        int color = val & 0xff, g = (val >> 8) & 1, x = (val >> 9) & 3, y = (val >> 11) & 3;
        int d4 = s_dither4x4[y * 4 + x], d2 = s_dither2x2[y * 4 + x];
        if (!g) {
            s_dither4_lookup[val] = (uint8_t)(((color << 1) - (color >> 4) + (color >> 7) + d4) >> 4);
            s_dither2_lookup[val] = (uint8_t)(((color << 1) - (color >> 4) + (color >> 7) + d2) >> 4);
        } else {
            s_dither4_lookup[val] = (uint8_t)(((color << 2) - (color >> 4) + (color >> 6) + d4) >> 4);
            s_dither2_lookup[val] = (uint8_t)(((color << 2) - (color >> 4) + (color >> 6) + d2) >> 4);
        }
    }
    for (int val = 0; val < 256 * 4 * 2; val++) {
        int color = val & 0xff, g = (val >> 8) & 1;
        s_nodither_lookup[val] = (uint8_t)(g ? color >> 2 : color >> 3);
    }
    init_regtable();
}

typedef struct { const uint8_t* lookup; const uint8_t* raw; const uint8_t* raw4x4; } dither_t;

static dither_t dither_make(int y, uint32_t fbzmode) {
    dither_t d;
    d.raw4x4 = &s_dither4x4[(y & 3) * 4];
    d.raw = NULL;
    if (!BIT(fbzmode, 8, 1)) d.lookup = s_nodither_lookup;
    else if (!BIT(fbzmode, 11, 1)) { d.lookup = &s_dither4_lookup[(y & 3) << 11]; d.raw = &s_dither4x4[(y & 3) * 4]; }
    else { d.lookup = &s_dither2_lookup[(y & 3) << 11]; d.raw = &s_dither2x2[(y & 3) * 4]; }
    return d;
}
static uint16_t dither_pixel(const dither_t* d, int x, int r, int g, int b) {
    const uint8_t* t = &d->lookup[(x & 3) << 9];
    return (uint16_t)((t[r] << 11) | (t[g + 256] << 5) | t[b]);
}

/* ---------------------------------------------------------------------
 * State
 * --------------------------------------------------------------------- */
typedef struct {
    uint32_t reg[256];
    int64_t starts, startt, startw, dsdx, dtdx, dwdx, dsdy, dtdy, dwdy;
} vregs_t;

typedef struct {
    vregs_t r;
    uint8_t* ram;
    uint32_t mask;
    int dirty;
    int pal_dirty[4];
    uint32_t palette[2][256];
    uint32_t ncc[2][256];
    /* decoded texture */
    const uint32_t* lookup;
    uint32_t wmask, hmask, detailscale, lodmask;
    int32_t lodmin, lodmax, lodbias, detailmax, detailbias;
    uint32_t lodoffset[9];
} tmu_t;

/* A colour combine unit, decoded once per triangle. fbzColorPath (from bit 8)
 * and textureMode (from bit 12) share the same 18-bit layout. */
typedef struct {
    uint8_t zero_rgb, zero_a, sub_rgb, sub_a, msel_rgb, msel_a, add_rgb, add_a;
    int32_t rev_rgb, rev_a, inv_rgb, inv_a;
    uint8_t kind;               /* General, identity, or an exact decoded modulation equation. */
} comb_t;
enum { COMB_GENERAL, COMB_LOCAL, COMB_OTHER, COMB_MODULATE_X4_A, COMB_MODULATE_LOCAL_A };

typedef struct {
    uint16_t* dest; uint16_t* depth;
    tmu_t* tex[2];
    uint32_t fbzcp, fbzmode, alphamode, fogmode, texmode[2];
    int32_t clipleft, clipright, cliptop, clipbottom;
    int32_t ax, ay;
    int32_t lodbase[2];
    int32_t startr, startg, startb, starta, startz;
    int64_t startw;
    int32_t drdx, dgdx, dbdx, dadx, dzdx; int64_t dwdx;
    int32_t drdy, dgdy, dbdy, dady, dzdy; int64_t dwdy;
    uint32_t color0, color1, chromakey, fogcolor, zacolor, stipple, alpharef;
    int send_config;
    comb_t cc, tc[2];          /* colour path and texture combine units */
} poly_t;

typedef struct WarRasterPool WarRasterPool;
typedef struct WarGpuPool WarGpuPool;

struct voodoo_state {
    vregs_t fbi;
    tmu_t tmu[2];
    uint8_t *fbram;
    uint32_t fbmask;
    uint32_t rgboffs[2], auxoffs;
    uint32_t rowpixels;
    int32_t yorigin;
    uint8_t fogblend[64], fogdelta[64];
    uint64_t draws, textured_draws, config_draws, texture_uploads;
    uint16_t tmu_config;
    WarTextureFault texture_fault;
    WarRasterPool *raster_pool;
    WarGpuPool *gpu_pool;
    WarGpuBackend gpu_backend;
    uint64_t raster_queued,raster_fallbacks,raster_batches;
    WarRenderStats render_stats;
};

static uint16_t* draw_buffer(voodoo_state_t* s, int idx) {
    if (s->rgboffs[idx] == ~0u) return NULL;
    return (uint16_t*)(s->fbram + s->rgboffs[idx]);
}
static uint16_t* aux_buffer(voodoo_state_t* s) { return s->auxoffs == ~0u ? NULL : (uint16_t*)(s->fbram + s->auxoffs); }
static uint16_t* draw_buffer_indirect(voodoo_state_t* s, int index) {
    switch (index) {
        case 0: return draw_buffer(s, 0);
        case 1: return draw_buffer(s, 1);
        default: return NULL;
    }
}
/* Clip a scanline [*sx,*ex) so that base[row*rowpixels + x] stays in frame-buffer RAM. */
static int clip_row(const voodoo_state_t* s, const uint16_t* base, int32_t scry,
                    int32_t* sx, int32_t* ex, int64_t* row_start) {
    const int64_t row = (int64_t)(base - (const uint16_t*)s->fbram) + (int64_t)scry * s->rowpixels;
    const int64_t lo = -row, hi = (int64_t)((s->fbmask + 1) / 2) - row;
    /* Check intersection before narrowing. When a cast is needed, overlap
       guarantees that the corresponding bound fits the original int32 span. */
    if ((int64_t)*ex <= lo || (int64_t)*sx >= hi) return 0;
    if ((int64_t)*sx < lo) *sx = (int32_t)lo;
    if ((int64_t)*ex > hi) *ex = (int32_t)hi;
    *row_start = row;
    return *sx < *ex;
}

/* ---------------------------------------------------------------------
 * Textures
 * --------------------------------------------------------------------- */
static void compute_ncc(uint32_t* out, const uint32_t* regs) {
    const uint8_t* ybase = (const uint8_t*)regs;    /* little-endian host */
    for (int index = 0; index < 256; index++) {
        int32_t y = ybase[BIT(index, 4, 4)];
        int32_t i = (int32_t)regs[4 + BIT(index, 2, 2)];
        int32_t q = (int32_t)regs[8 + BIT(index, 0, 2)];
        int32_t r = clampi(y + sext((uint32_t)i >> 18, 9) + sext((uint32_t)q >> 18, 9), 0, 255);
        int32_t g = clampi(y + sext((uint32_t)i >> 9, 9) + sext((uint32_t)q >> 9, 9), 0, 255);
        int32_t b = clampi(y + sext((uint32_t)i, 9) + sext((uint32_t)q, 9), 0, 255);
        out[index] = 0xff000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
}

static void ncc_w(tmu_t* t, uint32_t regnum, uint32_t data) {
    uint32_t regindex = regnum - r_nccTable;
    if (BIT(data, 31, 1) && regindex >= 4 && regindex < 12) {
        int index = (int)((BIT(data, 24, 7) << 1) | BIT(regindex, 0, 1));
        uint32_t rgb = 0xff000000u | data;
        uint32_t argb = argb_expand(data, 6, 18, 6, 12, 6, 6, 6, 0, 0);
        if (t->palette[0][index] != rgb) { t->palette[0][index] = rgb; t->pal_dirty[0] = 1; }
        if (t->palette[1][index] != argb) { t->palette[1][index] = argb; t->pal_dirty[1] = 1; }
        return;
    }
    if (t->r.reg[regnum] == data) return;
    t->r.reg[regnum] = data;
    t->pal_dirty[2 + regindex / 12] = 1;
}

static void tex_recompute(tmu_t* t) {
    uint32_t lod = t->r.reg[r_tLOD], mode = t->r.reg[r_textureMode];
    uint32_t fmt = BIT(mode, 8, 4);
    const uint32_t* lookup = t_texel[fmt];
    if (!lookup) {
        if ((fmt & 7) == 1) {
            int sel = (int)BIT(mode, 5, 1);
            if (t->pal_dirty[2 + sel]) { compute_ncc(t->ncc[sel], &t->r.reg[r_nccTable + 12 * sel]); t->pal_dirty[2 + sel] = 0; }
            lookup = t->ncc[sel];
        } else
            lookup = t->palette[fmt == 6 ? 1 : 0];
    }
    t->lookup = lookup;

    t->lodmin = (int32_t)(BIT(lod, 0, 6) << 6);
    t->lodmax = (int32_t)((BIT(lod, 6, 6) < 32 ? BIT(lod, 6, 6) : 32) << 6);
    t->lodbias = (int32_t)(int8_t)(BIT(lod, 12, 6) << 2) << 4;
    t->lodmask = 0x1ff;
    if (BIT(lod, 19, 1)) t->lodmask = BIT(lod, 18, 1) ? 0x0aa : 0x155;
    t->wmask = t->hmask = 0xff;
    if (BIT(lod, 20, 1)) t->hmask >>= BIT(lod, 21, 2);
    else t->wmask >>= BIT(lod, 21, 2);

    int bppscale = (int)(fmt >> 3);
    uint32_t lodstart[9], offset = 0;
    for (int l = 0; l <= 8; l++) {
        lodstart[l] = offset;
        if (BIT(t->lodmask, l, 1)) {
            uint32_t size = ((t->wmask >> l) + 1) * ((t->hmask >> l) + 1);
            if (l >= 3 && size < 4) size = 4;
            offset += size << bppscale;
        }
    }
    uint32_t lodbase[9];
    for (int l = 0; l <= 8; l++) lodbase[l] = t->r.reg[r_texBaseAddr];
    if (BIT(lod, 24, 1) && BIT(lod, 28, 4) == 0) {
        lodbase[1] = t->r.reg[r_texBaseAddr_1];
        lodbase[2] = t->r.reg[r_texBaseAddr_2];
        for (int l = 3; l <= 8; l++) lodbase[l] = t->r.reg[r_texBaseAddr_3_8];
    }
    for (int l = 0; l <= 8; l++)
        t->lodoffset[l] = (((lodbase[l] & 0xfffff) << 3) + lodstart[l]) & t->mask;

    uint32_t det = t->r.reg[r_tDetail];
    t->detailmax = (int32_t)BIT(det, 0, 8);
    t->detailbias = (int32_t)(int8_t)(BIT(det, 8, 6) << 2) << 6;
    t->detailscale = BIT(det, 14, 3);
}

static void prepare_texture(tmu_t* t) {
    uint32_t mode = t->r.reg[r_textureMode], fmt = BIT(mode, 8, 4);
    int ncc_dirty = !t_texel[fmt] && (fmt & 7) == 1 && t->pal_dirty[2 + BIT(mode, 5, 1)];
    if (t->dirty || ncc_dirty) { tex_recompute(t); t->dirty = 0; }
}

static uint32_t lookup_texel(const tmu_t* t, uint32_t fmt, uint32_t base, int32_t s, int32_t tt) {
    if (fmt < 8) return t->lookup[t->ram[(base + tt + s) & t->mask]];
    uint16_t v = *(const uint16_t*)&t->ram[(base + 2 * (tt + s)) & t->mask];
    if (fmt >= 10 && fmt <= 12) return t->lookup[v];
    return (t->lookup[v & 0xff] & 0xffffff) | ((uint32_t)(v & 0xff00) << 16);
}

static int32_t fast_log2(double value, int fracbits) {
    static const uint8_t tbl[128] = {
          0,   2,   5,   8,  11,  14,  16,  19,  22,  25,  27,  30,  33,  35,  38,  40,
         43,  46,  48,  51,  53,  56,  58,  61,  63,  65,  68,  70,  73,  75,  77,  80,
         82,  84,  87,  89,  91,  93,  96,  98, 100, 102, 104, 106, 109, 111, 113, 115,
        117, 119, 121, 123, 125, 127, 129, 132, 134, 136, 138, 140, 141, 143, 145, 147,
        149, 151, 153, 155, 157, 159, 161, 162, 164, 166, 168, 170, 172, 173, 175, 177,
        179, 181, 182, 184, 186, 188, 189, 191, 193, 194, 196, 198, 200, 201, 203, 205,
        206, 208, 209, 211, 213, 214, 216, 218, 219, 221, 222, 224, 225, 227, 229, 230,
        232, 233, 235, 236, 238, 239, 241, 242, 244, 245, 247, 248, 250, 251, 253, 254 };
    if (value < 0) return 0;
    uint64_t bits; memcpy(&bits, &value, 8);
    uint32_t ival = (uint32_t)(bits >> 45);
    int32_t exp = (int32_t)(ival >> 7) - 1023 - fracbits;
    return (int32_t)((uint32_t)exp << 8) | tbl[ival & 127];
}

static int32_t compute_lodbase(int64_t dsdx, int64_t dsdy, int64_t dtdx, int64_t dtdy) {
    double fdsdx = (double)dsdx, fdsdy = (double)dsdy, fdtdx = (double)dtdx, fdtdy = (double)dtdy;
    double texdx = fdsdx * fdsdx + fdtdx * fdtdx;
    double texdy = fdsdy * fdsdy + fdtdy * fdtdy;
    return fast_log2(texdx > texdy ? texdx : texdy, 64) / 2;
}

static rgba_t bilinear(uint32_t c00, uint32_t c01, uint32_t c10, uint32_t c11, uint32_t u, uint32_t v) {
    uint32_t ag00 = ((c00 >> 8) & 0x00ff00ff) * (256 - u), rb00 = (c00 & 0x00ff00ff) * (256 - u);
    uint32_t ag10 = ((c10 >> 8) & 0x00ff00ff) * (256 - u), rb10 = (c10 & 0x00ff00ff) * (256 - u);
    uint32_t ag01 = ((c01 >> 8) & 0x00ff00ff) * u, rb01 = (c01 & 0x00ff00ff) * u;
    uint32_t ag11 = ((c11 >> 8) & 0x00ff00ff) * u, rb11 = (c11 & 0x00ff00ff) * u;
    uint32_t ag0x = ((ag00 >> 1) & 0x7fff7fff) + ((ag01 >> 1) & 0x7fff7fff);
    uint32_t rb0x = ((rb00 >> 1) & 0x7fff7fff) + ((rb01 >> 1) & 0x7fff7fff);
    uint32_t ag1x = ((ag10 >> 1) & 0x7fff7fff) + ((ag11 >> 1) & 0x7fff7fff);
    uint32_t rb1x = ((rb10 >> 1) & 0x7fff7fff) + ((rb11 >> 1) & 0x7fff7fff);
    rgba_t c;
    c.a = (int32_t)((((ag0x >> 16) * (256 - v)) + ((ag1x >> 16) * v)) >> 15);
    c.r = (int32_t)((((rb0x >> 16) * (256 - v)) + ((rb1x >> 16) * v)) >> 15);
    c.g = (int32_t)((((ag0x & 0xffff) * (256 - v)) + ((ag1x & 0xffff) * v)) >> 15);
    c.b = (int32_t)((((rb0x & 0xffff) * (256 - v)) + ((rb1x & 0xffff) * v)) >> 15);
    return c;
}

#define BILINEAR_MASK 0xff      /* Voodoo 2: bundled voodoo2-reference.txt:763-764. */

/* The reference converts 32.32 iterators to signed 24.8 coordinates, then
 * performs LOD shifts, clamp and wrap masks (voodoo_render.cpp:909-1040).
 * Original selection emits finite values wider than signed 32 bits. Preserve
 * the low 32 fixed-point bits through an explicitly bounded INTEGER narrowing;
 * a direct out-of-range double-to-int32 cast has undefined C behavior.
 * Wider-than-int64/nonfinite results remain unsupported and stop explicitly. */
static bool texture_coord_to_int32(double value, int32_t *out) {
    if (!(value >= -0x1p63 && value < 0x1p63)) return false;
    const int64_t integral = (int64_t)value;
    *out = sext((uint32_t)integral,32);
    return true;
}

static bool texture_coordinates(uint32_t mode, double iters, double itert,
                                double iterw, int32_t *s, int32_t *t) {
    if (!isfinite(iters) || !isfinite(itert) || !isfinite(iterw)) return false;
    /* Documented clampNegW wins before reciprocal evaluation. */
    if (BIT(mode, 3, 1) && iterw < 0) { *s = *t = 0; return true; }
    double factor;
    if (BIT(mode, 0, 1)) {
        if (iterw == 0) return false;
        factor = 256.0 / iterw;
    } else factor = 1.0 / (1 << 24);
    int32_t ss, tt;
    if (!texture_coord_to_int32(iters * factor, &ss) ||
        !texture_coord_to_int32(itert * factor, &tt)) return false;
    *s = ss; *t = tt;
    return true;
}

/* Owned by one scanline/worker. Compute lazily at the first original
 * texture sample, preserving depth/stipple rejection and texture-fault order.
 * enabled requires affine mode or an immutable W gradient of exactly zero. */
typedef struct {
    bool enabled,factor_valid,log_valid;
    double factor;
    int32_t logarithm;
} TextureRowCache;
static bool texture_coordinates_cached(uint32_t mode,double iters,double itert,double iterw,
                                       TextureRowCache *cache,int32_t *s,int32_t *t)
{
    if(!cache || !cache->enabled)return texture_coordinates(mode,iters,itert,iterw,s,t);
    if(!isfinite(iters) || !isfinite(itert) || !isfinite(iterw))return false;
    if(BIT(mode,3,1) && iterw<0) { *s=*t=0;return true; }
    if(!cache->factor_valid) {
        if(BIT(mode,0,1)) {
            if(iterw==0)return false;
            cache->factor=256.0/iterw;
        } else cache->factor=1.0/(1<<24);
        cache->factor_valid=true;
    }
    int32_t ss,tt;
    if(!texture_coord_to_int32(iters*cache->factor,&ss) ||
       !texture_coord_to_int32(itert*cache->factor,&tt))return false;
    *s=ss;*t=tt;return true;
}
static bool fetch_texel_cached(const tmu_t* t, uint32_t mode, const dither_t* d, int32_t x,
                       double iters, double itert, double iterw, int32_t* plod,
                       rgba_t *out,TextureRowCache *cache) {
    int32_t s, tt, lod = *plod;
    if (!texture_coordinates_cached(mode, iters, itert, iterw, cache, &s, &tt)) return false;
    if (BIT(mode, 0, 1)) {
        if(t->lodmin<t->lodmax) {
            if(cache && cache->enabled) {
                if(!cache->log_valid) { cache->logarithm=fast_log2(iterw,32);cache->log_valid=true; }
                lod-=cache->logarithm;
            } else lod-=fast_log2(iterw,32);
        }
    }

    lod += t->lodbias;
    if (BIT(mode, 4, 1)) lod += d->raw4x4[x & 3] << 4;
    if (lod < t->lodmin) lod = t->lodmin;
    if (lod > t->lodmax) lod = t->lodmax;
    *plod = lod;

    int32_t ilod = lod >> 8;
    ilod += (int32_t)((~t->lodmask >> ilod) & 1);
    {
        int32_t maxlod = (t->lodmask & 0x100) ? 8 : 7;
        if (ilod > maxlod) ilod = maxlod;
    }
    uint32_t base = t->lodoffset[ilod];
    int32_t smax = (int32_t)(t->wmask >> ilod), tmax = (int32_t)(t->hmask >> ilod);
    uint32_t fmt = BIT(mode, 8, 4);

    if ((lod == t->lodmin && !BIT(mode, 2, 1)) || (lod != t->lodmin && !BIT(mode, 1, 1))) {
        s >>= ilod + 8;
        tt >>= ilod + 8;
        if (BIT(mode, 6, 1)) s = clampi(s, 0, smax);
        if (BIT(mode, 7, 1)) tt = clampi(tt, 0, tmax);
        s &= smax; tt &= tmax;
        tt *= smax + 1;
        *out = rgba_u32(lookup_texel(t, fmt, base, s, tt));
        return true;
    } else {
        s >>= ilod; tt >>= ilod;
        s = sext((uint32_t)s - 0x80u,32);
        tt = sext((uint32_t)tt - 0x80u,32);
        uint32_t sfrac = (uint32_t)s & BILINEAR_MASK, tfrac = (uint32_t)tt & BILINEAR_MASK;
        s >>= 8; tt >>= 8;
        int32_t s1 = s + 1, t1 = tt + 1;
        if (BIT(mode, 6, 1)) {
            if (s < 0) s = s1 = 0;
            else if (s >= smax) s = s1 = smax;
        }
        s &= smax; s1 &= smax;
        if (BIT(mode, 7, 1)) {
            if (tt < 0) tt = t1 = 0;
            else if (tt >= tmax) tt = t1 = tmax;
        }
        tt &= tmax; t1 &= tmax;
        tt *= smax + 1; t1 *= smax + 1;
        *out = bilinear(lookup_texel(t, fmt, base, s, tt), lookup_texel(t, fmt, base, s1, tt),
                       lookup_texel(t, fmt, base, s, t1), lookup_texel(t, fmt, base, s1, t1), sfrac, tfrac);
        return true;
    }
}


/* Original uncached entry retained for direct fixtures and explicit fallback. */
static inline bool fetch_texel(const tmu_t* t,uint32_t mode,const dither_t* d,int32_t x,
                              double iters,double itert,double iterw,int32_t *lod,rgba_t *out)
{ return fetch_texel_cached(t,mode,d,x,iters,itert,iterw,lod,out,NULL); }

static void comb_decode(comb_t* c, uint32_t v) {
    c->zero_rgb = (uint8_t)BIT(v, 0, 1); c->sub_rgb = (uint8_t)BIT(v, 1, 1); c->msel_rgb = (uint8_t)BIT(v, 2, 3);
    c->rev_rgb = BIT(v, 5, 1) ? 0 : 0xff; c->add_rgb = (uint8_t)BIT(v, 6, 2); c->inv_rgb = BIT(v, 8, 1) ? 0xff : 0;
    c->zero_a = (uint8_t)BIT(v, 9, 1); c->sub_a = (uint8_t)BIT(v, 10, 1); c->msel_a = (uint8_t)BIT(v, 11, 3);
    c->rev_a = BIT(v, 14, 1) ? 0 : 0xff; c->add_a = (uint8_t)BIT(v, 15, 2); c->inv_a = BIT(v, 17, 1) ? 0xff : 0;
    c->kind = COMB_GENERAL;
    /* Exact decoded 18-bit modes in the preserved original mission packets.
       High register bits do not participate in these combine equations. */
    if ((v & 0x3ffffu) == 0x06024u) { c->kind = COMB_MODULATE_X4_A; return; }
    if ((v & 0x3ffffu) == 0x0c224u) { c->kind = COMB_MODULATE_LOCAL_A; return; }
    if (c->inv_rgb || c->inv_a) return;
    /* other is zeroed and not subtracted from: result = clamp(add) */
    if (c->zero_rgb && c->zero_a && !c->sub_rgb && !c->sub_a && c->add_rgb == 1 && c->add_a)
        c->kind = COMB_LOCAL;
    /* factor is exactly 256 and nothing is added: result = other */
    else if (!c->zero_rgb && !c->zero_a && !c->sub_rgb && !c->sub_a && c->msel_rgb == 0 && c->msel_a == 0 &&
             c->rev_rgb && c->rev_a && (c->add_rgb == 0 || c->add_rgb == 3) && !c->add_a)
        c->kind = COMB_OTHER;
}

/* x4/x5: the unit-specific factor sources for mselect 4 and 5 */
static rgba_t comb_apply(const comb_t* c, rgba_t local, rgba_t other, rgba_t x4, rgba_t x5) {
    /* The decoded modes make the general equation exactly clamp(local)
       or clamp(other). Keep clamp semantics even for test boundary values;
       every texture fetch and preceding rejection still executes. */
    if (c->kind == COMB_LOCAL) return rgba_clamp8(local);
    if (c->kind == COMB_OTHER) return rgba_clamp8(other);
    if (c->kind == COMB_MODULATE_X4_A || c->kind == COMB_MODULATE_LOCAL_A) {
        rgba_t result;
        result.r = clamp8((other.r * (local.r + 1)) >> 8);
        result.g = clamp8((other.g * (local.g + 1)) >> 8);
        result.b = clamp8((other.b * (local.b + 1)) >> 8);
        result.a = c->kind == COMB_MODULATE_X4_A ?
            clamp8((other.a * (x4.a + 1)) >> 8) : clamp8(local.a);
        return result;
    }
    rgba_t b = other, f, add;
    if (c->zero_rgb) b.r = b.g = b.b = 0;
    if (c->zero_a) b.a = 0;
    if (c->sub_rgb) { b.r -= local.r; b.g -= local.g; b.b -= local.b; }
    if (c->sub_a) b.a -= local.a;
    switch (c->msel_rgb) {
        case 1: f = local; break;
        case 2: f = rgba_all(other.a); break;
        case 3: f = rgba_all(local.a); break;
        case 4: f = x4; break;
        case 5: f = x5; break;
        default: f = rgba_all(0); break;
    }
    switch (c->msel_a) {
        case 1: case 3: f.a = local.a; break;
        case 2: f.a = other.a; break;
        case 4: f.a = x4.a; break;
        case 5: f.a = x5.a; break;
        default: f.a = 0; break;
    }
    f.r = (f.r ^ c->rev_rgb) + 1; f.g = (f.g ^ c->rev_rgb) + 1; f.b = (f.b ^ c->rev_rgb) + 1;
    f.a = (f.a ^ c->rev_a) + 1;
    switch (c->add_rgb) {
        case 1: add = local; break;
        case 2: add = rgba_all(local.a); break;
        default: add = rgba_all(0); break;
    }
    add.a = c->add_a ? local.a : 0;
    b = scale_add_clamp(b, f, add);
    b.r ^= c->inv_rgb; b.g ^= c->inv_rgb; b.b ^= c->inv_rgb; b.a ^= c->inv_a;
    return b;
}

static rgba_t combine_texture(const tmu_t* t, const comb_t* c, rgba_t c_local, rgba_t c_other, int32_t lod) {
    if (c->kind == COMB_LOCAL) return c_local;
    int32_t detail = 0;
    if (c->msel_rgb == 4 || c->msel_a == 4) {
        if (t->detailbias > lod) {
            uint32_t tmp = (uint8_t)(((t->detailbias - lod) << t->detailscale) >> 8);
            detail = (int32_t)(tmp > (uint32_t)t->detailmax ? (uint32_t)t->detailmax : tmp);
        }
    }
    return comb_apply(c, c_local, c_other, rgba_all(detail), rgba_all(lod & 0xff));
}

/* ---------------------------------------------------------------------
 * Pixel pipeline
 * --------------------------------------------------------------------- */
static int32_t compute_wfloat(int64_t iterw) {
    int exp = clz64((uint64_t)iterw) - 16;
    if (exp < 0) return 0x0000;
    if (exp >= 16) return 0xffff;
    return ((exp << 12) | (int32_t)((iterw >> (35 - exp)) ^ 0x1fff)) + 1;
}

static int32_t clamped_z(int32_t iterz, uint32_t fbzcp) {
    if (BIT(fbzcp, 28, 1)) return clampi(iterz >> 12, 0, 0xffff);
    uint32_t r = (uint32_t)iterz >> 12;
    if (r == 0xfffff) return 0;
    if (r == 0x10000) return 0xffff;
    return (int32_t)(r & 0xffff);
}

static int32_t clamped_w(int64_t iterw, uint32_t fbzcp) {
    if (BIT(fbzcp, 28, 1)) return clampi((int32_t)(iterw >> 48), 0, 0xff);
    uint32_t r = (uint32_t)((uint64_t)iterw >> 48);
    if (r == 0xffff) return 0;
    if (r == 0x100) return 0xff;
    return (int32_t)(r & 0xff);
}

static int32_t clamp_iter(int32_t v, int clamp) {      /* v is 12.20 */
    v >>= 20;
    if (clamp) return clamp8(v);
    v &= 0xfff;
    if (v == 0xfff) return 0;
    if (v == 0x100) return 0xff;
    return v & 0xff;
}

static int depth_test(uint32_t fbzmode, int32_t dst, int32_t src) {
    switch (BIT(fbzmode, 5, 3)) {
        case 0: return 0;
        case 1: return src < dst;
        case 2: return src == dst;
        case 3: return src <= dst;
        case 4: return src > dst;
        case 5: return src != dst;
        case 6: return src >= dst;
        default: return 1;
    }
}

static int alpha_test(uint32_t alphamode, int32_t a, int32_t ref) {
    switch (BIT(alphamode, 1, 3)) {
        case 0: return 0;
        case 1: return a < ref;
        case 2: return a == ref;
        case 3: return a <= ref;
        case 4: return a > ref;
        case 5: return a != ref;
        case 6: return a >= ref;
        default: return 1;
    }
}

/* chromaRange is Voodoo 2 only; on Voodoo 1 only the exact match exists */
static int chroma_pass(rgba_t c, uint32_t key) { return ((rgba_pack(c) ^ key) & 0xffffff) != 0; }

static int stipple_test(uint32_t fbzmode, int32_t x, int32_t scry, uint32_t* stipple) {
    if (!BIT(fbzmode, 12, 1)) {
        *stipple = (*stipple >> 1) | (*stipple << 31);
        return (int32_t)*stipple < 0;
    }
    return BIT(*stipple, ((scry & 3) << 3) | (~x & 7), 1);
}

static int32_t compute_depthval(uint32_t fbzmode, uint32_t fbzcp, uint32_t zacolor, int32_t wfloat, int32_t iterz) {
    int32_t r;
    if (BIT(fbzmode, 3, 1)) {
        if (!BIT(fbzmode, 21, 1)) r = wfloat;
        else {
            /* Voodoo 2 depthFloatSelect uses iterated Z as pseudo-float
               depth. Bundled voodoo_render.cpp:1406 preserves an early
               return for finite encoded values, before depth bias. */
            const uint32_t z = (uint32_t)iterz;
            if (z & 0xf0000000u) r = 0;
            else if (!(z & 0x0ffff000u)) r = 0xffff;
            else {
                /* Guards establish 0 <= exponent <= 15 and a valid shift. */
                const int exponent = clz64((uint64_t)z) - 36;
                return (int32_t)(((uint32_t)exponent << 12) |
                    ((z >> (15 - exponent)) ^ 0x1fffu)) + 1;
            }
        }
    } else r = clamped_z(iterz, fbzcp);
    if (BIT(fbzmode, 16, 1)) r = clampi(r + (int16_t)zacolor, 0, 0xffff);
    return r;
}

static void apply_fog(const voodoo_state_t* s, rgba_t* color, uint32_t fogcolor, uint32_t depthbias, uint32_t fbzmode,
                      uint32_t fogmode, uint32_t fbzcp, int32_t wfloat, int32_t iterz, int64_t iterw, int32_t itera,
                      const dither_t *dither, int32_t x) {
    rgba_t fc = rgba_u32(fogcolor);
    if (BIT(fogmode, 5, 1)) {
        if (!BIT(fogmode, 2, 1)) { fc.r += color->r; fc.g += color->g; fc.b += color->b; fc = rgba_clamp8(fc); }
    } else {
        int32_t fogblend = 0;
        if (BIT(fogmode, 1, 1)) fc = rgba_all(0);
        if (!BIT(fogmode, 2, 1)) { fc.r -= color->r; fc.g -= color->g; fc.b -= color->b; fc.a -= color->a; }
        switch (BIT(fogmode, 3, 2)) {
            case 0: {
                int32_t fd = wfloat;
                if (BIT(fbzmode, 16, 1)) fd = clampi(fd + (int16_t)depthbias, 0, 0xffff);
                int32_t delta = s->fogdelta[fd >> 10];
                /* Voodoo 2 amplitude excludes the two flag bits. Zone bit 1
                   supplies the sign; fog dither is independent of RGB dither. */
                int32_t dv = (delta & 0xfc) * ((fd >> 2) & 0xff);
                if (BIT(fogmode,7,1) && (delta & 2)) dv = -dv;
                dv >>= 6;
                if (BIT(fogmode,6,1)) dv += dither->raw4x4[x & 3];
                dv >>= 4;
                fogblend = s->fogblend[fd >> 10] + dv;
                break;
            }
            case 1: fogblend = itera; break;
            case 2: fogblend = clamped_z(iterz, fbzcp) >> 8; break;
            case 3: fogblend = clamped_w(iterw, fbzcp); break;
        }
        fogblend++;
        fogblend = (int16_t)fogblend;
        /* Keep signed fogColor-inputColor differences until after the blend.
           Clamping negative differences first prevents full fog from reaching
           a darker endpoint. RGB intermediates are bounded by signed 16-bit
           fogblend times an eight-bit channel difference. */
        fc.r = (fc.r * fogblend) >> 8; fc.g = (fc.g * fogblend) >> 8;
        fc.b = (fc.b * fogblend) >> 8;
        if (!BIT(fogmode, 2, 1)) { fc.r += color->r; fc.g += color->g; fc.b += color->b; }
        fc = rgba_clamp8(fc);
    }
    fc.a = color->a;
    *color = fc;
}

static rgba_t blend_factor(int mode, int32_t sa, int32_t da, rgba_t other, rgba_t prefog, int is_src) {
    rgba_t f;
    int32_t ta;
    switch (mode) {
        case 1: f = rgba_all(sa + 1); break;
        case 2: f = other; f.a++; f.r++; f.g++; f.b++; break;
        case 3: f = rgba_all(da + 1); break;
        case 4: f = rgba_all(256); break;
        case 5: f = rgba_all(0x100 - sa); break;
        case 6: f.a = 0x100 - other.a; f.r = 0x100 - other.r; f.g = 0x100 - other.g; f.b = 0x100 - other.b; break;
        case 7: f = rgba_all(0x100 - da); break;
        case 15:
            if (is_src) { ta = 0x100 - da; if (sa < ta) ta = sa; f = rgba_all(ta + 1); }
            else { f = prefog; f.a++; f.r++; f.g++; f.b++; }
            break;
        default: f = rgba_all(0); break;
    }
    return f;
}

static void alpha_blend(rgba_t* color, uint32_t fbzmode, uint32_t alphamode, int32_t x, const dither_t* d,
                        uint16_t dpix, uint16_t dapix, rgba_t prefog) {
    rgba_t dst = rgba_u32(t_rgb565[dpix]);
    int32_t da = 0xff;
    if (BIT(fbzmode, 18, 1)) dst.a = da = dapix;
    if (BIT(fbzmode, 19, 1)) {
        int32_t dith = d->raw ? (15 - d->raw[x & 3]) >> 1 : 0;
        dst.r += dith; dst.g += dith >> 1; dst.b += dith;
    }
    int32_t sa = color->a;
    if ((alphamode & 0xff00) == 0x5100) {              /* src*a + dst*(1-a): the common case */
        int32_t fs = sa + 1, fd = 0x100 - sa;
        int32_t as = BIT(alphamode, 16, 4) == 4 ? 256 : 0, ad = BIT(alphamode, 20, 4) == 4 ? 256 : 0;
        color->a = clamp8((color->a * as + dst.a * ad) >> 8);
        color->r = clamp8((color->r * fs + dst.r * fd) >> 8);
        color->g = clamp8((color->g * fs + dst.g * fd) >> 8);
        color->b = clamp8((color->b * fs + dst.b * fd) >> 8);
        return;
    }
    rgba_t ss = blend_factor((int)BIT(alphamode, 8, 4), sa, da, dst, prefog, 1);
    ss.a = BIT(alphamode, 16, 4) == 4 ? 256 : 0;
    rgba_t ds = blend_factor((int)BIT(alphamode, 12, 4), sa, da, *color, prefog, 0);
    ds.a = BIT(alphamode, 20, 4) == 4 ? 256 : 0;
    color->a = clamp8((color->a * ss.a + dst.a * ds.a) >> 8);
    color->r = clamp8((color->r * ss.r + dst.r * ds.r) >> 8);
    color->g = clamp8((color->g * ss.g + dst.g * ds.g) >> 8);
    color->b = clamp8((color->b * ss.b + dst.b * ds.b) >> 8);
}

enum { ST_IN, ST_CHROMA, ST_ZFUNC, ST_AFUNC, ST_OUT };

static void write_pixel(uint32_t* st, uint32_t fbzmode, const dither_t* d, uint16_t* dest, uint16_t* depth,
                        int32_t x, rgba_t c, int32_t depthval) {
    if (BIT(fbzmode, 9, 1)) *dest = dither_pixel(d, x, c.r, c.g, c.b);
    if (BIT(fbzmode, 10, 1)) *depth = (uint16_t)(BIT(fbzmode, 18, 1) ? c.a : depthval);
    st[ST_OUT]++;
}

/* colour combine unit; returns 0 if the pixel is rejected */
static int combine_color(uint32_t* st, rgba_t* color, const poly_t* p, rgba_t texel, int32_t iterz, int64_t iterw) {
    uint32_t cp = p->fbzcp, fm = p->fbzmode;
    rgba_t c_other, c_local;
    switch (BIT(cp, 0, 2)) {
        case 0: c_other = *color; break;
        case 1: c_other = texel; break;
        case 2: c_other = rgba_u32(p->color1); break;
        default: c_other = rgba_all(0); break;
    }
    if (BIT(fm, 1, 1) && !chroma_pass(c_other, p->chromakey)) { st[ST_CHROMA]++; return 0; }
    switch (BIT(cp, 2, 2)) {
        case 0: c_other.a = color->a; break;
        case 1: c_other.a = texel.a; break;
        case 2: c_other.a = (int32_t)(p->color1 >> 24); break;
        default: c_other.a = 0; break;
    }
    if (BIT(fm, 13, 1) && !(c_other.a & 1)) { st[ST_AFUNC]++; return 0; }
    if (p->cc.kind == COMB_OTHER) { *color = c_other; return 1; }

    if (!BIT(cp, 7, 1)) c_local = BIT(cp, 4, 1) ? rgba_u32(p->color0) : *color;
    else c_local = (texel.a & 0x80) ? rgba_u32(p->color0) : *color;
    switch (BIT(cp, 5, 2)) {
        case 0: c_local.a = color->a; break;
        case 1: c_local.a = (int32_t)(p->color0 >> 24); break;
        case 2: c_local.a = (uint8_t)(clamped_z(iterz, cp) >> 8); break;
        case 3: c_local.a = (uint8_t)clamped_w(iterw, cp); break;
    }
    *color = comb_apply(&p->cc, c_local, c_other, rgba_alpha(texel), texel);
    return 1;
}

typedef struct { uint32_t count[5]; WarTextureFault fault; } RasterResult;

/* Per-row results belong to exactly one caller/worker. Pixel memory ownership
 * is established before parallel submission; the state is read-only here. */
static bool raster_scanline_counted(const voodoo_state_t* s, const poly_t* pp,
                                   int32_t y, int32_t startx, int32_t stopx,
                                   RasterResult *result) {
    const poly_t *p = pp;
    uint32_t fm = p->fbzmode, cp = p->fbzcp, am = p->alphamode, fog = p->fogmode;
    int32_t scry = BIT(fm, 17, 1) ? s->yorigin - y : y;
    uint32_t stipple = p->stipple;

    result->count[0] += (uint32_t)(stopx-startx);
    uint32_t st[5] = { 0, 0, 0, 0, 0 };
    if (BIT(fm, 0, 1)) {
        if (scry < p->cliptop || scry >= p->clipbottom) return true;
        if (startx >= p->clipright) return true;
        if (stopx > p->clipright) stopx = p->clipright;
        if (startx < p->clipleft) startx = p->clipleft;
    }
    int64_t color_row, depth_row;
    if (!clip_row(s, p->dest, scry, &startx, &stopx, &color_row)) return true;
    if (!p->depth || !clip_row(s, p->depth, scry, &startx, &stopx, &depth_row))
        return true; /* Vegas adapter currently submits only color + aux layouts. */
    if (stopx - startx > 4096) stopx = startx + 4096;
    /* Both complete spans now lie inside the managed allocation. A negative
       row origin may be compensated by positive X; never form that invalid
       intermediate row pointer. Screen X is retained for stipple/dithering. */
    uint16_t* dest = (uint16_t*)s->fbram + (color_row + startx);
    uint16_t* depth = (uint16_t*)s->fbram + (depth_row + startx);

    int32_t dx = startx - (p->ax >> 4), dy = y - (p->ay >> 4);
    /* Explicit fixed-width color accumulators, including negative gradients. */
    uint32_t iterr = (uint32_t)((int64_t)p->startr + (int64_t)dy * p->drdy + (int64_t)dx * p->drdx) << 8;
    uint32_t iterg = (uint32_t)((int64_t)p->startg + (int64_t)dy * p->dgdy + (int64_t)dx * p->dgdx) << 8;
    uint32_t iterb = (uint32_t)((int64_t)p->startb + (int64_t)dy * p->dbdy + (int64_t)dx * p->dbdx) << 8;
    uint32_t itera = (uint32_t)((int64_t)p->starta + (int64_t)dy * p->dady + (int64_t)dx * p->dadx) << 8;
    uint32_t iterz = (uint32_t)p->startz + (uint32_t)dy * (uint32_t)p->dzdy + (uint32_t)dx * (uint32_t)p->dzdx;
    uint64_t iterw = ((uint64_t)p->startw + (uint64_t)(int64_t)dy * (uint64_t)p->dwdy +
                     (uint64_t)(int64_t)dx * (uint64_t)p->dwdx) << 16;
    uint64_t iterw_d = (uint64_t)p->dwdx << 16;
    uint32_t dr = (uint32_t)p->drdx << 8, dg = (uint32_t)p->dgdx << 8;
    uint32_t db = (uint32_t)p->dbdx << 8, da = (uint32_t)p->dadx << 8;
    double iters[2] = {0}, itert[2] = {0}, iterw_tex[2] = {0};
    /* Immutable command registers: convert once per row, preserving the same
       nearest-double values and per-pixel addition order. */
    double step_s[2] = {0}, step_t[2] = {0}, step_w[2] = {0};
    TextureRowCache texture_cache[2]={{0}};
    for (unsigned unit = 0; unit < 2; ++unit) {
        if (!p->tex[unit]) continue;
        const vregs_t *r = &p->tex[unit]->r;
        step_s[unit]=(double)r->dsdx;
        step_t[unit]=(double)r->dtdx;
        step_w[unit]=(double)r->dwdx;
        texture_cache[unit].enabled=r->dwdx==0 || !BIT(p->texmode[unit],0,1);
        iters[unit] = war_voodoo_integer_row(r->starts,dx,dy,r->dsdx,r->dsdy);
        itert[unit] = war_voodoo_integer_row(r->startt,dx,dy,r->dtdx,r->dtdy);
        iterw_tex[unit] = war_voodoo_integer_row(r->startw,dx,dy,r->dwdx,r->dwdy);
    }
    int clamp = (int)BIT(cp, 28, 1);
    dither_t d = dither_make(scry, fm);

    for (int32_t x = startx; x < stopx; x++) {
        uint16_t* color_pixel = dest + (x - startx);
        uint16_t* depth_pixel = depth + (x - startx);
        do {
            if (BIT(fm, 2, 1) && !stipple_test(fm, x, scry, &stipple)) break;
            int32_t wfloat = compute_wfloat(signed64(iterw));
            int32_t depthval = compute_depthval(fm, cp, p->zacolor, wfloat, sext(iterz,32));
            if (BIT(fm, 4, 1) && !depth_test(fm, *depth_pixel, BIT(fm, 20, 1) ? (uint16_t)p->zacolor : depthval)) {
                st[ST_ZFUNC]++;
                break;
            }
            rgba_t texel = rgba_all(0);
            for (int unit = 1; unit >= 0; --unit) {
                if (!p->tex[unit]) continue;
                if (unit == 0 && p->send_config) {
                    texel = rgba_u32(s->tmu_config);
                    continue;
                }
                int32_t lod = p->lodbase[unit];
                rgba_t sample;
                if (!fetch_texel_cached(p->tex[unit], p->texmode[unit], &d, x,
                                 iters[unit], itert[unit], iterw_tex[unit], &lod, &sample,
                                 &texture_cache[unit])) {
                    result->fault = (WarTextureFault){true,(unsigned)unit,p->texmode[unit],
                        x,scry,iters[unit],itert[unit],iterw_tex[unit]};
                    for (int i = 1; i < 5; i++) result->count[i] += st[i];
                    return false;
                }
                texel = combine_texture(p->tex[unit], &p->tc[unit], sample, texel, lod);
            }
            rgba_t color = { clamp_iter(sext(itera,32), clamp), clamp_iter(sext(iterr,32), clamp),
                             clamp_iter(sext(iterg,32), clamp), clamp_iter(sext(iterb,32), clamp) };
            int32_t itera8 = color.a;
            if (!combine_color(st, &color, p, texel, sext(iterz,32), signed64(iterw))) break;
            if (BIT(am, 0, 1) && !alpha_test(am, color.a, (int32_t)p->alpharef)) { st[ST_AFUNC]++; break; }
            rgba_t prefog = color;
            if (BIT(fog, 0, 1)) apply_fog(s, &color, p->fogcolor, p->zacolor, fm, fog, cp, wfloat, sext(iterz,32), signed64(iterw), itera8, &d, x);
            if (BIT(am, 4, 1)) alpha_blend(&color, fm, am, x, &d, *color_pixel, *depth_pixel, prefog);
            write_pixel(st, fm, &d, color_pixel, depth_pixel, x, color, depthval);
        } while (0);
        iterr += dr; iterg += dg; iterb += db; itera += da;
        iterz += p->dzdx;
        iterw += iterw_d;
        for (unsigned unit = 0; unit < 2; ++unit) {
            if (!p->tex[unit]) continue;
            iters[unit] += step_s[unit];
            itert[unit] += step_t[unit];
            iterw_tex[unit] += step_w[unit];
        }
    }
    for (int i = 1; i < 5; i++) result->count[i] += st[i];
    return true;
}

static int32_t round_coord(float v) {
    if (v >= 2147483647.0f) return 0x7fffffff;
    float ip = floorf(v);
    if (ip < -2147483648.0f) return (int32_t)0x80000000;
    return (int32_t)ip + ((v - ip) > 0.5f ? 1 : 0);
}

static int texture_used(uint32_t cp) {
    return BIT(cp, 0, 2) == 1 || BIT(cp, 2, 2) == 1 || BIT(cp, 7, 1) ||
           BIT(cp, 10, 3) == 4 || BIT(cp, 10, 3) == 5 || BIT(cp, 19, 3) == 4;
}

static bool raster_polygon_owned(const voodoo_state_t *s,const poly_t *p,
                           const int16_t coordinates[6],unsigned worker,unsigned workers,
                           unsigned band_shift,RasterResult *result)
{
    /* scan conversion: vertices are 12.4 */
    float vx[3] = { coordinates[0]/16.0f,coordinates[2]/16.0f,coordinates[4]/16.0f };
    float vy[3] = { coordinates[1]/16.0f,coordinates[3]/16.0f,coordinates[5]/16.0f };
    int i1 = 0, i2 = 1, i3 = 2, tmp;
    if (vy[i2] < vy[i1]) { tmp = i1; i1 = i2; i2 = tmp; }
    if (vy[i3] < vy[i2]) { tmp = i2; i2 = i3; i3 = tmp; if (vy[i2] < vy[i1]) { tmp = i1; i1 = i2; i2 = tmp; } }
    float x1 = vx[i1], y1 = vy[i1], x2 = vx[i2], y2 = vy[i2], x3 = vx[i3], y3 = vy[i3];
    int32_t v1y = round_coord(y1), v3y = round_coord(y3);
    if (v1y < -4096) v1y = -4096;
    if (v3y > 4096) v3y = 4096;
    float d12 = (y2 == y1) ? 0.0f : (x2 - x1) / (y2 - y1);
    float d13 = (y3 == y1) ? 0.0f : (x3 - x1) / (y3 - y1);
    float d23 = (y3 == y2) ? 0.0f : (x3 - x2) / (y3 - y2);
    /* Worker counts are 1/2/4; modulo-2^32 row ownership matches the
       old predicate even for negative physical rows. Each row is independent. */
    const uint32_t row_mask=workers-1u;
    const uint32_t first_row=BIT(p->fbzmode,17,1)?(uint32_t)s->yorigin-worker:worker;
    if(band_shift!=0 && band_shift!=4)return false;
    if(!band_shift)v1y+=(int32_t)((first_row-(uint32_t)v1y)&row_mask);
    for (int32_t y = v1y; y < v3y; y+=(int32_t)(band_shift?1u:workers)) {
        const uint32_t physical=BIT(p->fbzmode,17,1)?(uint32_t)s->yorigin-(uint32_t)y:(uint32_t)y;
        if(band_shift && ((physical>>band_shift)&row_mask)!=worker)continue;
        float fy = (float)y + 0.5f;
        float sx = x1 + (fy - y1) * d13;
        float ex = (fy < y2) ? x1 + (fy - y1) * d12 : x2 + (fy - y2) * d23;
        int32_t is = round_coord(sx), ie = round_coord(ex);
        if (is > ie) { tmp = is; is = ie; ie = tmp; }
        if (is < -4096) is = -4096;
        if (ie > 4096) ie = 4096;
        if (is < ie && !raster_scanline_counted(s,p,y,is,ie,result)) return false;
    }
    return true;
}

static bool raster_polygon(const voodoo_state_t *s,const poly_t *p,
                           const int16_t coordinates[6],unsigned worker,unsigned workers,
                           RasterResult *result)
{ return raster_polygon_owned(s,p,coordinates,worker,workers,0,result); }

static void collect_raster_result(voodoo_state_t *s,const RasterResult *result)
{
    for (unsigned i=0;i<5;++i) s->fbi.reg[r_fbiPixelsIn+i]+=result->count[i];
    if (result->fault.active) s->texture_fault=result->fault;
}

static inline bool gpu_environment_begin(fenv_t *saved);
static bool gpu_pool_flush(voodoo_state_t *s);
#include "voodoo_parallel.h"
#include "voodoo_gpu_runtime.h"
#include "renderer_commands.h"

static bool triangle_impl(voodoo_state_t* s) {
    s->texture_fault = (WarTextureFault){0};
    vregs_t* f = &s->fbi;
    poly_t p;
    memset(&p, 0, sizeof(p));
    p.fbzcp = f->reg[r_fbzColorPath]; p.fbzmode = f->reg[r_fbzMode];
    p.alphamode = f->reg[r_alphaMode]; p.fogmode = f->reg[r_fogMode];
    p.dest = draw_buffer_indirect(s, (int)BIT(p.fbzmode, 14, 2));
    f->reg[r_fbiTrianglesOut]++;
    if (!p.dest) return true;
    p.depth = aux_buffer(s);
    p.clipleft = (int32_t)BIT(f->reg[r_clipLeftRight], 16, 10); p.clipright = (int32_t)BIT(f->reg[r_clipLeftRight], 0, 10);
    p.cliptop = (int32_t)BIT(f->reg[r_clipLowYHighY], 16, 10); p.clipbottom = (int32_t)BIT(f->reg[r_clipLowYHighY], 0, 10);

    p.ax = (int16_t)f->reg[r_vertexAx]; p.ay = (int16_t)f->reg[r_vertexAy];
    p.startr = sext(f->reg[r_startR], 24); p.startg = sext(f->reg[r_startG], 24);
    p.startb = sext(f->reg[r_startB], 24); p.starta = sext(f->reg[r_startA], 24);
    p.startz = (int32_t)f->reg[r_startZ]; p.startw = f->startw;
    p.drdx = sext(f->reg[r_dRdX], 24); p.dgdx = sext(f->reg[r_dGdX], 24); p.dbdx = sext(f->reg[r_dBdX], 24);
    p.dadx = sext(f->reg[r_dAdX], 24); p.dzdx = (int32_t)f->reg[r_dZdX]; p.dwdx = f->dwdx;
    p.drdy = sext(f->reg[r_dRdY], 24); p.dgdy = sext(f->reg[r_dGdY], 24); p.dbdy = sext(f->reg[r_dBdY], 24);
    p.dady = sext(f->reg[r_dAdY], 24); p.dzdy = (int32_t)f->reg[r_dZdY]; p.dwdy = f->dwdy;

    if (BIT(p.fbzcp, 26, 1)) {                        /* subpixel adjust, done in the registers */
        int32_t dx = 8 - (p.ax & 15), dy = 8 - (p.ay & 15);
        f->reg[r_startR] = (uint32_t)(p.startr += (dy * p.drdy + dx * p.drdx) >> 4);
        f->reg[r_startG] = (uint32_t)(p.startg += (dy * p.dgdy + dx * p.dgdx) >> 4);
        f->reg[r_startB] = (uint32_t)(p.startb += (dy * p.dbdy + dx * p.dbdx) >> 4);
        f->reg[r_startA] = (uint32_t)(p.starta += (dy * p.dady + dx * p.dadx) >> 4);
        f->reg[r_startZ] = (uint32_t)(p.startz += (dy * p.dzdy + dx * p.dzdx) >> 4);
        f->startw = p.startw = subpixel64(p.startw,dx,dy,p.dwdx,p.dwdy);
        for (unsigned unit = 0; unit < 2; ++unit) {
            vregs_t *r = &s->tmu[unit].r;
            r->startw = subpixel64(r->startw,dx,dy,r->dwdx,r->dwdy);
            r->starts = subpixel64(r->starts,dx,dy,r->dsdx,r->dsdy);
            r->startt = subpixel64(r->startt,dx,dy,r->dtdx,r->dtdy);
        }
    }

    if (!BIT(f->reg[r_fbiInit3], 6, 1) && texture_used(p.fbzcp)) {
        for (unsigned unit = 0; unit < 2; ++unit) {
            tmu_t *t = &s->tmu[unit];
            if (BIT(t->r.reg[r_tLOD], 0, 6) > 32) continue;
            p.tex[unit] = t;
            p.texmode[unit] = t->r.reg[r_textureMode];
            comb_decode(&p.tc[unit], p.texmode[unit] >> 12);
            prepare_texture(t);
            p.lodbase[unit] = compute_lodbase(t->r.dsdx,t->r.dsdy,t->r.dtdx,t->r.dtdy);
        }
    }
    p.send_config = p.tex[0] && BIT(s->tmu[0].r.reg[r_trexInit1], 18, 1);
    ++s->draws;
    if (p.send_config) ++s->config_draws;
    else if (p.tex[0] || p.tex[1]) ++s->textured_draws;
    p.color0 = f->reg[r_color0]; p.color1 = f->reg[r_color1];
    p.chromakey = f->reg[r_chromaKey]; p.fogcolor = f->reg[r_fogColor];
    p.zacolor = f->reg[r_zaColor]; p.stipple = f->reg[r_stipple];
    p.alpharef = BIT(f->reg[r_alphaMode], 24, 8);
    comb_decode(&p.cc, p.fbzcp >> 8);

    const int16_t coordinates[6]={(int16_t)f->reg[r_vertexAx],(int16_t)f->reg[r_vertexAy],
        (int16_t)f->reg[r_vertexBx],(int16_t)f->reg[r_vertexBy],
        (int16_t)f->reg[r_vertexCx],(int16_t)f->reg[r_vertexCy]};
    const WarRenderCommand command={WAR_RENDER_DRAW,WAR_BARRIER_EXPLICIT,&p,coordinates,6};
    return renderer_execute(s,&command);
}

/* The Voodoo math environment is independent of the guest CPU FCSR.
 * Preserve its complete host environment, including exception flags, on all
 * exits. Explicit nearest rounding retains the reference setup equations.
 * A host environment failure is rejected, never turned into successful work. */
static inline bool gpu_environment_begin(fenv_t *saved)
{
    return war_renderer_environment_begin(saved);
}

static bool triangle(voodoo_state_t *s)
{
    WarRendererEnvironment saved;
    if (!war_renderer_owned_begin(&saved)) return false;
    const bool accepted = triangle_impl(s);
    const bool restored = war_renderer_owned_end(&saved);
    return accepted && restored;
}

static int32_t float_to_int32(uint32_t data, int fixedbits) {
    int exponent = (int)((data >> 23) & 0xff) - 127 - 23 + fixedbits;
    int32_t r = (int32_t)((data & 0x7fffff) | 0x800000);
    if (exponent < 0) r = exponent > -32 ? r >> -exponent : 0;
    else r = exponent < 32 ? (int32_t)((uint32_t)r << exponent) : 0x7fffffff;
    return (data & 0x80000000u) ? -r : r;
}

/* Retain RGB/alpha's signed low 24 bits. The bundled raw IEEE conversion
 * shifts the mantissa before applying the sign; use unsigned arithmetic so
 * neither a wide float cast nor a signed shift/negation can overflow. Reject
 * its extreme-shift saturation domain rather than guessing hardware behavior.
 * Input has already been scaled by the single-precision setup equations. */
static bool setup_color_bits(float value, int64_t *output)
{
    uint32_t raw;
    memcpy(&raw, &value, sizeof raw);
    if (!isfinite(value)) return false;
    const int exponent = (int)((raw >> 23) & 255u) - 127 - 23;
    if (exponent >= 32) return false;
    uint32_t magnitude = (raw & 0x7fffffu) | 0x800000u;
    if (exponent < 0) magnitude = exponent > -32 ? magnitude >> -exponent : 0;
    else magnitude <<= exponent;
    if (raw & 0x80000000u) magnitude = 0u - magnitude;
    *output = magnitude & 0x00ffffffu;
    return true;
}

/* Voodoo 2 setup equations from bundled voodoo2-reference.txt:1373.
 * Validate conversions before changing registers; external packet floats must
 * never cause an out-of-range C cast or nonfinite raster coordinates. */
static bool setup_gradient(float a, float b, float c, float dx1, float dx2,
                           float dy1, float dy2, float reciprocal, float scale,
                           unsigned bits, int64_t output[3])
{
    const float factor = scale * reciprocal;
    const float values[3] = {a * scale,
        ((a - b) * dx1 - (a - c) * dx2) * factor,
        ((a - c) * dy1 - (a - b) * dy2) * factor};
    const long double low = bits == 32 ? INT32_MIN : INT64_MIN;
    const long double high = bits == 32 ? INT32_MAX : INT64_MAX;
    for (unsigned i = 0; i < 3; ++i) {
        if (bits == 24) {
            if (!setup_color_bits(values[i], &output[i])) return false;
            continue;
        }
        if (bits==64) {
            uint32_t raw; memcpy(&raw,&values[i],sizeof raw);
            if (!checked_float_to_int64(raw,0,&output[i])) return false;
            continue;
        }
        if (!isfinite(values[i]) || (long double)values[i] < low || (long double)values[i] > high)
            return false;
        output[i] = (int64_t)values[i];
    }
    return true;
}

/* Match the bounded raw-IEEE FP4 conversion used by floating vertex
 * registers, retaining the hardware's signed-12.4 low 16 bits. Avoid a host
 * signed-int32 cast: a valid 32-bit magnitude may exceed INT32_MAX. Unknown
 * wider-magnitude and nonfinite domains remain explicitly unsupported. */
static bool setup_coordinate_bits(float value, uint32_t *output)
{
    uint32_t raw;
    memcpy(&raw, &value, sizeof raw);
    if (!output || ((raw >> 23) & 255u) == 255u) return false;
    const int exponent = (int)((raw >> 23) & 255u) - 127 - 23 + 4;
    uint32_t magnitude = (raw & 0x7fffffu) | 0x800000u;
    if (exponent < 0) magnitude = exponent > -32 ? magnitude >> -exponent : 0;
    else {
        if (exponent >= 32) return false;
        const uint64_t shifted = (uint64_t)magnitude << exponent;
        if (shifted > UINT32_MAX) return false;
        magnitude = (uint32_t)shifted;
    }
    if (raw & 0x80000000u) magnitude = 0u - magnitude;
    *output = magnitude & 0xffffu;
    return true;
}

static bool setup_triangle_impl(voodoo_state_t *s, const WarSetupVertex v[3], uint32_t mode, unsigned vertex_count)
{
    if (!s || !v || (mode & ~0x000f00ffu) || vertex_count < 3) return false;
    float divisor = (v[0].x - v[1].x) * (v[0].y - v[2].y) -
                    (v[0].x - v[2].x) * (v[0].y - v[1].y);
    if (!isfinite(divisor)) return false;
    /* A degenerate primitive covers no pixels. */
    if (divisor == 0) return true;
    if (mode & (1u << 17)) {
        unsigned sign = (mode >> 18) & 1u;
        if (!(mode & (1u << 16)) && !(mode & (1u << 19))) sign ^= (vertex_count - 3u) & 1u;
        if ((unsigned)(divisor < 0) == sign) return true;
    }
    divisor = 1.0f / divisor;
    vregs_t f = s->fbi, t[2] = {s->tmu[0].r, s->tmu[1].r};
    for (unsigned i = 0; i < 3; ++i) {
        if (!setup_coordinate_bits(v[i].x, &f.reg[r_vertexAx + i * 2u]) ||
            !setup_coordinate_bits(v[i].y, &f.reg[r_vertexAy + i * 2u])) return false;
    }
    const float dx1 = v[0].y - v[2].y, dx2 = v[0].y - v[1].y;
    const float dy1 = v[0].x - v[1].x, dy2 = v[0].x - v[2].x;
    const float values[3][12] = {
        {v[0].r,v[0].g,v[0].b,v[0].a,v[0].z,v[0].wb,v[0].w0,v[0].s0,v[0].t0,v[0].w1,v[0].s1,v[0].t1},
        {v[1].r,v[1].g,v[1].b,v[1].a,v[1].z,v[1].wb,v[1].w0,v[1].s0,v[1].t0,v[1].w1,v[1].s1,v[1].t1},
        {v[2].r,v[2].g,v[2].b,v[2].a,v[2].z,v[2].wb,v[2].w0,v[2].s0,v[2].t0,v[2].w1,v[2].s1,v[2].t1}};
    const unsigned enable[12] = {1,1,1,2,4,8,16,32,32,64,128,128};
    const unsigned reg[5] = {r_startR,r_startG,r_startB,r_startA,r_startZ};
    for (unsigned p = 0; p < 12; ++p) {
        if (!(mode & enable[p])) continue;
        int64_t gradient[3];
        if (!setup_gradient(values[0][p],values[1][p],values[2][p],dx1,dx2,dy1,dy2,
                            divisor, p < 5 ? 4096.0f : 4294967296.0f,
                            p < 4 ? 24 : p == 4 ? 32 : 64, gradient)) return false;
        if (p < 5) {
            f.reg[reg[p]] = (uint32_t)gradient[0];
            f.reg[reg[p] + 8] = (uint32_t)gradient[1];
            f.reg[reg[p] + 16] = (uint32_t)gradient[2];
        } else if (p == 5) {
            f.startw = t[0].startw = t[1].startw = gradient[0];
            f.dwdx = t[0].dwdx = t[1].dwdx = gradient[1];
            f.dwdy = t[0].dwdy = t[1].dwdy = gradient[2];
        } else if (p == 6) {
            t[0].startw = t[1].startw = gradient[0];
            t[0].dwdx = t[1].dwdx = gradient[1]; t[0].dwdy = t[1].dwdy = gradient[2];
        } else if (p == 7 || p == 8) {
            for (unsigned unit = 0; unit < 2; ++unit) {
                if (p == 7) { t[unit].starts = gradient[0]; t[unit].dsdx = gradient[1]; t[unit].dsdy = gradient[2]; }
                else { t[unit].startt = gradient[0]; t[unit].dtdx = gradient[1]; t[unit].dtdy = gradient[2]; }
            }
        } else if (p == 9) {
            t[1].startw = gradient[0]; t[1].dwdx = gradient[1]; t[1].dwdy = gradient[2];
        } else if (p == 10) {
            t[1].starts = gradient[0]; t[1].dsdx = gradient[1]; t[1].dsdy = gradient[2];
        } else {
            t[1].startt = gradient[0]; t[1].dtdx = gradient[1]; t[1].dtdy = gradient[2];
        }
    }
    s->fbi = f; s->tmu[0].r = t[0]; s->tmu[1].r = t[1];
    return triangle_impl(s);
}

WarTextureFault war_voodoo_texture_fault(const voodoo_state_t *s)
{
    return s ? s->texture_fault : (WarTextureFault){0};
}

bool war_voodoo_setup_triangle(voodoo_state_t *s, const WarSetupVertex v[3],
                               uint32_t mode, unsigned vertex_count)
{
    if (!s || !v) return false;
    WarRendererEnvironment saved;
    if (!war_renderer_owned_begin(&saved)) return false;
    const bool accepted = setup_triangle_impl(s, v, mode, vertex_count);
    const bool restored = war_renderer_owned_end(&saved);
    return accepted && restored;
}

bool war_voodoo_setup_readback(const voodoo_state_t *s, unsigned offset, uint32_t *value)
{
    if (!s || !value || (offset & 3u) || offset < 0x08u || offset > 0x7cu) return false;
    *value = s->fbi.reg[offset / 4u] & (offset < 0x20u ? 0xffffu : UINT32_MAX);
    return true;
}

bool war_voodoo_copy_texture_fixture(const voodoo_state_t *s, unsigned unit,
    uint8_t *ram, unsigned bytes, uint32_t *registers, unsigned register_count,
    uint32_t *palette, unsigned palette_count)
{
    if (!war_voodoo_flush((voodoo_state_t*)s)) return false;
    if (!s || unit>=2 || !ram || !registers || !palette ||
        bytes!=WAR_TMU_FIXTURE_BYTES || register_count!=256 || palette_count!=512 ||
        !s->tmu[unit].ram || s->tmu[unit].mask!=WAR_TMU_FIXTURE_BYTES-1u) return false;
    memcpy(ram,s->tmu[unit].ram,bytes);
    memcpy(registers,s->tmu[unit].r.reg,256u*sizeof(*registers));
    memcpy(palette,s->tmu[unit].palette,512u*sizeof(*palette));
    return true;
}

bool war_voodoo_copy_render_fixture(const voodoo_state_t *s, uint32_t *out, unsigned words)
{
    if (!war_voodoo_flush((voodoo_state_t*)s)) return false;
    if (!s || !out || words!=WAR_RENDER_FIXTURE_WORDS || !s->fbram) return false;
    uint32_t value[WAR_RENDER_FIXTURE_WORDS]={0x46525057u,1,WAR_RENDER_FIXTURE_WORDS};
    value[3]=(s->fbmask+1u)/2u; value[4]=s->rowpixels;
    value[5]=s->rgboffs[0]/2u; value[6]=s->rgboffs[1]/2u; value[7]=s->auxoffs/2u;
    value[8]=(uint32_t)s->yorigin; value[9]=s->tmu_config;
    for (unsigned n=0;n<256;++n) value[10+n]=s->fbi.reg[n];
    const int64_t fbi[3]={s->fbi.startw,s->fbi.dwdx,s->fbi.dwdy};
    unsigned cursor=266;
    for (unsigned n=0;n<3;++n) {
        value[cursor++]=(uint32_t)(uint64_t)fbi[n]; value[cursor++]=(uint32_t)((uint64_t)fbi[n]>>32);
    }
    for (unsigned unit=0;unit<2;++unit) {
        const vregs_t *r=&s->tmu[unit].r;
        const int64_t fields[9]={r->starts,r->startt,r->startw,r->dsdx,r->dtdx,r->dwdx,r->dsdy,r->dtdy,r->dwdy};
        for (unsigned n=0;n<9;++n) {
            value[cursor++]=(uint32_t)(uint64_t)fields[n]; value[cursor++]=(uint32_t)((uint64_t)fields[n]>>32);
        }
    }
    for (unsigned n=0;n<32;++n) for (unsigned byte=0;byte<4;++byte) {
        const unsigned offset=n*4+byte;
        const uint8_t v=offset<64 ? s->fogblend[offset] : s->fogdelta[offset-64];
        value[308+n]|=(uint32_t)v<<(8*byte);
    }
    memcpy(out,value,sizeof value);
    return true;
}

static int64_t* st_target(vregs_t* r, uint32_t regnum) {
    switch (regnum & 0x1f) {
        case 0x0d: return &r->starts;  case 0x0e: return &r->startt;  case 0x0f: return &r->startw;
        case 0x15: return &r->dsdx;    case 0x16: return &r->dtdx;    case 0x17: return &r->dwdx;
        case 0x1d: return &r->dsdy;    case 0x1e: return &r->dtdy;    default:   return &r->dwdy;
    }
}


voodoo_state_t *war_voodoo_create(void)
{
    static bool tables_ready;
    if (!tables_ready) {
        init_tables();
        tables_ready = true;
    }
    voodoo_state_t *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    for (unsigned unit = 0; unit < 2; ++unit) {
        tmu_t *t = &s->tmu[unit];
        t->ram = calloc(TMU_MB * 1024u * 1024u, 1);
        if (!t->ram) {
            war_voodoo_release(s);
            return NULL;
        }
        t->mask = TMU_MB * 1024u * 1024u - 1;
        t->dirty = 1;
        t->pal_dirty[2] = t->pal_dirty[3] = 1;
    }
    /* Voodoo 2 config data on the texture color path: base straps, TMU1
       present and Voodoo 2 identification. This is separate from RAM probing. */
    s->tmu_config = 0x11u | 0xc0u | 0x800u;
    return s;
}

bool war_voodoo_release(voodoo_state_t *s)
{
    if (!s) return true;
    if(!war_voodoo_set_gpu(s,false))return false;
#if defined(_WIN32)
    if (s->raster_pool) {
        (void)war_voodoo_flush(s);
        if (!raster_pool_stop(s->raster_pool)) return false;
        free(s->raster_pool); s->raster_pool=NULL;
    }
#endif
    for (unsigned unit = 0; unit < 2; ++unit) free(s->tmu[unit].ram);
    free(s);
    return true;
}

bool war_voodoo_layout(voodoo_state_t *s, uint16_t *ram, unsigned words,
                       unsigned stride, unsigned plane, unsigned front, uint32_t init3)
{
    if (!s || !ram || !words || words>UINT32_MAX/2u || !stride ||
        plane>=words || plane>UINT32_MAX/4u || front>1) return false;
    if (s->fbram==(uint8_t*)ram && s->fbmask==words*2u-1u && s->rowpixels==stride &&
        s->rgboffs[0]==front*plane*2u && s->rgboffs[1]==(front^1u)*plane*2u &&
        s->fbi.reg[r_fbiInit3]==init3) return true;
    if (!war_voodoo_barrier(s,WAR_BARRIER_LAYOUT)) return false;
    s->fbram = (uint8_t *)ram;
    s->fbmask = words * 2u - 1;
    s->rowpixels = stride;
    s->rgboffs[0] = front * plane * 2u;
    s->rgboffs[1] = (front ^ 1u) * plane * 2u;
    s->auxoffs = 2u * plane < words ? 4u * plane : UINT32_MAX;
    s->yorigin = (int32_t)BIT(init3, 22, 10);
    s->fbi.reg[r_fbiInit3] = init3;
    return true;
}

bool war_voodoo_register(voodoo_state_t *s, unsigned offset, uint32_t data)
{
    if (!s || war_voodoo_raster_stats(s).failed) return false;
    unsigned reg = (offset >> 2) & 255u;
    if ((offset & 0x200000u) && reg < 0x40) reg = s_alias_map[reg];
    uint32_t chips = (offset >> 10) & 15u;
    if (!chips) chips = C_ALL;
    const regent_t *e = &s_regs[reg];
    chips &= e->chips;
    data &= e->mask;
    if(e->wk==W_NOP && !data) {
        const WarRenderCommand command={WAR_RENDER_SYNC,WAR_BARRIER_EXPLICIT,NULL,NULL,0};
        if(!renderer_execute(s,&command))return false;
    }
    else if ((e->wk==W_NOP || e->wk==W_FASTFILL || e->wk==W_SWAP) &&
        !(e->wk==W_NOP?war_voodoo_sync_counters(s):
          war_voodoo_barrier(s,e->wk==W_FASTFILL?WAR_BARRIER_FASTFILL:WAR_BARRIER_SWAP))) return false;
    switch (e->wk) {
    case W_FP4:
    case W_FP12:
        if (chips & C_FBI) s->fbi.reg[reg - 0x20] = (uint32_t)
            float_to_int32(data, e->wk == W_FP4 ? 4 : 12);
        return true;
    case W_PASS:
        if (chips & C_FBI) s->fbi.reg[reg] = data;
        for (unsigned unit = 0; unit < 2; ++unit)
            if (chips & (2u << unit)) s->tmu[unit].r.reg[reg] = data;
        return true;
    case W_ST: case W_W: case W_FST: case W_FW: {
        int64_t value;
        if (e->wk==W_ST) value=(int64_t)(int32_t)data*16384;
        else if (e->wk==W_W) value=(int64_t)(int32_t)data*4;
        else if (!checked_float_to_int64(data,32,&value)) return false;
        if (chips & C_FBI) *st_target(&s->fbi, reg) = value;
        for (unsigned unit = 0; unit < 2; ++unit)
            if (chips & (2u << unit)) *st_target(&s->tmu[unit].r, reg) = value;
        return true;
    }
    case W_TRI:
        return !(chips & C_FBI) || triangle(s);
    case W_NOP:
        if (data & 1) memset(&s->fbi.reg[r_fbiPixelsIn], 0, 5 * sizeof(uint32_t));
        if (data & 2) s->fbi.reg[r_fbiTrianglesOut] = 0;
        return true;
    case W_FOG: {
        if (reg < r_fogTable || reg > r_fogTable + 31u) return false;
        unsigned i = 2 * (reg - r_fogTable);
        s->fbi.reg[reg] = data;
        s->fogdelta[i] = (uint8_t)data;
        s->fogblend[i] = (uint8_t)(data >> 8);
        s->fogdelta[i + 1] = (uint8_t)(data >> 16);
        s->fogblend[i + 1] = (uint8_t)(data >> 24);
        return true;
    }
    case W_TEX:
    case W_PAL:
        for (unsigned unit = 0; unit < 2; ++unit) {
            if (!(chips & (2u << unit))) continue;
            tmu_t *t = &s->tmu[unit];
            if (e->wk == W_PAL) ncc_w(t, reg, data);
            else if (t->r.reg[reg] != data) {
                t->r.reg[reg] = data;
                t->dirty = 1;
            }
        }
        return true;
    default:
        return false;
    }
}

bool war_voodoo_upload(voodoo_state_t *s, unsigned offset, uint32_t data)
{
    if (!s || war_voodoo_raster_stats(s).failed) return false;
    offset >>= 2;
    const unsigned unit = BIT(offset, 19, 2);
    if (unit >= 2) return war_voodoo_flush(s);
    tmu_t *t = &s->tmu[unit];
    const uint32_t lod = t->r.reg[r_tLOD];
    if (BIT(lod, 27, 1)) {
        (void)war_voodoo_flush(s);return false; /* Preserve prior-work barrier and explicit rejection. */
    }
    const unsigned level = BIT(offset, 15, 4);
    if (level > 8) return war_voodoo_flush(s);
    if (BIT(lod, 25, 1)) data = bswap32(data);
    if (BIT(lod, 26, 1)) data = (data >> 16) | (data << 16);
    prepare_texture(t);
    const unsigned bytes = BIT(t->r.reg[r_textureMode], 8, 4) < 8 ? 1u : 2u;
    const unsigned shift = bytes == 1 && BIT(s->tmu[0].r.reg[r_textureMode], 31, 1) ? 2u : 1u;
    const unsigned col = (offset << shift) & 255u;
    const unsigned row = BIT(offset, 7, 8);
    const unsigned texel = row * ((t->wmask >> level) + 1u) + col;
    const unsigned address = (t->lodoffset[level] + ((texel * bytes) & ~3u)) & t->mask;
    /* A write of the same decoded four bytes cannot change any borrowed
       texture sample. Preserve every accepted command/counter; defer only
       the host queue drain. Changed bytes still drain before mutation.
       Workers run only during synchronous flush; lookup tables are already
       private snapshots and prepare_texture changes no borrowed RAM. */
    bool changed=false;
    for (unsigned i=0;i<4;++i)
        if (t->ram[(address+i)&t->mask]!=(uint8_t)(data>>(8u*i))) changed=true;
    if (changed && !gpu_history_upload(s,unit,address,data) &&
        !war_voodoo_barrier(s,WAR_BARRIER_TEXTURE)) return false;
    for (unsigned i = 0; i < 4; ++i) t->ram[(address + i) & t->mask] = (uint8_t)(data >> (8u * i));
    if(changed)gpu_texture_mark(s,unit,address);
    ++s->texture_uploads;
    return true;
}

uint16_t war_voodoo_rgb565(uint32_t rgb, uint32_t mode, unsigned x, unsigned y)
{
    const dither_t dither = dither_make((int32_t)y, mode);
    return dither_pixel(&dither, (int32_t)x, (rgb >> 16) & 255u, (rgb >> 8) & 255u, rgb & 255u);
}

uint32_t war_voodoo_counter(const voodoo_state_t *s, unsigned offset)
{
    if (!s || (offset&3u) || offset>=sizeof s->fbi.reg ||
        !war_voodoo_sync_counters((voodoo_state_t*)s)) return 0;
    return s ? s->fbi.reg[offset / 4u] : 0;
}

WarVoodooStats war_voodoo_stats(const voodoo_state_t *s)
{
    if (!s) return (WarVoodooStats){0};
    return (WarVoodooStats){s->draws, s->textured_draws, s->config_draws, s->texture_uploads};
}
