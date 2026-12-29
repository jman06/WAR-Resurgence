#ifndef WAR_IDE_H
#define WAR_IDE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    FILE *image;
    uint32_t sectors;
    uint32_t bar[5];
    uint16_t pci_command;
    uint8_t config[0x20];
    uint8_t feature, error, count, address[3], device, status, control, active_command;
    uint8_t bm_command, bm_status;
    uint32_t prd_address, lba;
    unsigned pending, cursor, delay;
    uint8_t sector[512];
    uint64_t sectors_read, dma_reads, last_dma_fnv;
    unsigned last_dma_count;
    uint32_t last_lba;
    bool initialized, irq, resetting;
} WarIde;

bool war_ide_attach(WarIde *ide, const char *path);
void war_ide_close(WarIde *ide);
void war_ide_advance(WarIde *ide, uint64_t ticks, uint8_t *ram, unsigned ram_size);
bool war_ide_irq(const WarIde *ide);
bool war_ide_cfg_read(WarIde *ide, unsigned reg, uint64_t *value);
bool war_ide_cfg_write(WarIde *ide, unsigned reg, uint32_t value);
bool war_ide_port(WarIde *ide, uint32_t port, unsigned width, bool write, uint64_t *value);

#endif
