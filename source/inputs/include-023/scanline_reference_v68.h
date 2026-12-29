/* Frozen v68 scalar reference, used only by the differential probe. */
static bool raster_scanline_reference(const voodoo_state_t* s, const poly_t* pp,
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
    for (unsigned unit = 0; unit < 2; ++unit) {
        if (!p->tex[unit]) continue;
        const vregs_t *r = &p->tex[unit]->r;
        iters[unit] = (double)r->starts + (double)dy * r->dsdy + (double)dx * r->dsdx;
        itert[unit] = (double)r->startt + (double)dy * r->dtdy + (double)dx * r->dtdx;
        iterw_tex[unit] = (double)r->startw + (double)dy * r->dwdy + (double)dx * r->dwdx;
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
                if (!fetch_texel(p->tex[unit], p->texmode[unit], &d, x,
                                 iters[unit], itert[unit], iterw_tex[unit], &lod, &sample)) {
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
            const vregs_t *r = &p->tex[unit]->r;
            iters[unit] += (double)r->dsdx;
            itert[unit] += (double)r->dtdx;
            iterw_tex[unit] += (double)r->dwdx;
        }
    }
    for (int i = 1; i < 5; i++) result->count[i] += st[i];
    return true;
}
