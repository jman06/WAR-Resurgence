#include "vegas_bus.h"
#include "voodoo_clock_division.h"
#include "dcs.h"

#include <stdlib.h>
#include <string.h>

enum {
    NILE_BASE = 0x1fa00000,
    NILE_PCI = 0x1fa00200,
    NILE_CS2 = 0x10 / 4,
    NILE_CS3 = 0x18 / 4,
    NILE_CS4 = 0x20 / 4,
    NILE_CS5 = 0x28 / 4,
    NILE_CS6 = 0x30 / 4,
    NILE_CS7 = 0x38 / 4,
    CS2_PROGRAMMING = 0x80,
    PLD_READY = 2,
    PLD_DONE = 1
};

/* The vendored DCS core hosts one board instance per diagnostic process. */
static VegasBus *sound_bus;
static bool fifo_header_cache_enabled;
void vegas_set_fifo_header_cache(bool enabled) { fifo_header_cache_enabled=enabled; }

static uint16_t sound_fifo_status(void)
{
    const unsigned count = sound_bus->fifo_count;
    return count == 0 ? 8 : count >= 512 ? 0x30 : count >= 256 ? 0x10 : 0;
}

static uint16_t sound_fifo_read(void)
{
    if (!sound_bus->fifo_count) {
        return UINT16_MAX;
    }
    const unsigned index = sound_bus->fifo_first++ % 512u;
    --sound_bus->fifo_count;
    return sound_bus->dcs_fifo[index];
}

static void set_sound_irq(uint8_t flag, int state)
{
    if (state) sound_bus->dcs_irq |= flag;
    else sound_bus->dcs_irq &= (uint8_t)~flag;
}

static void sound_input_empty(int state) { set_sound_irq(0x80, state); }
static void sound_output_full(int state) { set_sound_irq(0x40, state); }

void vegas_attach_dcs(VegasBus *bus)
{
    sound_bus = bus;
    bus->dcs_firmware = true;
    bus->dcs_irq = 0x80;
    bus->ioasic_sound_control = 1;
    const dcs_callbacks callbacks = {sound_fifo_read, sound_fifo_status,
                                     sound_input_empty, sound_output_full};
    dcs_set_callbacks(&callbacks);
    dcs_reset_w(0);
}

enum {
    NILE_INT_ROUTE = 0x88 / 4,
    NILE_INT_CLEAR = 0xa0 / 4,
    NILE_T2_PERIOD = 0x1e0 / 4,
    NILE_T2_CONTROL = 0x1e4 / 4,
    NILE_T2_COUNTER = 0x1e8 / 4,
    NILE_T3_PERIOD = 0x1f0 / 4,
    NILE_T3_CONTROL = 0x1f4 / 4,
    NILE_T3_COUNTER = 0x1f8 / 4,
    NILE_WATCHDOG_IRQ = 1 << 5,
    NILE_MEASUREMENT_IRQ = 1 << 6,
    NILE_PCI_INTC = 1 << 10,
    NILE_PCI_INTD = 1 << 11
};

static uint16_t ioasic_irq_status(const VegasBus *bus)
{
    return 0x2001u | bus->dcs_irq | (bus->fifo_count ? 0u : 8u);
}

static uint8_t sio_irq_status(const VegasBus *bus)
{
    const unsigned control = bus->ioasic_interrupt_control;
    const uint8_t ioasic = (control & 1u) && (ioasic_irq_status(bus) & control & 0x3ffeu) ? 4u : 0u;
    const uint16_t smc = bus->smc_registers[2][6];
    const uint8_t ethernet = ((smc >> 8) & smc & 0x7fu) ? 0x10u : 0;
    return ioasic | ethernet | (bus->timekeeper_irq_pending ? 1u : 0u) |
           (bus->adc_irq_pending ? 2u : 0u) | (bus->sio_vsync_pending ? 0x20u : 0u);
}

static uint32_t nile_pending(const VegasBus *bus)
{
    return bus->nile_pending |
           ((sio_irq_status(bus) & bus->sio_irq_enable) ? NILE_PCI_INTC : 0u) |
           (war_ide_irq(&bus->ide) ? NILE_PCI_INTD : 0u);
}

static unsigned nile_route(const VegasBus *bus, unsigned index)
{
    return (bus->nile[NILE_INT_ROUTE + index / 8] >> ((index % 8) * 4)) & 15u;
}

static uint32_t nile_interrupt_status(const VegasBus *bus, unsigned pair)
{
    const uint32_t pending = nile_pending(bus);
    uint32_t status = 0;
    for (unsigned i = 0; i < 16; ++i) {
        const unsigned route = nile_route(bus, i);
        if ((pending & (1u << i)) && (route >> 1) == 4u + pair) {
            status |= 1u << (i + 16u * (route & 1u));
        }
    }
    return status;
}

uint32_t vegas_irq_pins(const VegasBus *bus)
{
    /* The reference samples sixteen Nile sources. Visit only their currently
       asserted bits; read the live routing registers on every call. No cached
       IRQ state, deferred device update or changed interrupt timing. */
    uint32_t pending = nile_pending(bus)&0xffffu;
    uint32_t pins = 0;
    while (pending) {
#if defined(__GNUC__)
        const unsigned i=(unsigned)__builtin_ctz(pending);
#else
        unsigned i=0;
        while (!(pending&(1u<<i)))++i;
#endif
        pending&=pending-1u;
        const unsigned route = nile_route(bus, i);
        if ((route & 8u) && (route & 7u) < 6u) pins |= 1u << (route & 7u);
    }
    return pins;
}

void vegas_release(VegasBus *bus)
{
    war_ide_close(&bus->ide);
    /* A failed join retains every borrowed framebuffer/texture allocation. */
    if (!war_voodoo_release(bus->voodoo_renderer)) return;
    bus->voodoo_renderer = NULL;
    free(bus->voodoo_fifo_valid);
    bus->voodoo_fifo_valid = NULL;
    free(bus->voodoo_fifo_source);
    bus->voodoo_fifo_source = NULL;
    free(bus->voodoo_framebuffer);
    bus->voodoo_framebuffer = NULL;
}

static VoodooTiming voodoo_timing(const VegasBus *bus)
{
    return bus->voodoo_timing_cache;
}
static void update_voodoo_timing(VegasBus *bus);
static uint32_t voodoo_fbi_value(const VegasBus *bus, unsigned index);
static void voodoo_fifo_drain(VegasBus *bus);

static void voodoo_finish_swap(VegasBus *bus)
{
    if (!bus->voodoo_swap_hold) bus->voodoo_front ^= 1u;
    ++bus->voodoo_swaps;
    bus->voodoo_swap_waiting = false;
    if (!bus->voodoo_swap_hold && bus->voodoo_swap_audit) bus->voodoo_swap_audit(bus);
}

static bool nile_countdown(uint64_t *ticks, uint64_t elapsed, uint32_t reload)
{
    if (elapsed <= *ticks) {
        *ticks -= elapsed;
        return false;
    }
    const uint64_t period = (uint64_t)reload + 1;
    *ticks = reload - (elapsed - *ticks - 1u) % period;
    return true;
}

static void timekeeper_feed(VegasBus *bus)
{
    const unsigned watchdog = bus->timekeeper[0x7ff7];
    const unsigned multiplier = (watchdog >> 2) & 31u;
    const unsigned shift = 2u * (watchdog & 3u);
    bus->timekeeper_watchdog_steps = (UINT64_C(15625000) << shift) * multiplier;
}

static void timekeeper_advance(VegasBus *bus, uint64_t cpu_steps)
{
    if (!(bus->timekeeper[0x7ff9] & 0x80u)) {
        bus->timekeeper_clock_phase += cpu_steps;
        if (bus->timekeeper_clock_phase >= 250000000u) {
            bus->timekeeper_seconds = (unsigned)((bus->timekeeper_seconds +
                bus->timekeeper_clock_phase / 250000000u) % 60u);
            bus->timekeeper_clock_phase %= 250000000u;
        }
    }
    if (!bus->timekeeper_watchdog_steps) return;
    if (bus->timekeeper_watchdog_steps > cpu_steps) {
        bus->timekeeper_watchdog_steps -= cpu_steps;
        return;
    }
    bus->timekeeper_watchdog_steps = 0;
    bus->timekeeper[0x7ff0] |= 0x80u;
    if (bus->timekeeper[0x7ff7] & 0x80u) {
        bus->timekeeper_reset_pending = true;
        bus->timekeeper[0x7ff7] = 0;
    } else {
        bus->timekeeper_irq_pending = true;
    }
}

#include "lan_device.h"

static void smc_advance(VegasBus *bus, uint64_t steps)
{
    if (lan_slots) lan_poll(bus,steps);
    if (!bus->smc_tx_steps) return;
    if (steps < bus->smc_tx_steps) {
        bus->smc_tx_steps -= steps;
        return;
    }
    bus->smc_tx_steps = 0;
    uint16_t *bank0 = bus->smc_registers[0];
    uint16_t *bank2 = bus->smc_registers[2];
    /* The Vegas WAR reference config has no external carrier. The chip
       still completes the packet and reports the enabled carrier errors. */
    uint16_t status = (bank0[1] & 0x4000u) | 1u;
    if (lan_slots) {
        lan_transmit(bus->smc_tx_packet);
    } else {
        if (bank0[0] & 0x0400u) status |= 0x0400u;
        if (bank0[0] & 0x1000u) status |= 0x0020u;
    }
    if (status & 0x0420u) bank0[0] &= ~1u;
    bank0[1] = status;
    bank2[6] |= lan_slots ? 4u : 0x24u;
    if (bus->smc_registers[1][6] & 0x0800u) {
        bank2[1] |= 0x8000u;
    } else {
        bus->smc_tx_packet[0] = (uint8_t)status;
        bus->smc_tx_packet[1] = (uint8_t)(status >> 8);
        bank2[2] &= ~0x80u;
        bank2[6] |= 2u;
        bus->smc_tx_complete = true;
    }
}

static bool zero_pixel_fast;
void vegas_set_zero_pixel_fast(bool enabled) { zero_pixel_fast=enabled; }

