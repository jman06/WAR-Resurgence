/* Frozen v69 general combiner, test-only. */
static rgba_t comb_apply_reference(const comb_t* c, rgba_t local, rgba_t other, rgba_t x4, rgba_t x5) {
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
