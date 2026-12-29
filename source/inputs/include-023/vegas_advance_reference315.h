void vegas_advance_reference(VegasBus *bus, uint64_t cpu_steps)
{
    bus->voodoo_busy_steps = cpu_steps < bus->voodoo_busy_steps ?
                            bus->voodoo_busy_steps - cpu_steps : 0;
    war_ide_advance(&bus->ide, cpu_steps, bus->ram, VEGAS_RAM_SIZE);
    if (cpu_steps >= bus->pic_ready_steps) {
        bus->pic_ready_steps = 0;
        bus->pic_ready_reads = 0;
    } else {
        bus->pic_ready_steps -= cpu_steps;
    }
    timekeeper_advance(bus, cpu_steps);
    smc_advance(bus, cpu_steps);
    const VoodooTiming timing = voodoo_timing(bus);
    if (timing.pixel_hz && bus->voodoo_framebuffer) {
        const uint64_t scaled = cpu_steps * timing.pixel_hz + bus->voodoo_pixel_phase;
        const unsigned period = timing.line_pixels * timing.total_lines;
        bus->voodoo_pixel_phase = scaled % 250000000u;
        const uint64_t position = bus->voodoo_beam_pixel + scaled / 250000000u;
        const unsigned sync = timing.sync_line * timing.line_pixels;
        uint64_t crossings;
        unsigned next_beam;
        /* Without a frame wrap, each quotient is exactly the predicate that
           the beam has reached sync. Keep the original division path for
           wrapping/multiple frames or geometry outside this checked case. */
        if (bus->voodoo_beam_pixel < period && position < period && sync <= period) {
            crossings = (uint64_t)(position >= sync) -
                        (uint64_t)(bus->voodoo_beam_pixel >= sync);
            next_beam = (unsigned)position;
        } else {
            const uint64_t before = war_voodoo_clock_quotient(bus->voodoo_beam_pixel + period - sync,period);
            const uint64_t after = war_voodoo_clock_quotient(position + period - sync,period);
            crossings = after - before;
            next_beam = (unsigned)(position-war_voodoo_clock_quotient(position,period)*period);
        }
        const bool wrapped = position >= period;
        if ((bus->sio_irq_enable & 0x20u) &&
            (bus->sio_reset & 0x10u ? wrapped : crossings != 0))
            bus->sio_vsync_pending = true;
        if (bus->voodoo_swap_waiting) {
            if (crossings >= bus->voodoo_fifo_wait) voodoo_finish_swap(bus);
            else bus->voodoo_fifo_wait -= (unsigned)crossings;
        }
        bus->voodoo_beam_pixel = next_beam;
    }
    if (bus->voodoo_fifo_ready && !bus->voodoo_busy_steps && !bus->voodoo_swap_waiting)
        voodoo_fifo_drain(bus);
    if ((bus->voodoo_process_control & 0x10000000u) && bus->voodoo_pci_counter) {
        /* 33 1/3 MHz PCI from the 100 MHz Nile clock. Stop both counters
           at the end of the programmed sampling interval. The nominal
           oscillator model uses the 6:1 ratio suggested by the reference. */
        const uint64_t scaled_pci = cpu_steps * 2 + bus->voodoo_pci_phase;
        uint64_t clocks = scaled_pci / 15;
        bus->voodoo_pci_phase = (unsigned)(scaled_pci % 15);
        if (clocks > bus->voodoo_pci_counter) clocks = bus->voodoo_pci_counter;
        bus->voodoo_pci_counter -= (unsigned)clocks;
        bus->voodoo_osc_counter = (bus->voodoo_osc_counter + (unsigned)clocks * 6u) & 0xffffu;
    }
    /* Both free-running timers use the same 100 MHz system clock phase. */
    const uint64_t scaled = cpu_steps * 2 + bus->nile_clock_phase;
    const uint64_t elapsed = scaled / 5;
    bus->nile_clock_phase = (unsigned)(scaled % 5);
    if ((bus->nile[NILE_T2_CONTROL] & 1u) &&
        nile_countdown(&bus->measurement_ticks, elapsed, bus->nile[NILE_T2_PERIOD])) {
        bus->nile_pending |= NILE_MEASUREMENT_IRQ;
    }
    /* Keep the established watchdog timing and IRQ path. */
    if (!(bus->nile[NILE_T3_CONTROL] & 1u)) return;
    if (elapsed < bus->watchdog_ticks) {
        bus->watchdog_ticks -= elapsed;
        return;
    }
    const uint64_t period = (uint64_t)bus->nile[NILE_T3_PERIOD] + 1;
    bus->watchdog_ticks = period - (elapsed - bus->watchdog_ticks) % period;
    bus->nile_pending |= NILE_WATCHDOG_IRQ;
}