void vegas_advance(VegasBus *bus, uint64_t cpu_steps)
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
        /* A zero-pixel step cannot move the canonical beam or cross VSYNC.
           Still finish an already-due swap and run every remaining device. */
        if (zero_pixel_fast && scaled<250000000u && bus->voodoo_beam_pixel<period &&
            timing.sync_line<=timing.total_lines) {
            bus->voodoo_pixel_phase=scaled;
            if (bus->voodoo_swap_waiting && !bus->voodoo_fifo_wait) voodoo_finish_swap(bus);
        } else {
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

#ifdef WAR_BEAM_REFERENCE_TEST
#include "vegas_advance_reference315.h"
#endif

static uint32_t decode_window(uint32_t config)
{
    const unsigned code = config & 15;
    return code >= 5 ? UINT32_C(1) << (36 - code) : 0;
}

bool vegas_ram_offset(const VegasBus *bus, uint32_t address, unsigned width, uint32_t *offset)
{
    const uint32_t base = bus->nile[0] & 0xffe00000;
    uint32_t span = decode_window(bus->nile[0]);
    if (span > VEGAS_RAM_SIZE) {
        span = VEGAS_RAM_SIZE;
    }
    if (width == 0 || width > span || address < base || address - base > span - width) {
        return false;
    }
    *offset = address - base;
    return true;
}

static bool cpu_io_index(const VegasBus *bus, uint32_t address, unsigned width, unsigned *index)
{
    const uint32_t cs = bus->nile[NILE_CS5];
    const uint32_t base = cs & 0xffe00000;
    if (!decode_window(cs) || width != 1 || address < base || address - base >= 4) {
        return false;
    }
    *index = address - base;
    return true;
}

static bool fpga_done(const VegasBus *bus)
{
    return !bus->fpga_stall_done && bus->fpga_expected_bits &&
           !(bus->fpga_expected_bits & 7u) &&
           bus->fpga_bits == bus->fpga_expected_bits &&
           bus->fpga_hash == bus->fpga_expected_hash;
}

static bool at_chip_base(const VegasBus *bus, unsigned cs, uint32_t address)
{
    const uint32_t config = bus->nile[cs];
    return decode_window(config) && address == (config & 0xffe00000);
}

static bool chip_offset(const VegasBus *bus, unsigned cs, uint32_t address, uint32_t *offset)
{
    const uint32_t window = bus->nile[cs];
    uint32_t base = window & 0xffe00000;
    if (address < base || address - base >= decode_window(window)) {
        return false;
    }
    *offset = address - base;
    return true;
}

static bool sio_active(const VegasBus *bus)
{
    return (bus->cpu_io[1] & 1u) && fpga_done(bus) &&
           !(bus->nile[NILE_CS2] & CS2_PROGRAMMING);
}

static bool ioasic_index(const VegasBus *bus, uint32_t address, unsigned width, unsigned *slot)
{
    const uint32_t cs = bus->nile[NILE_CS6];
    const uint32_t base = cs & 0xffe00000;
    if (!sio_active(bus) || !(bus->cpu_io[3] & 1u) || !decode_window(cs) ||
        width != 2 || address < base || address - base >= 0x20 || (address & 1u)) {
        return false;
    }
    *slot = (address - base) / 2;
    return true;
}

/* Type 0 configuration cycles on the enabled Nile master windows use
   one-hot IDSEL starting at bit 21. Keep device MMIO a separate boundary. */
static bool pci_config_slot(const VegasBus *bus, uint32_t address, unsigned *slot)
{
    for (unsigned window = 0; window < 2; ++window) {
        const uint32_t mapping = bus->nile[0x60 / 4 + window * 2];
        const uint32_t initiator = bus->nile[0xf0 / 4 + window * 2];
        const uint32_t span = decode_window(mapping);
        const uint32_t base = mapping & 0xffe00000u;
        if ((initiator & 0x0eu) != 0x0au || address < base || address - base >= span) {
            continue;
        }
        const uint32_t select = (address - base) & ~0xffu;
        for (unsigned id = 0; id < 10; ++id) {
            if (select == (UINT32_C(1) << (21 + id))) {
                *slot = id;
                return true;
            }
        }
        *slot = UINT32_MAX;
        return true;
    }
    return false;
}

static bool read_pci_config(VegasBus *bus, unsigned slot, unsigned reg, uint64_t *value)
{
    if (slot == 0) {
        *value = reg == 0 ? 0x005a1033u : bus->pci[reg / 4];
        return true;
    }
    if (slot == 5) return war_ide_cfg_read(&bus->ide, reg, value);
    if (slot != 3) {
        *value = UINT32_MAX;
        return true;
    }
    switch (reg) {
    case 0x00: *value = 0x0002121au; return true;
    case 0x04: *value = bus->voodoo_command; return true;
    case 0x08: *value = 0x03800002u; return true;
    case 0x10: *value = bus->voodoo_bar; return true;
    case 0x40:
        /* Vegas Voodoo 2 reports fab ID 4 and graphics revision 4. */
        *value = (bus->voodoo_init_enable & ~0xff000u) | 0x00044000u;
        return true;
    case 0x54:
        *value = bus->voodoo_process_control | (bus->voodoo_pci_counter << 16) |
                 bus->voodoo_osc_counter;
        return true;
    default: return false;
    }
}

static bool write_pci_config(VegasBus *bus, unsigned slot, unsigned reg, uint32_t value)
{
    if (slot == 5) return war_ide_cfg_write(&bus->ide, reg, value);
    if (slot != 3) return false;
    switch (reg) {
    case 0x04: bus->voodoo_command = value & 3u; return true;
    case 0x10: bus->voodoo_bar = value & 0xff000000u; return true;
    case 0x40: bus->voodoo_init_enable = value; return true;
    case 0x54:
        bus->voodoo_process_control = value & 0x70000000u;
        bus->voodoo_pci_counter = (value >> 16) & 0xfffu;
        if (!(value & 0x10000000u)) {
            bus->voodoo_osc_counter = 0;
            bus->voodoo_pci_phase = 0;
        }
        return true;
    case 0x44: case 0x48:
        /* Write-only PCI bus snoop addresses. WAR clears both for one board. */
        return value == 0;
    default: return false;
    }
}

static bool pci_io_address(const VegasBus *bus, uint32_t physical, uint32_t *port)
{
    for (unsigned window = 0; window < 2; ++window) {
        const uint32_t initiator = bus->nile[0xf0 / 4 + window * 2];
        const unsigned mapping = 0x60 / 4 + window * 2;
        if ((initiator & 0x0eu) != 2u || !chip_offset(bus, mapping, physical, port))
            continue;
        const uint32_t span = decode_window(bus->nile[mapping]);
        *port |= initiator & ~(span - 1u);
        return true;
    }
    return false;
}

static bool voodoo_register_offset(const VegasBus *bus, uint32_t address, uint32_t *offset)
{
    if ((bus->nile[0xf8 / 4] & 0x0eu) != 6u || !(bus->voodoo_command & 2u) ||
        !chip_offset(bus, 0x68 / 4, address, offset)) {
        return false;
    }
    const uint32_t size = decode_window(bus->nile[0x68 / 4]);
    const uint32_t pci_address = (bus->nile[0xf8 / 4] & ~(size - 1u)) | *offset;
    if (pci_address < bus->voodoo_bar || pci_address - bus->voodoo_bar >= 0x01000000u) {
        return false;
    }
    *offset = pci_address - bus->voodoo_bar;
    return true;
}

static int fbi_init_index(uint32_t offset)
{
    if (offset >= 0x210 && offset <= 0x21c && !(offset & 3u)) {
        return (int)((offset - 0x210) / 4);
    }
    if (offset == 0x200) return 4;
    if (offset >= 0x244 && offset <= 0x24c && !(offset & 3u)) {
        return 5 + (int)((offset - 0x244) / 4);
    }
    return -1;
}

static uint32_t voodoo_fbi_value(const VegasBus *bus, unsigned index)
{
    static const uint32_t reset[] = {
        0x00000410u, 0x00201102u, 0x80000040u, 0x001e4000u, 1u, 0u, 0u, 0u
    };
    return (bus->voodoo_fbi_written & (1u << index)) ? bus->voodoo_fbi_init[index] : reset[index];
}

static uint8_t dac_pll_read(VegasBus *bus)
{
    /* ICS GENDAC reset parameters. The 3dfx board places CLK1 at 0A/0B. */
    static const uint8_t reset[16][2] = {
        {0x7d, 0x50}, {0x55, 0x49}, {0x2a, 0x43}, {0x77, 0x4a},
        {0x79, 0x49}, {0x6f, 0x47}, {0x74, 0x2b}, {0x71, 0x29},
        [0x0a] = {0x4f, 0x2b}, [0x0b] = {0x79, 0x2e}
    };
    const unsigned index = bus->dac_read_index;
    const unsigned byte = bus->dac_read_byte;
    const uint8_t data = bus->dac_params_written & (1u << (index * 2 + byte)) ?
                             bus->dac_params[index][byte] : reset[index][byte];
    if (byte || index == 0x0e) bus->dac_read_index = (index + 1u) & 15u;
    bus->dac_read_byte = (byte || index == 0x0e) ? 0u : 1u;
    return data;
}

static bool write_dac(VegasBus *bus, uint32_t command)
{
    if (command & ~0xfffu) return false; /* Extended auxiliary addresses are separate. */
    const unsigned port = (command >> 8) & 7u;
    if (command & 0x800u) {
        bus->dac_result = port == 5 ? dac_pll_read(bus) : bus->dac_port[port];
        return true;
    }
    const uint8_t data = (uint8_t)command;
    bus->dac_port[port] = data;
    switch (port) {
    case 4:
        bus->dac_write_index = data & 15u;
        bus->dac_write_byte = 0;
        break;
    case 5: {
        const unsigned index = bus->dac_write_index;
        const unsigned byte = bus->dac_write_byte;
        bus->dac_params[index][byte] = data;
        bus->dac_params_written |= 1u << (index * 2 + byte);
        if (byte || index == 0x0e) bus->dac_write_index = (index + 1u) & 15u;
        bus->dac_write_byte = (byte || index == 0x0e) ? 0u : 1u;
        update_voodoo_timing(bus);
        break;
    }
    case 6:
        update_voodoo_timing(bus);
        break;
    case 7:
        bus->dac_read_index = data & 15u;
        bus->dac_read_byte = 0;
        break;
    }
    return true;
}

static VoodooTiming compute_voodoo_timing(const VegasBus *bus)
{
    const uint32_t hs = bus->voodoo_fbi_draw[0x220 / 4];
    const uint32_t vs = bus->voodoo_fbi_draw[0x224 / 4];
    if (!hs || !vs || (voodoo_fbi_value(bus, 1) & 0x100u))
        return (VoodooTiming){0};
    const unsigned sync = (vs >> 16) & 0x1fffu;
    const unsigned lines = sync + (vs & 0x1fffu);
    /* Reserved vSync bits cannot define a nonzero vertical period.
       Hold video timing disabled until valid fields are programmed. */
    if (!lines) return (VoodooTiming){0};
    const unsigned width = ((hs >> 16) & 0x7ffu) + (hs & 0x1ffu) + 2u;
    const unsigned select = bus->dac_params[0x0e][0];
    const unsigned dac_index = select & 0x20u ? select & 7u : 0u;
    const unsigned parameter_mask = 3u << (dac_index * 2u);
    /* ICS5342 PC reset clock is 25.175 MHz. Once programmed, decode
       the PLL divider fields for the selected CLK0 parameter pair. */
    unsigned hz = 25175000u;
    if ((bus->dac_params_written & parameter_mask) == parameter_mask) {
        const unsigned m = bus->dac_params[dac_index][0] & 127u;
        const unsigned np = bus->dac_params[dac_index][1];
        const unsigned n = np & 31u;
        const unsigned postscale = (np >> 5) & 3u;
        hz = (unsigned)(14318180ull * (m + 2u) / ((n + 2u) << postscale));
    }
    /* Voodoo 2 24-bit output uses the DAC's returned 1x clock on
       DACDATA16. The programmed PLL is VCLK2X. Other clock routes
       retain the established model until their wiring is established. */
    const uint32_t init1 = voodoo_fbi_value(bus, 1);
    const uint32_t init5 = voodoo_fbi_value(bus, 5);
    if ((init1 & ((3u << 20) | (1u << 22) | (1u << 17))) == (1u << 22) &&
        (init5 & (1u << 13)) && (bus->dac_port[6] & 0xf0u) == 0x70u)
        hz /= 2u;
    return (VoodooTiming){width, lines, sync, hz};
}

/* Every accepted write to hSync, vSync, fbiInit1 or DAC parameters refreshes
 * this bounded cache. Zero-initialized reset state has timing disabled.
 * Preserve the existing equations and partial-PLL reset-clock fallback. */
static void update_voodoo_timing(VegasBus *bus)
{
    bus->voodoo_timing_cache = compute_voodoo_timing(bus);
}

static unsigned voodoo_memory_fifo_free(const VegasBus *bus)
{
    if (!(voodoo_fbi_value(bus, 0) & (1u << 13))) return 0xffffu;
    const uint32_t init4 = voodoo_fbi_value(bus, 4);
    const unsigned first = (init4 >> 8) & 0x3ffu;
    unsigned last = (init4 >> 18) & 0x3ffu;
    if (last > 511u) last = 511u; /* 4 KiB pages of the 2 MiB FBI. */
    if (last < first) return 0;
    const unsigned commands = (last - first + 1u) * 512u;
    /* Direct MMIO completes in order. There are no queued entries yet. */
    return commands < 65536u ? commands - 1u : 0xffffu;
}

static bool read_idle_voodoo_register(const VegasBus *bus, uint32_t offset, uint64_t *value)
{
    if (offset == 0 || offset == 0x204 || offset == 0x240) {
        const VoodooTiming timing = voodoo_timing(bus);
        const unsigned y = timing.line_pixels ? bus->voodoo_beam_pixel / timing.line_pixels : 0;
        const bool retrace = timing.sync_line && y >= timing.sync_line;
        if (offset == 0) {
            *value = 0x3fu | (retrace ? 0x40u : 0u) | (bus->voodoo_busy_steps ? 0x280u : 0u) |
                     (bus->voodoo_front << 10) | (voodoo_memory_fifo_free(bus) << 12) |
                     (bus->voodoo_swap_waiting ? 0x10000280u : 0u);
        } else {
            *value = retrace ? 0 : y;
            if (offset == 0x240 && timing.line_pixels)
                *value |= (bus->voodoo_beam_pixel % timing.line_pixels) << 16;
        }
        return true;
    }
    if (offset >= 0x1e0 && offset <= 0x1f8) {
        if (offset == 0x1e8) *value = bus->voodoo_fifo_read;
        else if (offset == 0x1f4) *value = bus->voodoo_fifo_ready;
        else *value = bus->voodoo_fbi_draw[offset / 4];
        return true;
    }
    if ((offset >= 0x14c && offset <= 0x15c) || offset == 0x25c) {
        if (!war_voodoo_sync_counters(bus->voodoo_renderer)) return false;
        const uint32_t counts = war_voodoo_counter(bus->voodoo_renderer, offset);
        *value = offset == 0x25c ? counts : counts & 0xffffffu;
        return true;
    }
    if (offset == 0x208 || offset == 0x20c) {
        *value = bus->voodoo_fbi_draw[offset / 4];
        return true;
    }
    const int index = fbi_init_index(offset);
    if (index < 0) return false;
    *value = index == 2 && (bus->voodoo_init_enable & 4u) ? bus->dac_result :
                 voodoo_fbi_value(bus, (unsigned)index);
    return true;
}

enum { V2_FRAME_WORDS = 2 * 1024 * 1024 / 2 };

static unsigned voodoo_row_pixels(const VegasBus *bus)
{
    const uint32_t init1 = voodoo_fbi_value(bus, 1);
    const unsigned tiles = ((init1 >> 3) & 30u) | ((init1 >> 19) & 32u) |
                           ((voodoo_fbi_value(bus, 6) >> 30) & 1u);
    return tiles * 32u;
}

static unsigned voodoo_buffer_words(const VegasBus *bus)
{
    return ((voodoo_fbi_value(bus, 2) >> 11) & 0x1ffu) * 2048u;
}

static bool voodoo_double_buffered(const VegasBus *bus)
{
    return !(voodoo_fbi_value(bus, 2) & 0x10u) && !(voodoo_fbi_value(bus, 5) & 0x600u);
}

const uint16_t *vegas_front_buffer(const VegasBus *bus, unsigned *width,
                                   unsigned *height, unsigned *stride)
{
    const uint32_t dimensions = bus->voodoo_fbi_draw[0x20c / 4];
    *width = (dimensions & 0x7ffu) + 1u;
    *height = (dimensions >> 16) & 0x7ffu;
    *stride = voodoo_row_pixels(bus);
    const unsigned base = bus->voodoo_front * voodoo_buffer_words(bus);
    if (!bus->voodoo_framebuffer || !*height || *width > *stride ||
        base + *height * *stride > V2_FRAME_WORDS) return NULL;
    return bus->voodoo_framebuffer + base;
}

static bool ensure_voodoo_framebuffer(VegasBus *bus)
{
    if (!bus->voodoo_framebuffer) {
        bus->voodoo_framebuffer = calloc(V2_FRAME_WORDS, sizeof(uint16_t));
    }
    return bus->voodoo_framebuffer != NULL;
}

static bool ensure_voodoo_renderer(VegasBus *bus);

static bool voodoo_lfb(VegasBus *bus, uint32_t offset, unsigned width_bytes, bool write, uint64_t *value)
{
    if (!war_voodoo_barrier(bus->voodoo_renderer,WAR_BARRIER_CPU_OWNER)) return false;
    const uint32_t mode = bus->voodoo_fbi_draw[0x114 / 4];
    const unsigned select = (mode >> (write ? 4 : 6)) & 3u;
    const unsigned format = mode & 15u;
    const unsigned width = voodoo_row_pixels(bus);
    if (mode & ~0x20ffu || !width || select > 2 || !voodoo_double_buffered(bus) ||
        (write && (select > 1 || (format != 0 && format != 1 && format != 15)))) return false;
    const unsigned buffer = (write && format == 15) || select == 2 ? 2u :
                            select ^ bus->voodoo_front;
    const unsigned pixel = (offset - 0x400000u) / 2u;
    const unsigned x = pixel & 0x3ffu;
    unsigned y = (pixel >> 10) & 0x3ffu;
    if (mode & 0x2000u) {
        const unsigned origin = (voodoo_fbi_value(bus, 3) >> 22) & 0x3ffu;
        y = (origin - y) & 0x3ffu;
    }
    const unsigned address = buffer * voodoo_buffer_words(bus) + y * width + x;
    const unsigned lanes = width_bytes / 2u;
    if (address + lanes > V2_FRAME_WORDS) {
        if (!write) *value = lanes == 1 ? UINT16_MAX : UINT32_MAX;
        return true;
    }
    if (!ensure_voodoo_framebuffer(bus)) return false;
    uint16_t *const word = bus->voodoo_framebuffer + address;
    if (!write) {
        *value = word[0];
        if (lanes == 2) *value |= (uint32_t)word[1] << 16;
    } else if (format == 1) {
        if (!ensure_voodoo_renderer(bus)) return false;
        ++bus->voodoo_console_writes;
        for (unsigned lane = 0; lane < lanes; ++lane) {
            const unsigned packed = (unsigned)(*value >> (lane * 16u)) & 0x7fffu;
            const unsigned r = packed >> 10, g = (packed >> 5) & 31u, b = packed & 31u;
            const uint32_t rgb = ((r * 8u + (r >> 2)) << 16) |
                                 ((g * 8u + (g >> 2)) << 8) | (b * 8u + (b >> 2));
            word[lane] = war_voodoo_rgb565(rgb, bus->voodoo_fbi_draw[0x110 / 4], x + lane, y);
        }
    } else {
        word[0] = (uint16_t)*value;
        if (lanes == 2) word[1] = (uint16_t)(*value >> 16);
    }
    return true;
}

static bool voodoo_fastfill(VegasBus *bus)
{
    if (!war_voodoo_barrier(bus->voodoo_renderer,WAR_BARRIER_FASTFILL)) return false;
    const uint32_t mode = bus->voodoo_fbi_draw[0x110 / 4];
    const uint32_t clip_x = bus->voodoo_fbi_draw[0x118 / 4];
    const uint32_t clip_y = bus->voodoo_fbi_draw[0x11c / 4];
    const unsigned left = (clip_x >> 16) & 0xfffu, right = clip_x & 0xfffu;
    const unsigned top = (clip_y >> 16) & 0xfffu, bottom = clip_y & 0xfffu;
    const unsigned width = voodoo_row_pixels(bus);
    const unsigned plane = voodoo_buffer_words(bus);
    const unsigned draw = (mode >> 14) & 3u;
    const bool color = (mode & 0x200u) != 0, aux = (mode & 0x400u) != 0;
    const bool flip = (mode & 0x20000u) != 0;
    const unsigned origin = (voodoo_fbi_value(bus, 3) >> 22) & 0x3ffu;
    if (!width || !plane || right > width || draw > 1 ||
        (mode & 0x40000u) || !voodoo_double_buffered(bus) ||
        bus->voodoo_busy_steps) {
        return false;
    }
    if (left >= right || top >= bottom || (!color && !aux)) return true;
    const unsigned color_base = (draw ^ bus->voodoo_front) * plane;
    const unsigned aux_base = 2 * plane;
    const unsigned highest_row = flip ? (origin - top) & 0x3ffu : bottom - 1;
    if ((flip && highest_row < ((origin - (bottom - 1)) & 0x3ffu))) return false;
    const unsigned end = highest_row * width + right;
    if (end > plane || (aux && aux_base + end > V2_FRAME_WORDS) ||
        (color && color_base + end > V2_FRAME_WORDS)) return false;
    if (!ensure_voodoo_framebuffer(bus) || !ensure_voodoo_renderer(bus)) return false;
    const uint32_t rgb = bus->voodoo_fbi_draw[0x148 / 4];
    const uint16_t depth = (uint16_t)bus->voodoo_fbi_draw[0x130 / 4];
    uint16_t pattern[4][4];
    for (unsigned y = 0; y < 4; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
            pattern[y][x] = war_voodoo_rgb565(rgb, mode, x, y);
        }
    }
    for (unsigned y = top; y < bottom; ++y) {
        const unsigned row = flip ? (origin - y) & 0x3ffu : y;
        for (unsigned x = left; x < right; ++x) {
            const unsigned pixel = row * width + x;
            if (color) bus->voodoo_framebuffer[color_base + pixel] = pattern[y & 3u][x & 3u];
            if (aux) bus->voodoo_framebuffer[aux_base + pixel] = depth;
        }
    }
    ++bus->voodoo_fill_count;
    bus->voodoo_fill_pixels = (right - left) * (bottom - top);
    bus->voodoo_busy_steps = (bus->voodoo_fill_pixels * UINT64_C(25) + 17u) / 18u;
    return true;
}

