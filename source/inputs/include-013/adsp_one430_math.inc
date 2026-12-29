/* Exact core aliases installed by adsp_init; banking swaps core values,
 * never the fixed host alias addresses. Only guarded static bodies use these. */
static inline __attribute__((always_inline)) int32_t adsp330_read0(adsp2100 *c,unsigned r)
{
    switch(r) {
    case 0:return c->core.ax0.s;case 1:return c->core.ax1.s;
    case 2:return c->core.mx0.s;case 3:return c->core.mx1.s;
    case 4:return c->core.ay0.s;case 5:return c->core.ay1.s;
    case 6:return c->core.my0.s;case 7:return c->core.my1.s;
    case 8:return c->core.si.s;case 9:return c->core.se.s;
    case 10:return c->core.ar.s;case 11:return c->core.mr.mrx.mr0.s;
    case 12:return c->core.mr.mrx.mr1.s;case 13:return c->core.mr.mrx.mr2.s;
    case 14:return c->core.sr.srx.sr0.s;case 15:return c->core.sr.srx.sr1.s;
    default:return 0;
    }
}
static inline __attribute__((always_inline)) adsp_reg16 adsp330_alu_x(adsp2100 *c,unsigned r)
{
    switch(r) {
    case 0:return c->core.ax0;case 1:return c->core.ax1;case 2:return c->core.ar;
    case 3:return c->core.mr.mrx.mr0;case 4:return c->core.mr.mrx.mr1;
    case 5:return c->core.mr.mrx.mr2;case 6:return c->core.sr.srx.sr0;
    default:return c->core.sr.srx.sr1;
    }
}
static inline __attribute__((always_inline)) adsp_reg16 adsp330_alu_y(adsp2100 *c,unsigned r)
{
    switch(r) {case 0:return c->core.ay0;case 1:return c->core.ay1;
        case 2:return c->core.af;default:return c->core.zero;}
}
static inline __attribute__((always_inline)) adsp_reg16 adsp330_mac_x(adsp2100 *c,unsigned r)
{
    switch(r) {
    case 0:return c->core.mx0;case 1:return c->core.mx1;case 2:return c->core.ar;
    case 3:return c->core.mr.mrx.mr0;case 4:return c->core.mr.mrx.mr1;
    case 5:return c->core.mr.mrx.mr2;case 6:return c->core.sr.srx.sr0;
    default:return c->core.sr.srx.sr1;
    }
}
static inline __attribute__((always_inline)) adsp_reg16 adsp330_mac_y(adsp2100 *c,unsigned r)
{
    switch(r) {case 0:return c->core.my0;case 1:return c->core.my1;
        case 2:return c->core.mf;default:return c->core.zero;}
}
#define AX330(x) (adsp330_alu_x(c,(unsigned)(x)).u)
#define AY330(y) (adsp330_alu_y(c,(unsigned)(y)).u)
#define MXS330(x) ((int32_t)adsp330_mac_x(c,(unsigned)(x)).s)
#define MXU330(x) ((int32_t)adsp330_mac_x(c,(unsigned)(x)).u)
#define MYS330(y) ((int32_t)adsp330_mac_y(c,(unsigned)(y)).s)
#define MYU330(y) ((int32_t)adsp330_mac_y(c,(unsigned)(y)).u)
static inline __attribute__((always_inline)) int32_t adsp330_alu_op(adsp2100* c, uint32_t op) {
    int32_t xop = BITS(op, 8, 3), yop = BITS(op, 11, 2), res;
    switch (BITS(op, 13, 4)) {
        case 0x00: res = AY330(yop); CALC_NZ(res); break;
        case 0x01:
            yop = AY330(yop); res = yop + 1; CALC_NZ(res);
            if (yop == 0x7fff) SET_V; else if (yop == 0xffff) SET_C;
            break;
        case 0x02:
            xop = AX330(xop); yop = AY330(yop); yop += GET_C >> 3; res = xop + yop;
            CALC_NZVC(xop, yop, res); break;
        case 0x03:
            xop = AX330(xop); yop = AY330(yop); res = xop + yop;
            CALC_NZVC(xop, yop, res); break;
        case 0x04: res = AY330(yop) ^ 0xffff; CALC_NZ(res); break;
        case 0x05:
            yop = AY330(yop); res = -yop; CALC_NZ(res);
            if (yop == 0x8000) SET_V;
            if (yop == 0x0000) SET_C;
            break;
        case 0x06:
            xop = AX330(xop); yop = AY330(yop); res = xop - yop + (GET_C >> 3) - 1;
            CALC_NZVC_SUB(xop, yop, res); break;
        case 0x07:
            xop = AX330(xop); yop = AY330(yop); res = xop - yop;
            CALC_NZVC_SUB(xop, yop, res); break;
        case 0x08:
            yop = AY330(yop); res = yop - 1; CALC_NZ(res);
            if (yop == 0x8000) SET_V; else if (yop == 0x0000) SET_C;
            break;
        case 0x09:
            xop = AX330(xop); yop = AY330(yop); res = yop - xop;
            CALC_NZVC_SUB(yop, xop, res); break;
        case 0x0a:
            xop = AX330(xop); yop = AY330(yop); res = yop - xop + (GET_C >> 3) - 1;
            CALC_NZVC_SUB(yop, xop, res); break;
        case 0x0b: res = AX330(xop) ^ 0xffff; CALC_NZ(res); break;
        case 0x0c: xop = AX330(xop); yop = AY330(yop); res = xop & yop; CALC_NZ(res); break;
        case 0x0d: xop = AX330(xop); yop = AY330(yop); res = xop | yop; CALC_NZ(res); break;
        case 0x0e: xop = AX330(xop); yop = AY330(yop); res = xop ^ yop; CALC_NZ(res); break;
        default:   /* ABS X */
            xop = AX330(xop);
            res = (xop & 0x8000) ? -xop : xop;
            CLR_FLAGS; CLR_S;
            if (xop == 0) SET_Z;
            if (xop == 0x8000) { SET_N; SET_V; }
            if (xop & 0x8000) SET_S;
            break;
    }
    return res;
}

