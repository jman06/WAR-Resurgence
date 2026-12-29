#ifndef WAR_VEGAS_BUS_H
#define WAR_VEGAS_BUS_H

#include "vegas_voodoo.h"
#include "war_ide.h"
#include "cabinet_input.h"

#include <stdbool.h>
#include <stdint.h>

enum { VEGAS_RAM_SIZE = 8 * 1024 * 1024 };

/* Derived host cache only; original register values remain authoritative. */
typedef struct {
    unsigned line_pixels, total_lines, sync_line, pixel_hz;
} VoodooTiming;

typedef struct VegasBus {
    uint8_t *ram;
    WarIde ide;
    uint32_t nile[0x200 / 4];
    uint32_t pci[0x100 / 4];
    uint32_t nile_pending;
    uint32_t voodoo_command, voodoo_bar, voodoo_init_enable;
    unsigned voodoo_renderer_threads;
    WarGpuBackend voodoo_backend_requested;
    bool voodoo_gpu_requested,voodoo_renderer_profiling;
    uint32_t voodoo_fbi_init[8];
    VoodooTiming voodoo_timing_cache;
    unsigned voodoo_fbi_written;
    uint32_t voodoo_trex[2][0x400 / 4];
    uint32_t voodoo_fbi_draw[0x300 / 4];
    uint32_t voodoo_clut[33];
    uint64_t voodoo_clut_written_mask;
    uint8_t *voodoo_fifo_valid;
    /* Host-only FIFO word provenance; it does not change guest-visible state. */
    struct WarFifoSource { uint32_t pc, ra, written_value; } *voodoo_fifo_source;
    unsigned voodoo_fifo_first, voodoo_fifo_end, voodoo_fifo_read, voodoo_fifo_ready;
    unsigned voodoo_fifo_wait, voodoo_fifo_packets;
    /* Host-only incomplete-header cache. Original words remain authoritative. */
    unsigned voodoo_fifo_cached_read, voodoo_fifo_cached_first, voodoo_fifo_cached_end;
    uint32_t voodoo_fifo_cached_header;
    unsigned voodoo_fifo_cached_length;
    uint32_t voodoo_fifo_fault;
    bool voodoo_fifo_failed, voodoo_swap_waiting, voodoo_swap_hold, sio_vsync_pending;
    WarSetupVertex voodoo_setup_vertex[3];
    unsigned voodoo_setup_count, voodoo_type3_packets;
    uint32_t voodoo_guest_pc, voodoo_guest_ra, voodoo_packet_pc, voodoo_packet_ra;
    void (*voodoo_packet_audit)(const struct VegasBus *, const uint32_t *, unsigned);
    void (*voodoo_packet_complete)(const struct VegasBus *);
    /* Read-only audit at swap completion, before the next frame can clear aux. */
    void (*voodoo_swap_audit)(const struct VegasBus *);
    uint16_t *voodoo_framebuffer;
    voodoo_state_t *voodoo_renderer;
    uint64_t voodoo_busy_steps;
    uint64_t voodoo_pixel_phase;
    unsigned voodoo_beam_pixel, voodoo_front, voodoo_swaps;
    unsigned voodoo_process_control, voodoo_pci_counter, voodoo_osc_counter, voodoo_pci_phase;
    unsigned voodoo_console_writes;
    uint16_t smc_registers[4][7];
    uint8_t smc_bank;
    bool smc_initialized;
    bool smc_tx_complete;
    uint64_t smc_tx_steps;
    uint8_t smc_tx_packet[1536];
    uint8_t adc_sample, adc_inputs[8];
    bool adc_irq_pending;
    unsigned voodoo_fill_count, voodoo_fill_pixels, voodoo_sgram_fills;
    uint8_t dac_port[8];
    uint8_t dac_params[16][2];
    uint32_t dac_params_written;
    unsigned dac_read_index, dac_write_index;
    unsigned dac_read_byte, dac_write_byte;
    uint8_t dac_result;
    uint64_t watchdog_ticks, measurement_ticks;
    uint64_t timekeeper_watchdog_steps, timekeeper_clock_phase;
    unsigned timekeeper_seconds;
    bool timekeeper_irq_pending, timekeeper_reset_pending;
    unsigned nile_clock_phase;
    uint8_t cpu_io[4];
    uint8_t system_led;
    uint8_t fpga_byte;
    uint32_t fpga_bits;
    uint64_t fpga_hash;
    uint64_t fpga_expected_hash;
    uint32_t fpga_expected_bits;
    bool fpga_stall_done;
    uint8_t sio_reset;
    bool ioasic_unlocked;
    uint8_t pic_latch, pic_ready_reads, pic_serial_offset;
    bool pic_serial_pending;
    uint64_t pic_ready_steps;
    bool dcs_firmware;
    bool dcs_reset_asserted;
    bool dcs_reset_seen;
    unsigned dcs_reset_releases;
    uint32_t ioasic_port2_writes;
    uint32_t ioasic_port3_writes;
    uint16_t ioasic_interrupt_control;
    uint16_t ioasic_uart_control;
    uint16_t dip_switches;
    uint16_t cabinet_player1_pressed, cabinet_system_pressed;
    uint16_t ioasic_coin;
    uint16_t ioasic_sound_control;
    uint8_t sio_irq_enable;
    uint8_t sio_led;
    uint8_t dcs_irq;
    uint16_t dcs_fifo[512];
    unsigned fifo_first, fifo_count;
    bool cmos_unlocked;
    uint8_t timekeeper[0x8000];
} VegasBus;

const uint16_t *vegas_front_buffer(const VegasBus *bus, unsigned *width,
                                   unsigned *height, unsigned *stride);
void vegas_release(VegasBus *bus);
void vegas_advance(VegasBus *bus, uint64_t cpu_steps);
/* Process-owned, default-off arithmetic experiment; all device events are preserved. */
void vegas_set_zero_pixel_fast(bool enabled);
void vegas_set_fifo_header_cache(bool enabled);
uint32_t vegas_irq_pins(const VegasBus *bus);
void vegas_attach_dcs(VegasBus *bus);
/* Host-only selection. Unavailable hardware uses software; an original queue
   failure is returned explicitly. No guest registers or clocks are changed. */
bool vegas_select_renderer_backend(VegasBus *bus,WarRendererTarget target);
bool vegas_select_renderer(VegasBus *bus,bool hardware);
bool vegas_set_cabinet_input(VegasBus *bus, CabinetInput input);
bool vegas_ram_offset(const VegasBus *bus, uint32_t address, unsigned width, uint32_t *offset);
bool vegas_read_mmio(VegasBus *bus, uint32_t address, unsigned width, uint64_t *value);
bool vegas_write_mmio(VegasBus *bus, uint32_t address, unsigned width, uint64_t value);

#endif