static uint32_t fbi_draw_mask(uint32_t offset)
{
    if (offset >= 0x08 && offset <= 0x1c) return 0xffffu;
    if (offset >= 0x20 && offset <= 0x7c) {
        const unsigned parameter = (offset >> 2) & 7u;
        return (parameter <= 2 || parameter == 4) ? 0x00ffffffu : UINT32_MAX;
    }
    if (offset >= 0x160 && offset <= 0x1dc) return UINT32_MAX; /* Fog table. */
    if (offset >= 0x264 && offset <= 0x29c) return UINT32_MAX; /* Setup attributes. */
    switch (offset) {
    case 0x104: case 0x10c: return UINT32_MAX;
    case 0x108: return 0xffu;
    case 0x110: return 0x003fffffu; /* fbzMode */
    case 0x114: return 0x0001ffffu;
    case 0x118: case 0x11c: return 0x0fffffffu; /* clipping */
    case 0x12c: case 0x134: return 0x00ffffffu;
    case 0x138: return 0x1fffffffu;
    case 0x130: case 0x140: case 0x144: case 0x148: return UINT32_MAX;
    case 0x260: return 0x000fffffu;
    case 0x2c0: case 0x2c4: return 0x003fffffu;
    case 0x2c8: return 0x0fffffffu;
    case 0x2cc: case 0x2d0: case 0x2e4: case 0x2e8: case 0x2f0: return UINT32_MAX;
    case 0x2d4: case 0x2d8: return 0x03ffffffu;
    case 0x2e0: return 0x07ffffffu;
    case 0x2ec: return 0x0000ffffu;
    case 0x2f8: return 0x7fffffffu;
    default: return 0;
    }
}