static inline __attribute__((always_inline)) void adsp330_alu_op_ar(adsp2100* c, uint32_t op) {
    int32_t res = adsp330_alu_op(c, op);
    if ((c->mstat & MSTAT_SATURATE) && GET_V) res = GET_C ? -32768 : 32767;
    c->core.ar.u = (uint16_t)res;
}
static inline __attribute__((always_inline)) void adsp330_alu_op_af(adsp2100* c, uint32_t op) { c->core.af.u = (uint16_t)adsp330_alu_op(c, op); }

/* ---- MAC ---- */

/* returns 0 for the no-op form */
static inline __attribute__((always_inline)) int adsp330_mac_op(adsp2100* c, uint32_t op, int64_t* out) {
    int shift = (c->mstat & MSTAT_INTEGER) ? 0 : 1;
    int xr = BITS(op, 8, 3), yr = BITS(op, 11, 2), f = BITS(op, 13, 4);
    int32_t xop, yop, temp;
    int64_t res, mr = (int64_t)c->core.mr.mr;
    if (f == 0) return 0;
    switch (f) {
        case 0x05: case 0x09: case 0x0d: xop = MXS330(xr); yop = MYU330(yr); break;    /* SU */
        case 0x06: case 0x0a: case 0x0e: xop = MXU330(xr); yop = MYS330(yr); break;    /* US */
        case 0x07: case 0x0b: case 0x0f: xop = MXU330(xr); yop = MYU330(yr); break;    /* UU */
        default:                         xop = MXS330(xr); yop = MYS330(yr); break;    /* SS, RND */
    }
    temp = (int32_t)(((uint32_t)xop * (uint32_t)yop) << shift);
    switch (f) {
        case 0x01: case 0x04: case 0x05: case 0x06: case 0x07: res = (int64_t)temp; break;
        case 0x02: case 0x08: case 0x09: case 0x0a: case 0x0b: res = (int64_t)((uint64_t)mr + (uint64_t)(int64_t)temp); break;
        default: res = (int64_t)((uint64_t)mr - (uint64_t)(int64_t)temp); break;
    }
    if (f <= 3) {   /* RND */
        temp &= 0xffff;
        res += 0x8000;
        if (temp == 0x8000) res &= ~(int64_t)0x10000;
    }
    *out = res;
    return 1;
}

static inline __attribute__((always_inline)) void adsp330_mac_op_mr(adsp2100* c, uint32_t op) {
    int64_t res;
    if (!adsp330_mac_op(c, op, &res)) return;
    uint32_t t = (uint32_t)((uint64_t)res >> 31) & 0x1ff;
    CLR_MV;
    if (t != 0x000 && t != 0x1ff) SET_MV;
    c->core.mr.mr = (uint64_t)res;
}
static inline __attribute__((always_inline)) void adsp330_mac_op_mf(adsp2100* c, uint32_t op) {
    int64_t res;
    if (!adsp330_mac_op(c, op, &res)) return;
    c->core.mf.u = (uint16_t)((uint32_t)res >> 16);
}

