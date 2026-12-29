/* Frozen v319 original FIFO logic. */
static void reference_fifo_drain(VegasBus *bus)
{
    while (bus->voodoo_fifo_ready && !bus->voodoo_fifo_failed &&
           !bus->voodoo_swap_waiting && !bus->voodoo_busy_steps) {
        const uint32_t header = fifo_word(bus, 0);
        if (bus->voodoo_fifo_source) {
            const unsigned index=(bus->voodoo_fifo_read-bus->voodoo_fifo_first)/4u;
            bus->voodoo_packet_pc=bus->voodoo_fifo_source[index].pc;
            bus->voodoo_packet_ra=bus->voodoo_fifo_source[index].ra;
        }
        const unsigned type = header & 7u;
        const unsigned control = (header >> 3) & 7u;
        unsigned length = 1;
        bool supported = true;
        unsigned next = UINT32_MAX;
        switch (type) {
        case 0:
            if (control == 3) {
                next = ((header >> 6) & 0x7fffffu) * 4u;
                supported = next >= bus->voodoo_fifo_first && next < bus->voodoo_fifo_end;
            } else supported = control == 0;
            break;
        case 1: length += header >> 16; break;
        case 2: length += register_mask_words(header >> 3); break;
        case 3: supported = war_packet3_length(header, &length); break;
        case 4: length += register_mask_words((header >> 15) & 0x3fffu) + (header >> 29); break;
        case 5: length += ((header >> 3) & 0x7ffffu) + 1u; break;
        default: supported = false; break;
        }
        if (length > (bus->voodoo_fifo_end - bus->voodoo_fifo_first) / 4u) supported = false;
        if (supported && length > bus->voodoo_fifo_ready) return;
        if (supported && (type == 1 || type == 2 || type == 4)) {
            supported = fifo_register_packet(bus, header);
        } else if (supported && type == 5) {
            supported = fifo_memory_packet(bus, header, length - 2u);
        } else if (supported && type == 3) {
            supported = fifo_triangle_packet(bus, length);
        }
        if (!supported) {
            bus->voodoo_fifo_failed = true;
            bus->voodoo_fifo_fault = header;
            /* Preserve a bounded rejected triangle packet for diagnosis. */
            unsigned audit_length;
            if (type == 3 && bus->voodoo_packet_audit &&
                war_packet3_length(header, &audit_length) &&
                audit_length <= bus->voodoo_fifo_ready && audit_length <= WAR_TYPE3_MAX_WORDS) {
                uint32_t rejected[WAR_TYPE3_MAX_WORDS];
                for (unsigned i = 0; i < audit_length; ++i) rejected[i] = fifo_word(bus, i);
                bus->voodoo_packet_audit(bus, rejected, audit_length);
            }
            return;
        }
        for (unsigned i = 0; i < length; ++i) {
            const unsigned address = fifo_address(bus, i);
            bus->voodoo_fifo_valid[(address - bus->voodoo_fifo_first) / 4u] = 0;
        }
        bus->voodoo_fifo_read = next == UINT32_MAX ? fifo_address(bus, length) : next;
        bus->voodoo_fifo_ready -= length;
        if (next != UINT32_MAX) {
            bus->voodoo_fifo_ready = 0;
            fifo_find_ready(bus);
        }
        ++bus->voodoo_fifo_packets;
    }
}

static bool reference_fifo_write(VegasBus *bus, unsigned aperture, uint32_t value)
{
    const unsigned relative = aperture & 0x3fffcu;
    const unsigned address = bus->voodoo_fifo_first + relative;
    if (address >= bus->voodoo_fifo_end || !ensure_voodoo_framebuffer(bus)) return false;
    if (!bus->voodoo_fifo_valid)
        bus->voodoo_fifo_valid = calloc(65536u, 1);
    if (!bus->voodoo_fifo_source)
        bus->voodoo_fifo_source = calloc(65536u, sizeof(*bus->voodoo_fifo_source));
    if (!bus->voodoo_fifo_valid || !bus->voodoo_fifo_source) return false;
    bus->voodoo_fifo_source[relative/4u].pc=bus->voodoo_guest_pc;
    bus->voodoo_fifo_source[relative/4u].ra=bus->voodoo_guest_ra;
    if (aperture & 0x40000u)
        value = ((value & 0xffu) << 24) | ((value & 0xff00u) << 8) |
                ((value >> 8) & 0xff00u) | (value >> 24);
    /* Host-only evidence retains the actual post-endian-swap store value.
       It is never used to repair, replace or validate guest-visible FIFO data. */
    bus->voodoo_fifo_source[relative / 4u].written_value = value;
    bus->voodoo_framebuffer[address / 2u] = (uint16_t)value;
    bus->voodoo_framebuffer[address / 2u + 1u] = (uint16_t)(value >> 16);
    bus->voodoo_fifo_valid[relative / 4u] = 1;
    bus->voodoo_fbi_draw[0x1f0 / 4] = address;
    fifo_find_ready(bus);
    reference_fifo_drain(bus);
    return !bus->voodoo_fifo_failed;
}