static bool voodoo_sgram_fill(VegasBus *bus, uint32_t command)
{
    if (!war_voodoo_barrier(bus->voodoo_renderer,WAR_BARRIER_FASTFILL)) return false;
    /* A full-device color expand touches every physical SGRAM cell. It
       has the same result in the runtime's logical RGB and aux storage. */
    if (command != 0x80000003u || bus->voodoo_fbi_draw[0x2e4 / 4] != 0 ||
        bus->voodoo_fbi_draw[0x2e8 / 4] != 0x01ff01ffu ||
        (bus->voodoo_fbi_draw[0x110 / 4] & 0x40000u) ||
        !ensure_voodoo_framebuffer(bus)) return false;
    const uint16_t color = (uint16_t)bus->voodoo_fbi_draw[0x2f0 / 4];
    for (unsigned word = 0; word < V2_FRAME_WORDS; ++word) {
        bus->voodoo_framebuffer[word] = color;
    }
    ++bus->voodoo_sgram_fills;
    /* Up to 16 RGB565 pixels per 90 MHz SGRAM fill clock. */
    bus->voodoo_busy_steps = (V2_FRAME_WORDS * UINT64_C(25) + 143u) / 144u;
    return true;
}

bool vegas_select_renderer_backend(VegasBus *bus,WarRendererTarget target)
{
    if(!bus || (unsigned)target>WAR_RENDER_D3D12)return false;
    const bool hardware=target!=WAR_RENDER_SOFTWARE;
    bus->voodoo_gpu_requested=hardware;
    bus->voodoo_backend_requested=target==WAR_RENDER_D3D12?WAR_GPU_D3D12:WAR_GPU_D3D11;
    if(!bus->voodoo_renderer)return true;
    const WarGpuSelection selected=hardware?
        war_voodoo_select_backend(bus->voodoo_renderer,bus->voodoo_backend_requested):
        war_voodoo_select_gpu(bus->voodoo_renderer,false);
    if(selected==WAR_GPU_FAILED)return false;
    if(selected==WAR_GPU_ACTIVE)return true;
    if(hardware)printf("HOST renderer request=%s actual=software reason=hardware-unavailable\n",
        target==WAR_RENDER_D3D12?"D3D12":"D3D11");
    bus->voodoo_gpu_requested=false;
    return war_voodoo_set_gpu(bus->voodoo_renderer,false) &&
        war_voodoo_set_threads(bus->voodoo_renderer,bus->voodoo_renderer_threads?bus->voodoo_renderer_threads:1);
}
bool vegas_select_renderer(VegasBus *bus,bool hardware)
{ return vegas_select_renderer_backend(bus,hardware?WAR_RENDER_D3D11:WAR_RENDER_SOFTWARE); }

static bool ensure_voodoo_renderer(VegasBus *bus)
{
    if (!bus->voodoo_renderer) {
        bus->voodoo_renderer = war_voodoo_create();
        if(bus->voodoo_renderer && !war_voodoo_set_profiling(bus->voodoo_renderer,bus->voodoo_renderer_profiling))return false;
        if (bus->voodoo_renderer && !war_voodoo_set_threads(bus->voodoo_renderer,
            bus->voodoo_renderer_threads?bus->voodoo_renderer_threads:1)) return false;
        if(bus->voodoo_renderer && !vegas_select_renderer_backend(bus,
            !bus->voodoo_gpu_requested?WAR_RENDER_SOFTWARE:
            bus->voodoo_backend_requested==WAR_GPU_D3D12?WAR_RENDER_D3D12:WAR_RENDER_D3D11))return false;
    }
    return bus->voodoo_renderer != NULL;
}

static bool voodoo_triangle(VegasBus *bus, uint32_t offset, uint32_t value)
{
    const unsigned stride = voodoo_row_pixels(bus);
    const unsigned plane = voodoo_buffer_words(bus);
    if (!stride || !plane || plane >= V2_FRAME_WORDS || !voodoo_double_buffered(bus) ||
        ((bus->voodoo_fbi_draw[0x110 / 4] >> 14) & 3u) > 1 ||
        !ensure_voodoo_framebuffer(bus) || !ensure_voodoo_renderer(bus)) {
        return false;
    }
    if (!war_voodoo_layout(bus->voodoo_renderer, bus->voodoo_framebuffer, V2_FRAME_WORDS,
                      stride, plane, bus->voodoo_front, voodoo_fbi_value(bus, 3))) return false;
    return war_voodoo_register(bus->voodoo_renderer, offset, value);
}