static inline __attribute__((always_inline)) void adsp330_compute(adsp2100 *c,uint32_t op)
{
    switch(BITS(op,17,2)) {
    case 0:adsp330_mac_op_mr(c,op);break;case 1:adsp330_alu_op_ar(c,op);break;
    case 2:adsp330_mac_op_mf(c,op);break;default:adsp330_alu_op_af(c,op);break;
    }
}
static inline __attribute__((always_inline)) void adsp_fused342_body(adsp2100 *c,uint32_t op)
{
    uint32_t temp;
        switch (BITS(op, 16, 8)) {
            case 0x00: case 0x01: case 0x08: break;
            case 0x02:
                if (BIT1(op, 15)) { c->idle = 1; c->icount = 0; }
                else if (adsp_static327_condition(c,BITS(op, 0, 4))) {
                    if (BIT1(op, 5)) c->flagout = 0;
                    if (BIT1(op, 4)) c->flagout ^= 1;
                    if (BIT1(op, 7)) c->fl0 = 0;
                    if (BIT1(op, 6)) c->fl0 ^= 1;
                    if (BIT1(op, 9)) c->fl1 = 0;
                    if (BIT1(op, 8)) c->fl1 ^= 1;
                    if (BIT1(op, 11)) c->fl2 = 0;
                    if (BIT1(op, 10)) c->fl2 ^= 1;
                }
                break;
            case 0x03:
                if (BIT1(op, 1) ? c->flagin : !c->flagin) {
                    if (BIT1(op, 0)) pc_stack_push(c);
                    c->pc = BITS(op, 4, 12) | BITS(op, 2, 2) << 12;
                }
                break;
            case 0x04:
                if (BIT1(op, 4)) pc_stack_pop_val(c);
                if (BIT1(op, 3)) loop_stack_pop(c);
                if (BIT1(op, 2)) cntr_stack_pop(c);
                if (BIT1(op, 1)) { if (BIT1(op, 0)) stat_stack_pop(c); else stat_stack_push(c); }
                break;
            case 0x05:
                if (GET_MV) {
                    if (c->core.mr.mrx.mr2.u & 0x80) { c->core.mr.mrx.mr2.u = 0xffff; c->core.mr.mrx.mr1.u = 0x8000; c->core.mr.mrx.mr0.u = 0x0000; }
                    else { c->core.mr.mrx.mr2.u = 0x0000; c->core.mr.mrx.mr1.u = 0x7fff; c->core.mr.mrx.mr0.u = 0xffff; }
                }
                break;
            case 0x06: {   /* DIVS */
                uint32_t xop = AX330(BITS(op, 8, 3)), yop = AY330(BITS(op, 11, 2));
                temp = xop ^ yop;
                c->astat = (c->astat & ~QFLAG) | ((temp >> 10) & QFLAG);
                c->core.af.u = (uint16_t)((yop << 1) | (c->core.ay0.u >> 15));
                c->core.ay0.u = (uint16_t)((c->core.ay0.u << 1) | (temp >> 15));
                break;
            }
            case 0x07: {   /* DIVQ */
                uint32_t xop = AX330(BITS(op, 8, 3));
                int32_t res = GET_Q ? (int32_t)c->core.af.u + (int32_t)xop : (int32_t)c->core.af.u - (int32_t)xop;
                temp = (uint32_t)res ^ xop;
                c->astat = (c->astat & ~QFLAG) | ((temp >> 10) & QFLAG);
                c->core.af.u = (uint16_t)(((uint32_t)res << 1) | (c->core.ay0.u >> 15));
                c->core.ay0.u = (uint16_t)((c->core.ay0.u << 1) | ((~temp >> 15) & 1));
                break;
            }
            case 0x09:
                temp = BITS(op, 2, 3);
                modify_address(c, temp, (temp & 4) | (op & 3));
                break;
            case 0x0a:
                if (adsp_static327_condition(c,BITS(op, 0, 4))) {
                    pc_stack_pop(c);
                    if (BIT1(op, 4)) stat_stack_pop(c);
                }
                break;
            case 0x0b:
                if (adsp_static327_condition(c,BITS(op, 0, 4))) {
                    if (BIT1(op, 4)) pc_stack_push(c);
                    c->pc = c->i[4 + BITS(op, 6, 2)] & 0x3fff;
                }
                break;
            case 0x0c:
                if (BIT1(op, 3)) c->mstat = BIT1(op, 2) ? (c->mstat | MSTAT_GOMODE) : (c->mstat & ~MSTAT_GOMODE);
                if (BIT1(op, 13)) c->mstat = BIT1(op, 12) ? (c->mstat | MSTAT_INTEGER) : (c->mstat & ~MSTAT_INTEGER);
                if (BIT1(op, 15)) c->mstat = BIT1(op, 14) ? (c->mstat | MSTAT_TIMER) : (c->mstat & ~MSTAT_TIMER);
                if (BIT1(op, 5)) c->mstat = BIT1(op, 4) ? (c->mstat | MSTAT_BANK) : (c->mstat & ~MSTAT_BANK);
                if (BIT1(op, 7)) c->mstat = BIT1(op, 6) ? (c->mstat | MSTAT_REVERSE) : (c->mstat & ~MSTAT_REVERSE);
                if (BIT1(op, 9)) c->mstat = BIT1(op, 8) ? (c->mstat | MSTAT_STICKYV) : (c->mstat & ~MSTAT_STICKYV);
                if (BIT1(op, 11)) c->mstat = BIT1(op, 10) ? (c->mstat | MSTAT_SATURATE) : (c->mstat & ~MSTAT_SATURATE);
                update_mstat(c);
                break;
            case 0x0d: {
                int s = BITS(op, 0, 4), d = BITS(op, 4, 4);
                int32_t v;
                switch (BITS(op, 8, 2)) {
                    case 0: v = adsp330_read0(c, s); break;
                    case 1: v = read_reg1(c, s); break;
                    case 2: v = read_reg2(c, s); break;
                    default: v = read_reg3(c, s); break;
                }
                switch (BITS(op, 10, 2)) {
                    case 0: adsp_original_write0_316(c, d, v); break;
                    case 1: write_reg1(c, d, v); break;
                    case 2: write_reg2(c, d, v); break;
                    default: write_reg3(c, d, v); break;
                }
                break;
            }
            case 0x0e: if (adsp_static327_condition(c,BITS(op, 0, 4))) shift_op(c, op); break;
            case 0x0f: shift_op_imm(c, op); break;
            case 0x10:
                shift_op(c, op);
                adsp_original_write0_316(c, BITS(op, 4, 4), adsp330_read0(c, BITS(op, 0, 4)));
                break;
            case 0x11:
                if (BIT1(op, 15)) { pgm_write_dag2(c, op, adsp330_read0(c, BITS(op, 4, 4))); shift_op(c, op); }
                else { shift_op(c, op); adsp_original_write0_316(c, BITS(op, 4, 4), pgm_read_dag2(c, op)); }
                break;
            case 0x12:
                if (BIT1(op, 15)) { data_write_dag1(c, op, adsp330_read0(c, BITS(op, 4, 4))); shift_op(c, op); }
                else { shift_op(c, op); adsp_original_write0_316(c, BITS(op, 4, 4), data_read_dag1(c, op)); }
                break;
            case 0x13:
                if (BIT1(op, 15)) { data_write_dag2(c, op, adsp330_read0(c, BITS(op, 4, 4))); shift_op(c, op); }
                else { shift_op(c, op); adsp_original_write0_316(c, BITS(op, 4, 4), data_read_dag2(c, op)); }
                break;
            case 0x14: case 0x15: case 0x16: case 0x17:
                loop_stack_push(c, op & 0x3ffff);
                pc_stack_push(c);
                break;
            case 0x18: case 0x19: case 0x1a: case 0x1b:
                if (adsp_static327_condition(c,BITS(op, 0, 4))) {
                    c->pc = BITS(op, 4, 14);
                    if (c->pc == c->ppc) c->icount = 0;   /* jump to self: nothing changes until an event */
                }
                break;
            case 0x1c: case 0x1d: case 0x1e: case 0x1f:
                if (adsp_static327_condition(c,BITS(op, 0, 4))) { pc_stack_push(c); c->pc = BITS(op, 4, 14); }
                break;
            case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27:
                if (adsp_static327_condition(c,BITS(op, 0, 4))) adsp330_compute(c, op);
                break;
            case 0x28: case 0x29: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f:
                temp = (uint32_t)adsp330_read0(c, BITS(op, 0, 4));
                adsp330_compute(c, op);
                adsp_original_write0_316(c, BITS(op, 4, 4), (int32_t)temp);
                break;
            case 0x30: case 0x31: case 0x32: case 0x33: adsp_original_write0_316(c, BITS(op, 0, 4), sext(op >> 4, 14)); break;
            case 0x34: case 0x35: case 0x36: case 0x37: write_reg1(c, BITS(op, 0, 4), sext(op >> 4, 14)); break;
            case 0x38: case 0x39: case 0x3a: case 0x3b: write_reg2(c, BITS(op, 0, 4), sext(op >> 4, 14)); break;
            case 0x3c: case 0x3d: case 0x3e: case 0x3f: write_reg3(c, BITS(op, 0, 4), sext(op >> 4, 14)); break;
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
            case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f:
                adsp_original_write0_316(c, BITS(op, 0, 4), (int32_t)BITS(op, 4, 16));
                break;
            case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
                adsp330_compute(c, op);
                adsp_original_write0_316(c, BITS(op, 4, 4), (int32_t)pgm_read_dag2(c, op));
                break;
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
                pgm_write_dag2(c, op, adsp330_read0(c, BITS(op, 4, 4)));
                adsp330_compute(c, op);
                break;
            case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67:
                adsp330_compute(c, op);
                adsp_original_write0_316(c, BITS(op, 4, 4), (int32_t)data_read_dag1(c, op));
                break;
            case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e: case 0x6f:
                data_write_dag1(c, op, adsp330_read0(c, BITS(op, 4, 4)));
                adsp330_compute(c, op);
                break;
            case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
                adsp330_compute(c, op);
                adsp_original_write0_316(c, BITS(op, 4, 4), (int32_t)data_read_dag2(c, op));
                break;
            case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:
                data_write_dag2(c, op, adsp330_read0(c, BITS(op, 4, 4)));
                adsp330_compute(c, op);
                break;
            case 0x80: case 0x81: case 0x82: case 0x83: adsp_original_write0_316(c, BITS(op, 0, 4), data_read(BITS(op, 4, 14))); break;
            case 0x84: case 0x85: case 0x86: case 0x87: write_reg1(c, BITS(op, 0, 4), data_read(BITS(op, 4, 14))); break;
            case 0x88: case 0x89: case 0x8a: case 0x8b: write_reg2(c, BITS(op, 0, 4), data_read(BITS(op, 4, 14))); break;
            case 0x8c: case 0x8d: case 0x8e: case 0x8f: write_reg3(c, BITS(op, 0, 4), data_read(BITS(op, 4, 14))); break;
            case 0x90: case 0x91: case 0x92: case 0x93: data_write(BITS(op, 4, 14), adsp330_read0(c, BITS(op, 0, 4))); break;
            case 0x94: case 0x95: case 0x96: case 0x97: data_write(BITS(op, 4, 14), read_reg1(c, BITS(op, 0, 4))); break;
            case 0x98: case 0x99: case 0x9a: case 0x9b: data_write(BITS(op, 4, 14), read_reg2(c, BITS(op, 0, 4))); break;
            case 0x9c: case 0x9d: case 0x9e: case 0x9f: data_write(BITS(op, 4, 14), read_reg3(c, BITS(op, 0, 4))); break;
            default:
                if (op < 0xb00000) {
                    if (op < 0xa00000) break;   /* unreachable */
                    data_write_dag1(c, op, (int32_t)BITS(op, 4, 16));
                } else if (op < 0xc00000) {
                    data_write_dag2(c, op, (int32_t)BITS(op, 4, 16));
                } else {
                    /* 11PPDDAx: ALU/MAC to AR/MR with DM read via DAG1 and PM read via DAG2 */
                    static const int dd_ofs[4] = { offsetof(adsp_core, ax0), offsetof(adsp_core, ax1), offsetof(adsp_core, mx0), offsetof(adsp_core, mx1) };
                    static const int pd_ofs[4] = { offsetof(adsp_core, ay0), offsetof(adsp_core, ay1), offsetof(adsp_core, my0), offsetof(adsp_core, my1) };
                    if (BIT1(op, 17)) adsp330_alu_op_ar(c, op); else adsp330_mac_op_mr(c, op);
                    ((adsp_reg16*)((uint8_t*)&c->core + dd_ofs[BITS(op, 18, 2)]))->u = (uint16_t)data_read_dag1(c, op);
                    ((adsp_reg16*)((uint8_t*)&c->core + pd_ofs[BITS(op, 20, 2)]))->u = (uint16_t)pgm_read_dag2(c, op >> 4);
                }
                break;
        }
}
