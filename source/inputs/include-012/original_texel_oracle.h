#define BIT(d,s,n) (((uint32_t)(d)>>(s))&((UINT32_C(1)<<(n))-1u))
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