static bool write_idle_voodoo_register(VegasBus *bus, uint32_t offset, uint32_t value)
{
    if (offset >= 0x800000u) {
        if (((offset - 0x800000u) >> 21) >= 2) return true;
        return ensure_voodoo_renderer(bus) &&
               war_voodoo_upload(bus->voodoo_renderer, offset - 0x800000u, value);
    }
    const unsigned reg = offset & 0x3ffu;
    const unsigned chips = (offset >> 10) & 15u;
    if (offset < 0x4000 && reg >= 8 && reg <= 0x100) {
        if (reg == 0x80 || reg == 0x100) return voodoo_triangle(bus, offset, value);
        return ensure_voodoo_renderer(bus) && war_voodoo_register(bus->voodoo_renderer, offset, value);
    }
    const uint32_t mask = fbi_draw_mask(offset);
    if (mask) {
        if (offset == 0x26c && value != 0) return false;
        if ((offset == 0x2e4 || offset == 0x2e8 || offset == 0x2f8) && (value & 0x80000000u)) {
            return offset == 0x2f8 && voodoo_sgram_fill(bus, value);
        }
        if (offset >= 0x104 && offset <= 0x1dc && offset != 0x138 &&
            (!ensure_voodoo_renderer(bus) || !war_voodoo_register(bus->voodoo_renderer, offset, value))) {
            return false;
        }
        bus->voodoo_fbi_draw[offset / 4] = value & mask;
        return true;
    }
    if (offset == 0x124) return voodoo_fastfill(bus);
    if (offset == 0x128) {
        if (!war_voodoo_barrier(bus->voodoo_renderer,WAR_BARRIER_SWAP)) return false;
        if ((value & ~0x3ffu) || !voodoo_double_buffered(bus) || bus->voodoo_swap_waiting)
            return false;
        bus->voodoo_swap_hold = (value & 0x200u) != 0;
        if (value & 1u) {
            if (!voodoo_timing(bus).sync_line) return false;
            bus->voodoo_fifo_wait = ((value >> 1) & 255u) + 1u;
            bus->voodoo_swap_waiting = true;
        } else {
            voodoo_finish_swap(bus);
        }
        return true;
    }
    if (offset == 0x120 && value < 4u) {
        /* Zero NOP still waits for real GPU completion in the renderer. It
           does not expose framebuffer data to the CPU or reset counters. */
        if (value && !war_voodoo_sync_counters(bus->voodoo_renderer)) return false;
        /* nopCMD synchronizes with prior work. Status keeps reporting busy
           until the scheduled fill completes. Bits 0 and 1 clear counters. */
        if (value & 1u) {
            for (unsigned reg = 0x14c; reg <= 0x15c; reg += 4) {
                bus->voodoo_fbi_draw[reg / 4] = 0;
            }
        }
        if (value & 2u) bus->voodoo_fbi_draw[0x25c / 4] = 0;
        return !bus->voodoo_renderer || war_voodoo_register(bus->voodoo_renderer, offset, value);
    }
    if (offset < 0x4000 && reg >= 0x300 && reg <= 0x380) {
        if (!ensure_voodoo_renderer(bus) || !war_voodoo_register(bus->voodoo_renderer, offset, value)) {
            return false;
        }
        if (reg == 0x308) value &= 0x003fffffu;
        if (reg >= 0x30c && reg <= 0x318) value &= 0x0007ffffu;
        for (unsigned tmu = 0; tmu < 2; ++tmu) {
            if (!chips || (chips & (2u << tmu))) {
                bus->voodoo_trex[tmu][reg / 4] = value;
            }
        }
        return true;
    }
    if (offset >= 0x1e0 && offset <= 0x1f8) {
        switch (offset) {
        case 0x1e0: {
            const unsigned first = (value & 0x3ffu) << 12;
            const unsigned end = (((value >> 16) & 0x3ffu) + 1u) << 12;
            if (end <= first || end > 2u * V2_FRAME_WORDS || end - first > 0x40000u ||
                bus->voodoo_fifo_ready) return false;
            bus->voodoo_fifo_first = first;
            bus->voodoo_fifo_end = end;
            break;
        }
        case 0x1e8:
            if ((value & 3u) || value < bus->voodoo_fifo_first || value >= bus->voodoo_fifo_end)
                return false;
            bus->voodoo_fifo_read = value;
            break;
        case 0x1e4: case 0x1f4: case 0x1f8:
            if (value) return false;
            if (offset == 0x1f4 && bus->voodoo_fifo_valid) {
                const unsigned words = (bus->voodoo_fifo_end - bus->voodoo_fifo_first) / 4u;
                memset(bus->voodoo_fifo_valid, 0, words);
                bus->voodoo_fifo_ready = 0;
            }
            break;
        default:
            break;
        }
        bus->voodoo_fbi_draw[offset / 4] = value;
        return true;
    }
    if (offset == 0x204) return true; /* Read-only vRetrace. */
    if (offset == 0x228) {
        const unsigned point = value >> 24;
        if (point < 33 && !(voodoo_fbi_value(bus, 1) & 0x100u)) {
            bus->voodoo_clut[point] = value & 0xffffffu;
            bus->voodoo_clut_written_mask |= UINT64_C(1) << point;
        }
        return true;
    }
    if (offset == 0x208 || offset == 0x20c || offset == 0x220 ||
        offset == 0x224 || offset == 0x230) {
        const uint32_t timing_mask = offset == 0x208 ? 0x01ffffffu :
                                     offset == 0x224 ? 0x1fffffffu :
                                     offset == 0x230 ? 0x00ffffffu : 0x07ffffffu;
        bus->voodoo_fbi_draw[offset / 4] = value & timing_mask;
        if (offset != 0x230) bus->voodoo_beam_pixel = 0;
        if (offset == 0x220 || offset == 0x224) update_voodoo_timing(bus);
        return true;
    }
    const int index = fbi_init_index(offset);
    if (index < 0) return false;
    if (bus->voodoo_init_enable & 1u) {
        /* The command engines and PCI FIFO are already empty. Reset requests
           leave them empty. Keep the init state for subsequent readbacks. */
        if (index == 0) value &= 0x7fffffffu;
        if (index == 4 || index == 7) value &= 0x0fffffffu;
        if (index == 6) value &= 0x7fffffffu;
        if (index == 7 && (value & 0x100u) &&
            bus->voodoo_fifo_end <= bus->voodoo_fifo_first) return false;
        bus->voodoo_fbi_init[index] = value;
        bus->voodoo_fbi_written |= 1u << (unsigned)index;
        if (index == 1 || index == 5) update_voodoo_timing(bus);
    }
    return true;
}


static unsigned fifo_address(const VegasBus *bus, unsigned displacement)
{
    const unsigned span = bus->voodoo_fifo_end - bus->voodoo_fifo_first;
    return bus->voodoo_fifo_first +
           (bus->voodoo_fifo_read - bus->voodoo_fifo_first + displacement * 4u) % span;
}

static uint32_t fifo_word(const VegasBus *bus, unsigned displacement)
{
    const unsigned address = fifo_address(bus, displacement) / 2u;
    return bus->voodoo_framebuffer[address] |
           ((uint32_t)bus->voodoo_framebuffer[address + 1] << 16);
}

static void fifo_find_ready(VegasBus *bus)
{
    const unsigned words = (bus->voodoo_fifo_end - bus->voodoo_fifo_first) / 4u;
    while (bus->voodoo_fifo_ready < words) {
        const unsigned address = fifo_address(bus, bus->voodoo_fifo_ready);
        if (!bus->voodoo_fifo_valid[(address - bus->voodoo_fifo_first) / 4u]) break;
        ++bus->voodoo_fifo_ready;
    }
}

static unsigned register_mask_words(uint32_t mask)
{
    unsigned count = 0;
    for (; mask; mask &= mask - 1u) ++count;
    return count;
}

static bool fifo_register_packet(VegasBus *bus, uint32_t header)
{
    const unsigned type = header & 7u;
    const unsigned first = (header >> 3) & 4095u;
    if (type == 1) {
        const unsigned stride = (header >> 15) & 1u;
        const unsigned count = header >> 16;
        for (unsigned i = 0; i < count; ++i) {
            if (!write_idle_voodoo_register(bus, (first + i * stride) * 4u, fifo_word(bus, i + 1u)))
                return false;
        }
    } else {
        const uint32_t mask = type == 2 ? header >> 3 : (header >> 15) & 0x3fffu;
        unsigned word = 1;
        for (unsigned i = 0; i < 29; ++i) {
            if (!(mask & (1u << i))) continue;
            const unsigned reg = type == 2 ? 0x2c0u + i * 4u : (first + i) * 4u;
            if (!write_idle_voodoo_register(bus, reg, fifo_word(bus, word++))) return false;
        }
    }
    return true;
}

static bool fifo_memory_packet(VegasBus *bus, uint32_t header, unsigned count)
{
    const unsigned space = header >> 30;
    unsigned target = fifo_word(bus, 1);
    if ((header & 0x3fc00000u) || (target & 3u) || space == 1) return false;
    for (unsigned i = 0; i < count; ++i, target += 4) {
        uint64_t data = fifo_word(bus, i + 2u);
        if (space == 0) {
            if (target >= V2_FRAME_WORDS * 2u) return false;
            if (target >= bus->voodoo_fifo_first && target < bus->voodoo_fifo_end) return false;
            bus->voodoo_framebuffer[target / 2u] = (uint16_t)data;
            bus->voodoo_framebuffer[target / 2u + 1] = (uint16_t)(data >> 16);
        } else if (space == 2) {
            if (target >= 0x400000u || !voodoo_lfb(bus, 0x400000u + target, 4, true, &data))
                return false;
        } else if (target >= 0x800000u ||
                   !write_idle_voodoo_register(bus, 0x800000u + target, (uint32_t)data)) {
            return false;
        }
    }
    return true;
}

static bool fifo_triangle_packet(VegasBus *bus, unsigned length)
{
    uint32_t words[WAR_TYPE3_MAX_WORDS];
    if (length > WAR_TYPE3_MAX_WORDS) return false;
    for (unsigned i = 0; i < length; ++i) words[i] = fifo_word(bus, i);
    WarPacket3 packet;
    if (!war_packet3_decode(words, length, &packet) ||
        (packet.command == 2 && !bus->voodoo_setup_count)) return false;
    const unsigned stride = voodoo_row_pixels(bus), plane = voodoo_buffer_words(bus);
    if (!stride || !plane || plane >= V2_FRAME_WORDS || !voodoo_double_buffered(bus) ||
        ((bus->voodoo_fbi_draw[0x110 / 4] >> 14) & 3u) > 1 ||
        !ensure_voodoo_framebuffer(bus) || !ensure_voodoo_renderer(bus)) return false;
    if (bus->voodoo_packet_audit) bus->voodoo_packet_audit(bus, words, length);
    bus->voodoo_fbi_draw[0x260 / 4] = packet.mode;
    if (!war_voodoo_layout(bus->voodoo_renderer, bus->voodoo_framebuffer, V2_FRAME_WORDS,
                      stride, plane, bus->voodoo_front, voodoo_fbi_value(bus, 3))) return false;
    for (unsigned i = 0; i < packet.count; ++i) {
        if ((packet.command == 1 && !i) || (!packet.command && i % 3 == 0)) {
            bus->voodoo_setup_count = 1;
            bus->voodoo_setup_vertex[0] = bus->voodoo_setup_vertex[1] =
                bus->voodoo_setup_vertex[2] = packet.vertex[i];
        } else {
            if (!(packet.mode & (1u << 16))) bus->voodoo_setup_vertex[0] = bus->voodoo_setup_vertex[1];
            bus->voodoo_setup_vertex[1] = bus->voodoo_setup_vertex[2];
            bus->voodoo_setup_vertex[2] = packet.vertex[i];
            bus->voodoo_setup_count = bus->voodoo_setup_count == 4 ? 3 : bus->voodoo_setup_count + 1;
            if (bus->voodoo_setup_count >= 3 &&
                !war_voodoo_setup_triangle(bus->voodoo_renderer, bus->voodoo_setup_vertex,
                                           packet.mode, bus->voodoo_setup_count)) return false;
        }
    }
    ++bus->voodoo_type3_packets;
    if (bus->voodoo_packet_complete) bus->voodoo_packet_complete(bus);
    return true;
}

static void voodoo_fifo_drain(VegasBus *bus)
{
    while (bus->voodoo_fifo_ready && !bus->voodoo_fifo_failed &&
           !bus->voodoo_swap_waiting && !bus->voodoo_busy_steps) {
        const uint32_t header = fifo_word(bus, 0);
        if (bus->voodoo_fifo_source) {
            const unsigned index=(bus->voodoo_fifo_read-bus->voodoo_fifo_first)/4u;
            bus->voodoo_packet_pc=bus->voodoo_fifo_source[index].pc;
            bus->voodoo_packet_ra=bus->voodoo_fifo_source[index].ra;
        }
        /* Read and attribute the real head on every visit. Cache only its
           bounded decoded length while waiting for payload. Changes to the
           head, ring bounds or read pointer invalidate it by exact comparison.
           No FIFO word, interrupt, device step or complete packet is skipped. */
        if(fifo_header_cache_enabled && bus->voodoo_fifo_cached_length &&
           bus->voodoo_fifo_cached_read==bus->voodoo_fifo_read &&
           bus->voodoo_fifo_cached_first==bus->voodoo_fifo_first &&
           bus->voodoo_fifo_cached_end==bus->voodoo_fifo_end &&
           bus->voodoo_fifo_cached_header==header &&
           bus->voodoo_fifo_ready<bus->voodoo_fifo_cached_length)return;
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
        if (supported && length > bus->voodoo_fifo_ready) {
            if(fifo_header_cache_enabled) {
                bus->voodoo_fifo_cached_read=bus->voodoo_fifo_read;
                bus->voodoo_fifo_cached_first=bus->voodoo_fifo_first;
                bus->voodoo_fifo_cached_end=bus->voodoo_fifo_end;
                bus->voodoo_fifo_cached_header=header;
                bus->voodoo_fifo_cached_length=length;
            }
            return;
        }
        bus->voodoo_fifo_cached_length=0;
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

static bool voodoo_fifo_write(VegasBus *bus, unsigned aperture, uint32_t value)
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
    voodoo_fifo_drain(bus);
    return !bus->voodoo_fifo_failed;
}

static void smc_reset(VegasBus *bus)
{
    static const uint16_t reset[4][7] = {
        {0, 0x4000, 0, 0, 0x1212, 0x3300, 0},
        {0x0030, 0x1866, 0, 0, 0, 0, 0x0100},
        {0, 0x8000, 0x8080, 0, 0, 0, 4},
        {0, 0, 0, 0, 0x3030, 0x3345, 0x331f}
    };
    lan_attach();
    memcpy(bus->smc_registers, reset, sizeof reset);
    bus->smc_bank = 0;
    bus->smc_tx_steps = 0;
    bus->smc_tx_complete = false;
    bus->smc_initialized = true;
}

static bool smc_data(VegasBus *bus, bool write, uint64_t *value)
{
    uint16_t *bank = bus->smc_registers[2];
    const unsigned pointer = bank[3], position = pointer & 0x7ffu;
    const bool rx=(pointer&0x8000u)!=0 || (lan_slots && (bank[1]&0xffu)==1u);
    if ((rx ? (!lan_slots || write || (bank[2]&0x8000u)) : (bank[1]&0x80ffu)!=0) ||
        position + 1 >= sizeof bus->smc_tx_packet ||
        write == ((pointer & 0x2000u) != 0))
        return false;

    uint8_t *data = (rx ? lan_rx : bus->smc_tx_packet)+position;
    if (write) {
        data[0] = (uint8_t)*value;
        data[1] = (uint8_t)(*value >> 8);
    } else {
        *value = data[0] | (unsigned)data[1] << 8;
    }
    if (pointer & 0x4000u)
        bank[3] = (uint16_t)((pointer & ~0x7ffu) | ((position + 2u) & 0x7ffu));
    return true;
}

static bool smc_access(VegasBus *bus, unsigned word, bool write, uint64_t *value)
{
    if (!bus->smc_initialized) smc_reset(bus);
    if (word == 7) {
        if (write) bus->smc_bank = (uint8_t)*value & 7u;
        else *value = 0x3330u | bus->smc_bank;
        return true;
    }
    const unsigned bank = bus->smc_bank;
    if (bank >= 4) return false;
    if (bank == 2 && (word == 4 || word == 5)) return smc_data(bus, write, value);
    uint16_t *reg = &bus->smc_registers[bank][word];
    if (!write) {
        *value = *reg;
        if (bank == 2 && word == 1) bus->smc_registers[2][6] &= ~8u;
        return true;
    }
    if (bank == 0 && word == 0 && (*value & 1u) && (bus->smc_registers[0][1] & 0x0630u)) {
        bus->smc_registers[0][1] &= ~0x0630u;
        bus->smc_registers[2][6] &= ~0x20u;
    }
    if (bank == 1 && word == 6 && (*reg & 0x80u) && !(*value & 0x80u))
        bus->smc_registers[2][6] &= ~0x20u;
    if (bank == 0 && word == 2 && (*value & 0x8000u)) {
        smc_reset(bus);
        return true;
    }
    if (bank == 2 && word == 0) {
        const unsigned command = (unsigned)*value & 0xf0u;
        uint16_t *regs = bus->smc_registers[2];
        switch (command) {
        case 0:
            return true;
        case 0x20:
            if (!(regs[1] & 0x8000u)) return false;
            regs[1] &= 0xffu;
            regs[6] |= 8u;
            memset(bus->smc_tx_packet, 0, sizeof bus->smc_tx_packet);
            return true;
        case 0x40:
            regs[1] = 0x8000u;
            regs[3] = 0;
            /* Fall through to the common transmit FIFO reset. */
            /* fall through */
        case 0xe0:
            bus->smc_tx_steps = 0;
            bus->smc_tx_complete = false;
            regs[2] = 0x8080u;
            regs[6] = (uint16_t)((regs[6] & 0xff00u) | 4u);
            return true;
        case 0x60:
        case 0x80:
            if (!lan_slots) return false;
            regs[2]=(regs[2]&0xffu)|0x8000u;
            regs[6]&=~1u;
            return true;
        case 0x70:
            bus->smc_tx_complete = false;
            regs[2] |= 0x80u;
            regs[6] &= ~2u;
            return true;
        case 0xa0:
            if (lan_slots && (regs[1]&0xffu)==1u) {
                regs[1]&=0xff00u;
                return true;
            }
            if ((regs[1] & 0xffu) != 0 || bus->smc_tx_steps) return false;
            regs[1] |= 0x8000u;
            return true;
        case 0xc0: {
            const unsigned tcr = bus->smc_registers[0][0];
            if (!(tcr & 1u)) return true;
            if ((tcr & 0x2002u) || (regs[1] & 0x80ffu) ||
                bus->smc_tx_steps || bus->smc_tx_complete) return false;
            const uint8_t *packet = bus->smc_tx_packet;
            const unsigned length = (packet[2] | (unsigned)packet[3] << 8) & 0x7ffu;
            if (length < 6 || length > sizeof bus->smc_tx_packet) return false;
            regs[6] &= ~4u;
            /* 10 us queue delay plus 10 Mbit/s serialization on a 250 MHz CPU. */
            bus->smc_tx_steps = 2500u + 200u * length;
            return true;
        }
        default:
            return false;
        }
    }
    if (bank == 2 && word == 6) {
        if (*reg & *value & 2u) {
            bus->smc_tx_complete = false;
            bus->smc_registers[2][2] |= 0x80u;
        }
        *reg = (uint16_t)((*value & 0x7f00u) | ((*reg & 0xffu) & ~(*value & 0x56u)));
        return true;
    }
    static const uint16_t masks[4][7] = {
        {0xbd87, 0, 0xc307, 0, 0, 0x00ff, 0},
        {0xffff, 0xfffe, 0xffff, 0xffff, 0xffff, 0xffff, 0x68e7},
        {0, 0x00ff, 0, 0xf7ff, 0, 0, 0},
        {0xffff, 0xffff, 0xffff, 0xffff, 0x0f0f, 0, 0x009f}
    };
    const uint16_t mask = masks[bank][word];
    *reg = (uint16_t)((*reg & ~mask) | (*value & mask));
    return true;
}

#include "fifo_read747.h"
static bool fifo_read_used747;
bool war_fifo_read_used747(void) { return fifo_read_used747; }

bool vegas_read_mmio(VegasBus *bus, uint32_t address, unsigned width, uint64_t *value)
{
    if (fifo_read747(bus,address,width,value)) { fifo_read_used747=true; return true; }
    unsigned index;
    uint32_t offset;
    if ((width == 1 || width == 2 || width == 4) &&
        chip_offset(bus, NILE_CS3, address, &offset) && offset == 0) {
        *value = bus->adc_sample;
        bus->adc_irq_pending = false;
        return true;
    }
    if (width == 2 && chip_offset(bus, NILE_CS7, address, &offset) &&
        offset >= 0x1000u && offset < 0x1010u)
        return smc_access(bus, (offset - 0x1000u) / 2u, false, value);
    if (width == 1 && chip_offset(bus, NILE_CS4, address, &offset) && offset < 0x8000) {
        if (offset >= 0x7ff1 && (offset < 0x7ff7 || offset > 0x7ff9)) return false;
        *value = bus->timekeeper[offset];
        if (offset == 0x7ff9 && !(bus->timekeeper[0x7ff8] & 0xc0u)) {
            *value = (bus->timekeeper[offset] & 0x80u) |
                     ((bus->timekeeper_seconds / 10u) << 4) | (bus->timekeeper_seconds % 10u);
        }
        if (offset == 0x7ff0) {
            bus->timekeeper[offset] &= 0x3f;
            bus->timekeeper_irq_pending = false;
        }
        return true;
    }
    if (cpu_io_index(bus, address, width, &index)) {
        *value = bus->cpu_io[index];
        if (index == 2) {
            *value &= 0xfcu;
            if (bus->cpu_io[1] & 1u) {
                *value |= PLD_READY;
                if (fpga_done(bus)) {
                    *value |= PLD_DONE;
                }
            }
        }
        return true;
    }
    if (width == 8 && (address == NILE_BASE + 0xb8 || address == NILE_BASE + 0xe0 ||
                       address == NILE_BASE + 0xf0 || address == NILE_BASE + 0xf8)) {
        index = (address - NILE_BASE) / 4;
        *value = bus->nile[index] | ((uint64_t)bus->nile[index + 1] << 32);
        return true;
    }
    if (pci_io_address(bus, address, &offset)) return war_ide_port(&bus->ide, offset, width, false, value);
    if ((width == 2 || width == 4) && voodoo_register_offset(bus, address, &offset)) {
        if (offset >= 0x400000 && offset < 0x800000) {
            return voodoo_lfb(bus, offset, width, false, value);
        }
        if (width != 4) return false;
        return read_idle_voodoo_register(bus, offset, value);
    }
    if (width == 4 && !(address & 3u) && pci_config_slot(bus, address, &index)) {
        return read_pci_config(bus, index, address & 0xffu, value);
    }
    if (width == 4 && address >= NILE_BASE && address < NILE_PCI) {
        switch (address - NILE_BASE) {
        case 0x10: case 0x88: case 0x8c: case 0xe4: case 0xf0: case 0xf8: case 0x110: case 0x1e0: case 0x1e4: case 0x1f0: case 0x1f4:
            *value = bus->nile[(address - NILE_BASE) / 4];
            return true;
        case 0x90: case 0x94: case 0x98:
            *value = nile_interrupt_status(bus, (address - NILE_BASE - 0x90) / 4);
            return true;
        case 0x1e8:
            *value = bus->measurement_ticks;
            return true;
        case 0x1f8:
            *value = bus->watchdog_ticks;
            return true;
        }
    }
    if (width == 1 && sio_active(bus) && chip_offset(bus, NILE_CS2, address, &offset)) {
        switch (offset) {
        case 0x1000: *value = bus->sio_irq_enable; return true;
        case 0x2000: *value = sio_irq_status(bus) & bus->sio_irq_enable; return true;
        case 0x3000: *value = sio_irq_status(bus); return true;
        case 0x4000: *value = bus->sio_led; return true;
        }
    }
    if (width == 1 && at_chip_base(bus, NILE_CS2, address) && sio_active(bus)) {
        /* The Vegas reference enables SIO on the first reset-control read.
           At this boundary configuration is complete and CS2 is back in I/O mode. */
        bus->cpu_io[3] |= 1;
        *value = bus->sio_reset;
        return true;
    }
    if (ioasic_index(bus, address, width, &index)) {
        if (index == 0) {
            /* Slot zero is the PIC ready signature before the MACE shuffle
               and interrupt control afterward. */
            *value = bus->ioasic_unlocked ? bus->ioasic_interrupt_control : 0x2001;
            return true;
        }
        if (index == 1 && bus->ioasic_unlocked) {
            *value = ioasic_irq_status(bus);
            return true;
        }
        if (index == 2 && bus->ioasic_unlocked) {
            if (bus->pic_ready_reads) {
                --bus->pic_ready_reads;
                *value = 0x100u | bus->pic_latch;
            } else {
                *value = bus->pic_serial_pending ? 0xffu : 0;
            }
            return true;
        }
        if (index == 7 && bus->ioasic_unlocked) {
            *value = bus->ioasic_coin;
            return true;
        }
        if (index >= 12 && index <= 14 && bus->ioasic_unlocked) {
            /* Mace slots route IN1, IN2, SYSTEM. Zero-initialized pressed
               masks keep every switch released until a validated sample. */
            *value = index == 12 ? (uint16_t)~bus->cabinet_player1_pressed :
                     index == 14 ? (uint16_t)~bus->cabinet_system_pressed : UINT16_MAX;
            return true;
        }
        if (index == 15 && bus->ioasic_unlocked) {
            *value = bus->dip_switches;
            return true;
        }
        if (index == 9 && bus->ioasic_unlocked && bus->dcs_firmware) {
            *value = bus->ioasic_sound_control;
            return true;
        }
        if (index == 10 && bus->ioasic_unlocked && bus->dcs_reset_seen &&
            !bus->dcs_reset_asserted) {
            if (bus->dcs_firmware) {
                const unsigned latches = (unsigned)dcs_control_r();
                *value = (((latches >> 4) ^ 0x40u) & 0xc0u) |
                         sound_fifo_status() | (dcs_data2_r() & 0xff00u);
            } else {
                *value = 0x88; /* Input, output and FIFO empty. */
            }
            return true;
        }
        if (index == 11 && bus->ioasic_unlocked && bus->dcs_firmware &&
            !bus->dcs_reset_asserted) {
            *value = dcs_data_r();
            dcs_ack_w(); /* The WAR Vegas configuration enables auto-ACK. */
            return true;
        }
    }
    return false;
}

bool vegas_set_cabinet_input(VegasBus *bus, CabinetInput input)
{
    if (!bus || ((uint16_t)~input.digital & (uint16_t)~WAR_PLAYER1_MASK) ||
        ((uint16_t)~input.system & (uint16_t)~WAR_SYSTEM_MASK)) return false;
    bus->cabinet_player1_pressed = (uint16_t)~input.digital;
    bus->cabinet_system_pressed = (uint16_t)~input.system;
    bus->adc_inputs[0] = input.x;
    bus->adc_inputs[1] = input.y;
    return true;
}

static bool nile_boot_pair(unsigned offset)
{
    switch (offset) {
    case 0x000: case 0x008: case 0x010: case 0x018: case 0x020: case 0x028:
    case 0x030: case 0x038: case 0x040: case 0x060: case 0x068: case 0x080:
    case 0x088: case 0x098: case 0x0a0: case 0x0a8: case 0x0c0: case 0x0c8:
    case 0x0e0: case 0x0e8: case 0x0f0: case 0x0f8: case 0x100: case 0x110: case 0x118:
    case 0x120: case 0x128: case 0x130: case 0x138: case 0x140: case 0x150:
    case 0x0b8: case 0x1c0:
        return true;
    default:
        return false;
    }
}

static bool write_nile(VegasBus *bus, unsigned offset, unsigned width, uint64_t value)
{
    if (width == 4 && offset >= 0x1e0 && offset <= 0x1e8 && !(offset & 3u)) {
        if (offset == 0x1e4 && value > 1u) return false;
        bus->nile[offset / 4] = (uint32_t)value;
        if (offset == 0x1e8) bus->measurement_ticks = (uint32_t)value;
        return true;
    }
    if (width == 4 && offset >= 0x1f0 && offset <= 0x1f8 && !(offset & 3u)) {
        if (offset == 0x1f4 && value > 1u) {
            return false; /* Cascade input clock is outside the observed path. */
        }
        bus->nile[offset / 4] = (uint32_t)value;
        if (offset == 0x1f8) bus->watchdog_ticks = (uint32_t)value;
        return true;
    }
    if ((width != 4 && width != 8) || offset % width || !nile_boot_pair(offset & ~7u)) {
        return false;
    }
    if (offset == 0x80 && (value & 3)) {
        return false; /* CPU or system reset needs a complete machine model. */
    }
    if (offset / 4 == NILE_INT_CLEAR) {
        bus->nile_pending &= ~((uint32_t)value & ~0x0f00u);
    }
    bus->nile[offset / 4] = (uint32_t)value;
    if (width == 8) {
        bus->nile[offset / 4 + 1] = (uint32_t)(value >> 32);
    }
    return true;
}

static bool write_pci_host(VegasBus *bus, unsigned offset, unsigned width, uint64_t value)
{
    if (width != 8 || offset % 8 ||
        (offset != 0 && offset != 8 && (offset < 0x10 || offset > 0x78))) {
        return false;
    }
    if (offset == 0) {
        /* The ID dword is read-only. The next dword holds PCI Command/Status. */
        bus->pci[1] = (uint32_t)(value >> 32) & 0x07ff;
        return true;
    }
    if (offset != 8) {
        bus->pci[offset / 4] = (uint32_t)value;
    }
    if (offset != 0x18 && offset != 0x20) {
        /* The four-dword SDRAM range only latches dwords 0 and 2. */
        bus->pci[offset / 4 + 1] = (uint32_t)(value >> 32);
    }
    return true;
}

/* Second-generation serial PIC, command 1 (request) and 0 (shift).
   Referenced against midwayic.cpp and Vegas's WAR configuration. */
static uint8_t pic_serial_byte(unsigned index)
{
    /* Virtual board 337123456, reference manufacturing date 1999-12-11.
       Use zero for the two encoding salts to keep the diagnostic reproducible. */
    /* Each linked cabinet needs a distinct virtual board number. */
    const char *role=getenv("WAR_LAN_ROLE");
    const unsigned last=role && !strcmp(role,"join") ? 7u : 6u;
    const unsigned date = 372u * 19u + 31u * 11u + 11u;
    const uint32_t fields[] = {
        (3u * 10u + 1u * 100u) * 0x245u + 0x3d74u,
        (4u + last * 10u + 3u * 100u + 7u * 10000u) * 0x107fu + 0x71e259u,
        (2u + 5u * 10u + 3u * 100u) * 0x1bcdu + 0x1f3f0u
    };
    if (index < 3) return fields[0] >> (8 * index);
    if (index < 7) return fields[1] >> (8 * (index - 3));
    if (index < 10) return fields[2] >> (8 * (index - 7));
    if (index == 10) return date >> 8;
    if (index == 11) return (uint8_t)date;
    return 0;
}

static bool pic_command(VegasBus *bus, uint16_t data)
{
    const unsigned nibble = data & 15u;
    if ((data & 0x10u) && nibble > 1u) return false;
    bus->pic_latch = 0x80u | nibble;
    bus->pic_ready_reads = 4;
    bus->pic_ready_steps = 250000;
    if (!(data & 0x10u)) return true;
    if (bus->pic_serial_pending) {
        bus->pic_latch = pic_serial_byte(bus->pic_serial_offset++);
        if (bus->pic_serial_offset == 16) bus->pic_serial_pending = false;
    } else if (nibble == 1u) {
        bus->pic_serial_offset = 0;
        bus->pic_serial_pending = true;
    }
    return true;
}

static void pic_reset(VegasBus *bus)
{
    bus->pic_latch = bus->pic_ready_reads = bus->pic_serial_offset = 0;
    bus->pic_serial_pending = false;
    bus->pic_ready_steps = 0;
}

static bool write_ioasic(VegasBus *bus, unsigned index, uint16_t data)
{
    if (bus->ioasic_unlocked) {
        if (index == 3) return pic_command(bus, data);
        if (index == 9 && bus->dcs_firmware) {
            const uint16_t previous = bus->ioasic_sound_control;
            bus->ioasic_sound_control = data;
            if (!(data & 4u)) {
                bus->fifo_first = bus->fifo_count = 0;
            }
            if (!bus->dcs_reset_asserted && ((data ^ previous) & 1u)) {
                dcs_reset_w(data & 1u);
            }
            return true;
        }
        if (index == 8 && bus->dcs_firmware && !bus->dcs_reset_asserted &&
            (bus->ioasic_sound_control & 1u)) {
            if (!(dcs_control_r() & 0x800)) {
                return false;
            }
            dcs_data_w(data);
            return true;
        }
        if (index == 11 && bus->dcs_firmware) {
            dcs_ack_w();
            return true;
        }
        if (index == 7) {
            bus->ioasic_coin = data;
            return true;
        }
        if (index == 4) {
            bus->ioasic_uart_control = data;
            return true;
        }
        /* WAR's MACE map puts INTCTL at physical slot zero. */
        if (index == 0) {
            bus->ioasic_interrupt_control = data;
            return true;
        }
        return false;
    }
    switch (index) {
    case 0:
        if (data == 0xe2) {
            bus->ioasic_unlocked = true;
            bus->ioasic_interrupt_control = 0;
        }
        return true;
    case 2:
        ++bus->ioasic_port2_writes;
        return true; /* Input port writes are ignored while locked. */
    case 3:
        ++bus->ioasic_port3_writes;
        return true;
    default:
        return false;
    }
}

bool vegas_write_mmio(VegasBus *bus, uint32_t address, unsigned width, uint64_t value)
{
    unsigned index;
    uint32_t offset;
    if ((width == 2 || width == 4) && sio_active(bus) && (bus->cpu_io[3] & 1u) &&
        chip_offset(bus, NILE_CS2, address, &offset) && offset == 0x7000) {
        timekeeper_feed(bus);
        return true;
    }
    if (width == 1 && sio_active(bus) && (bus->cpu_io[3] & 1u) &&
        chip_offset(bus, NILE_CS2, address, &offset)) {
        if (offset == 0x1000 && !(value & ~0x3fu)) {
            bus->sio_irq_enable = (uint8_t)value;
            return true;
        }
        if (offset == 0x7000) {
            timekeeper_feed(bus);
            return true;
        }
        if (offset == 0x6000) {
            bus->cmos_unlocked = true;
            return true;
        }
        if (offset == 0x4000) {
            bus->sio_led = (uint8_t)value;
            return true;
        }
    }
    if ((width == 1 || width == 2 || width == 4) &&
        chip_offset(bus, NILE_CS3, address, &offset) && offset == 0) {
        /* Vegas latches the selected channel and signals completion.
           At rest WAR's two analog axes and unused channels are centered. */
        bus->adc_sample = bus->adc_inputs[value & 7u];
        if (bus->sio_irq_enable & 2u) bus->adc_irq_pending = true;
        return true;
    }
    if (width == 2 && chip_offset(bus, NILE_CS7, address, &offset) &&
        offset >= 0x1000u && offset < 0x1010u)
        return smc_access(bus, (offset - 0x1000u) / 2u, true, &value);
    if (width == 1 && chip_offset(bus, NILE_CS4, address, &offset) && offset < 0x8000) {
        if (!bus->cmos_unlocked) {
            return true; /* The SIO write-protect gate drops unarmed writes. */
        }
        if (offset >= 0x7ff0 && (offset < 0x7ff7 || offset > 0x7ff9)) return false;
        bus->cmos_unlocked = false;
        if (offset == 0x7ff9) {
            if (!(bus->timekeeper[0x7ff8] & 0x80u))
                value = (value & 0x80u) | (bus->timekeeper[offset] & 0x7fu);
            else {
                const unsigned seconds = (((unsigned)value >> 4) & 7u) * 10u + ((unsigned)value & 15u);
                if (seconds >= 60) return false;
                bus->timekeeper_seconds = seconds;
            }
        }
        bus->timekeeper[offset] = (uint8_t)value;
        if (offset == 0x7ff7) timekeeper_feed(bus);
        return true;
    }
    const uint32_t cs2 = bus->nile[NILE_CS2];
    if (width == 4 && at_chip_base(bus, NILE_CS2, address) &&
        (cs2 & CS2_PROGRAMMING) && (bus->cpu_io[1] & 1u) && !(bus->cpu_io[3] & 1u)) {
        if (bus->fpga_bits == UINT32_MAX) {
            return false;
        }
        const unsigned bit = bus->fpga_bits++ & 7u;
        bus->fpga_byte |= (uint8_t)(((value >> 16) & 1u) << bit);
        if (bit == 7) {
            bus->fpga_hash = (bus->fpga_hash ^ bus->fpga_byte) * UINT64_C(1099511628211);
            bus->fpga_byte = 0;
        }
        return true;
    }
    if (cpu_io_index(bus, address, width, &index)) {
        bus->cpu_io[index] = (uint8_t)value;
        if (index == 0) {
            bus->system_led = (uint8_t)~value;
        } else if (index == 1 && !(value & 1u)) {
            bus->cpu_io[3] &= 0xfe;
            bus->fpga_bits = 0;
            bus->fpga_byte = 0;
            bus->fpga_hash = UINT64_C(14695981039346656037);
            bus->sio_reset = 0;
            bus->ioasic_unlocked = false;
            pic_reset(bus);
            bus->ioasic_interrupt_control = 0;
        }
        return true;
    }
    if (width == 1 && at_chip_base(bus, NILE_CS2, address) && sio_active(bus) &&
        (bus->cpu_io[3] & 1u)) {
        /* Latch the board's reset lines during cold startup. IRQ sources are
           inactive here; expansion to active Ethernet/VBLANK is separate. */
        if (value & 0xe0u) {
            return false;
        }
        bus->sio_reset = (uint8_t)value;
        if (!(value & 8u)) bus->sio_vsync_pending = false;
        if (!(value & 1u)) {
            bus->ioasic_unlocked = false;
            pic_reset(bus);
            bus->ioasic_interrupt_control = 0;
            bus->ioasic_coin = 0;
            bus->dcs_irq = 0x80;
            bus->dcs_reset_asserted = true;
            bus->dcs_reset_seen = true;
            bus->fifo_first = bus->fifo_count = 0;
            if (bus->dcs_firmware) dcs_reset_w(0);
        } else if (bus->dcs_reset_asserted) {
            bus->dcs_reset_asserted = false;
            ++bus->dcs_reset_releases;
            if (bus->dcs_firmware) dcs_reset_w(bus->ioasic_sound_control & 1u);
        }
        return true;
    }
    if ((width == 2 || width == 4) && sio_active(bus) && bus->ioasic_unlocked &&
        bus->dcs_firmware && chip_offset(bus, NILE_CS6, address, &offset) && offset == 0x1000) {
        if (bus->fifo_count >= 512) {
            return false;
        }
        bus->dcs_fifo[(bus->fifo_first + bus->fifo_count++) % 512u] = (uint16_t)value;
        dcs_fifo_notify((int)bus->fifo_count, 512);
        return true;
    }
    if (ioasic_index(bus, address, width, &index)) {
        return write_ioasic(bus, index, (uint16_t)value);
    }
    if (pci_io_address(bus, address, &offset)) return war_ide_port(&bus->ide, offset, width, true, &value);
    if (width == 8 && voodoo_register_offset(bus, address, &offset) &&
        offset >= 0x200000u && offset < 0x400000u && (voodoo_fbi_value(bus, 7) & 0x100u)) {
        const unsigned relative = offset & 0x3fffcu;
        if (relative + 8u > bus->voodoo_fifo_end - bus->voodoo_fifo_first) return false;
        /* Nile's 64-bit store becomes two little-endian PCI data words. */
        return voodoo_fifo_write(bus, offset, (uint32_t)value) &&
               voodoo_fifo_write(bus, offset + 4u, (uint32_t)(value >> 32));
    }
    if ((width == 2 || width == 4) && voodoo_register_offset(bus, address, &offset)) {
        if (offset >= 0x400000 && offset < 0x800000) {
            return voodoo_lfb(bus, offset, width, true, &value);
        }
        if (width != 4) return false;
        if (offset >= 0x200000u && offset < 0x400000u && (voodoo_fbi_value(bus, 7) & 0x100u))
            return voodoo_fifo_write(bus, offset, (uint32_t)value);
        if (offset < 0x4000u && (voodoo_fbi_value(bus, 7) & 0x100u)) {
            const unsigned reg = offset & 0x3ffu;
            /* While CMDFIFO is enabled, FIFO-ordered register writes go
               through packets. Direct status and hardware setup still work. */
            if ((reg >= 8 && reg < 0x1e0u && reg != 0x13cu) ||
                (reg >= 0x300u && reg <= 0x380u)) return true;
        }
        return offset == 0x22c ? write_dac(bus, (uint32_t)value) :
                   write_idle_voodoo_register(bus, offset, (uint32_t)value);
    }
    if (width == 4 && !(address & 3u) && pci_config_slot(bus, address, &index)) {
        return write_pci_config(bus, index, address & 0xffu, (uint32_t)value);
    }
    if (address >= NILE_BASE && address < NILE_PCI) {
        return write_nile(bus, address - NILE_BASE, width, value);
    }
    if (address >= NILE_PCI && address < NILE_PCI + 0x100) {
        return write_pci_host(bus, address - NILE_PCI, width, value);
    }
    return false;
}
