#include "war_ide.h"

#include <stdlib.h>
#include <string.h>

enum {
    ATA_ERR = 1, ATA_DRQ = 8, ATA_DSC = 0x10, ATA_DRDY = 0x40, ATA_BUSY = 0x80,
    ATA_ABRT = 4, ATA_IDNF = 0x10, ATA_UNC = 0x40,
    ATA_READY = ATA_DRDY | ATA_DSC,
    BM_ACTIVE = 1, BM_ERROR = 2, BM_IRQ = 4, BM_PRESENT = 0x20,
    ATA_SECTOR_BYTES = 512, ATA_MAX_SECTORS = 256,
    ATA_CMD_TICKS = 5000, ATA_INTERSECTOR_TICKS = 250
};

static void reset_task_file(WarIde *ide)
{
    ide->error = ide->count = ide->address[0] = 1;
    ide->address[1] = ide->address[2] = 0;
    ide->device = 0xa0;
    ide->status = ide->image ? ATA_READY : 0;
    ide->active_command = 0;
    ide->pending = ide->delay = ide->cursor = 0;
    ide->bm_status &= (uint8_t)~(BM_ACTIVE | BM_IRQ | BM_ERROR);
    ide->irq = false;
}

static void initialize(WarIde *ide)
{
    if (ide->initialized) return;
    ide->initialized = true;
    ide->bar[0] = 0x1f1;
    ide->bar[1] = 0x3f5;
    ide->bar[2] = 0x171;
    ide->bar[3] = 0x375;
    ide->bar[4] = 1;
    reset_task_file(ide);
}

#if defined(_WIN32)
#define disk_seek _fseeki64
#define disk_tell _ftelli64
#else
#define disk_seek fseek
#define disk_tell ftell
#endif

bool war_ide_attach(WarIde *ide, const char *path)
{
    FILE *image = fopen(path, "rb");
    if (!image) return false;
    if (disk_seek(image, 0, SEEK_END)) {
        fclose(image);
        return false;
    }
    const int64_t length = disk_tell(image);
    if (length <= 0 || length % ATA_SECTOR_BYTES ||
        length / ATA_SECTOR_BYTES > 0x10000000) {
        fclose(image);
        return false;
    }
    war_ide_close(ide);
    initialize(ide);
    ide->image = image;
    ide->sectors = (uint32_t)(length / ATA_SECTOR_BYTES);
    reset_task_file(ide);
    return true;
}

void war_ide_close(WarIde *ide)
{
    if (ide->image) fclose(ide->image);
    ide->image = NULL;
}

bool war_ide_irq(const WarIde *ide)
{
    return ide->irq && !(ide->control & 2u);
}

bool war_ide_cfg_read(WarIde *ide, unsigned reg, uint64_t *value)
{
    initialize(ide);
    switch (reg) {
    case 0: *value = 0x06461095u; return true;
    case 4: *value = ide->pci_command; return true;
    case 8: *value = 0x01018f03u; return true;
    case 0x0c: *value = 0; return true;
    case 0x10: case 0x14: case 0x18: case 0x1c: case 0x20:
        *value = ide->bar[(reg - 0x10) / 4];
        return true;
    case 0x2c: *value = 0; return true;
    case 0x3c: *value = 0x100; return true;
    default:
        if (reg < 0x40 || reg > 0x5c) return false;
        *value = 0;
        for (unsigned lane = 0; lane < 4; ++lane)
            *value |= (uint32_t)ide->config[reg - 0x40 + lane] << (8 * lane);
        if (reg == 0x50 && war_ide_irq(ide)) *value |= 4u;
        return true;
    }
}

bool war_ide_cfg_write(WarIde *ide, unsigned reg, uint32_t value)
{
    initialize(ide);
    if (reg == 4) {
        ide->pci_command = (uint16_t)(value & 0x145u);
        return true;
    }
    /* The class and revision are read-only. Native-mode operation is the
       only mode wired into this model, so reject a requested mode switch. */
    if (reg == 8) return (value & 0x500u) == 0x500u;
    if (reg >= 0x10 && reg <= 0x20) {
        static const uint32_t mask[5] = {~7u, ~3u, ~7u, ~3u, ~15u};
        const unsigned index = (reg - 0x10) / 4;
        ide->bar[index] = (value & mask[index]) | 1u;
        return true;
    }
    if (reg >= 0x40 && reg <= 0x5c) {
        for (unsigned lane = 0; lane < 4; ++lane)
            ide->config[reg - 0x40 + lane] = (uint8_t)(value >> (8 * lane));
        if (reg == 0x50) {
            /* CFR channel-zero interrupt status is driven by the ATA IRQ. */
            ide->config[0x10] &= ~4u;
            if (value & 4u) ide->irq = false;
        }
        return true;
    }
    /* Line/cache timing registers have no effect on this synchronous PCI model. */
    return reg == 0x0c || reg == 0x3c;
}

static uint32_t from_le32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void identify_word(WarIde *ide, unsigned word, unsigned value)
{
    ide->sector[2 * word] = (uint8_t)value;
    ide->sector[2 * word + 1] = (uint8_t)(value >> 8);
}

static void identify(WarIde *ide)
{
    memset(ide->sector, 0, sizeof ide->sector);
    identify_word(ide, 0, 0x0040);
    identify_word(ide, 1, ide->sectors / (16 * 63));
    identify_word(ide, 3, 16);
    identify_word(ide, 6, 63);
    const char model[] = "WAR-PC READ ONLY ATA DISK";
    for (unsigned i = 0; i < 40; i += 2) {
        const unsigned high = i < sizeof model - 1 ? (unsigned char)model[i] : ' ';
        const unsigned low = i + 1 < sizeof model - 1 ? (unsigned char)model[i + 1] : ' ';
        identify_word(ide, 27 + i / 2, (high << 8) | low);
    }
    identify_word(ide, 49, 0x0300);
    identify_word(ide, 53, 0x0002);
    identify_word(ide, 60, ide->sectors & 0xffffu);
    identify_word(ide, 61, ide->sectors >> 16);
    identify_word(ide, 63, 0x0007);
    identify_word(ide, 64, 0x0003);
    identify_word(ide, 80, 0x0010); /* ATA-4 */
}

static void interrupt(WarIde *ide)
{
    ide->irq = true;
    ide->bm_status |= BM_IRQ;
}

static void fail(WarIde *ide, uint8_t error)
{
    ide->status = ATA_READY | ATA_ERR;
    ide->error = error;
    ide->pending = ide->delay = 0;
    if (ide->active_command == 0xc8 || ide->active_command == 0xc9) {
        ide->bm_status &= (uint8_t)~BM_ACTIVE;
        ide->bm_status |= BM_ERROR;
    }
    interrupt(ide);
}

static bool read_image(WarIde *ide, uint8_t *dest, unsigned count)
{
    if (!ide->image || ide->lba >= ide->sectors || count > ide->sectors - ide->lba)
        return false;
    return disk_seek(ide->image, (int64_t)ide->lba * ATA_SECTOR_BYTES, SEEK_SET) == 0 &&
           fread(dest, ATA_SECTOR_BYTES, count, ide->image) == count;
}

static void complete_sectors(WarIde *ide, unsigned count)
{
    ide->last_lba = ide->lba + count - 1;
    ide->sectors_read += count;
    ide->lba += count;
    ide->pending -= count;
    ide->count = (uint8_t)ide->pending;
    /* The WAR DMA driver verifies a zero residual and the last completed
       address. Keep the private cursor at the next sector. */
    const bool dma = ide->active_command == 0xc8 || ide->active_command == 0xc9;
    const uint32_t lba = dma && !ide->pending ? ide->last_lba : ide->lba;
    if (ide->device & 0x40) {
        ide->address[0] = (uint8_t)lba;
        ide->address[1] = (uint8_t)(lba >> 8);
        ide->address[2] = (uint8_t)(lba >> 16);
        ide->device = (uint8_t)((ide->device & 0xf0u) | ((lba >> 24) & 15u));
    } else {
        const unsigned cyl = lba / (16u * 63u);
        ide->address[0] = (uint8_t)((lba % 63u) + 1u);
        ide->address[1] = (uint8_t)cyl;
        ide->address[2] = (uint8_t)(cyl >> 8);
        ide->device = (uint8_t)((ide->device & 0xf0u) | ((lba / 63u) % 16u));
    }
}

static bool dma_layout(WarIde *ide, uint8_t *ram, unsigned size, const uint8_t *src, uint32_t *table_end)
{
    uint32_t prd = ide->prd_address;
    unsigned remaining = ide->pending * ATA_SECTOR_BYTES;
    /* With even-sized regions, at most total_bytes / 2 entries can contribute. */
    while (remaining) {
        if (size < 8 || prd > size - 8) return false;
        const uint32_t address = from_le32(ram + prd);
        const uint32_t count_flags = from_le32(ram + prd + 4);
        unsigned bytes = count_flags & 0xffffu;
        if (!bytes) bytes = 0x10000;
        if ((address & 1u) || (bytes & 1u) || bytes > remaining || bytes > size ||
            address > size - bytes || (address & 0xffffu) + bytes > 0x10000) return false;
        if (*table_end && address < *table_end && address + bytes > ide->prd_address)
            return false;
        if (src) {
            memcpy(ram + address, src, bytes);
            for (unsigned i = 0; i < bytes; ++i) {
                ide->last_dma_fnv ^= ram[address + i];
                ide->last_dma_fnv *= UINT64_C(1099511628211);
            }
            src += bytes;
        }
        remaining -= bytes;
        if (count_flags & 0x80000000u) {
            *table_end = prd + 8;
            return remaining == 0;
        }
        prd += 8;
    }
    return false;
}

static void transfer_dma(WarIde *ide, uint8_t *ram, unsigned ram_size)
{
    if (!(ide->bm_command & 1u)) return;
    uint32_t table_end = 0;
    if (!(ide->pci_command & 4u) || !(ide->bm_command & 8u) || !ram ||
        !dma_layout(ide, ram, ram_size, NULL, &table_end) ||
        !dma_layout(ide, ram, ram_size, NULL, &table_end)) {
        fail(ide, ATA_ABRT);
        return;
    }
    const unsigned count = ide->pending;
    uint8_t *bytes = malloc(count * ATA_SECTOR_BYTES);
    if (!bytes) {
        fail(ide, ATA_UNC);
        return;
    }
    ide->last_dma_fnv = UINT64_C(14695981039346656037);
    const bool ok = read_image(ide, bytes, count) && dma_layout(ide, ram, ram_size, bytes, &table_end);
    free(bytes);
    if (!ok) {
        fail(ide, ATA_UNC);
        return;
    }
    complete_sectors(ide, count);
    ide->last_dma_count = count;
    ++ide->dma_reads;
    ide->status = ATA_READY;
    ide->bm_status &= (uint8_t)~BM_ACTIVE;
    interrupt(ide);
}

void war_ide_advance(WarIde *ide, uint64_t ticks, uint8_t *ram, unsigned ram_size)
{
    if (!ide->initialized || ide->resetting || !(ide->status & ATA_BUSY)) return;
    if (ticks < ide->delay) {
        ide->delay -= (unsigned)ticks;
        return;
    }
    ide->delay = 0;
    switch (ide->active_command) {
    case 0:
        reset_task_file(ide);
        return;
    case 0xec:
        identify(ide);
        break;
    case 0x20: case 0x21:
        if (!read_image(ide, ide->sector, 1)) {
            fail(ide, ATA_UNC);
            return;
        }
        break;
    case 0xc8: case 0xc9:
        transfer_dma(ide, ram, ram_size);
        return;
    case 0x10: case 0x90: case 0x91: case 0xe7:
        ide->status = ATA_READY;
        if (ide->active_command == 0x90) ide->error = 1;
        interrupt(ide);
        return;
    case 0xef:
        /* Set Features, select a supported PIO or multiword DMA transfer mode. */
        if (ide->feature == 3 && (ide->count == 0 || ide->count == 1 ||
            (ide->count >= 8 && ide->count <= 12) || (ide->count >= 0x20 && ide->count <= 0x22))) {
            ide->status = ATA_READY;
            interrupt(ide);
            return;
        }
        /* fall through */
    default:
        fail(ide, ATA_ABRT);
        return;
    }
    ide->status = ATA_READY | ATA_DRQ;
    ide->cursor = 0;
    interrupt(ide);
}

static void issue(WarIde *ide, uint8_t command)
{
    if (!ide->image || (ide->device & 0x10u) || ide->resetting || (ide->status & ATA_BUSY))
        return;
    ide->irq = false;
    ide->error = 0;
    ide->active_command = command;
    ide->pending = 0;
    ide->status = ATA_BUSY;
    ide->delay = ATA_CMD_TICKS;
    if (command != 0x20 && command != 0x21 && command != 0xc8 && command != 0xc9) return;
    ide->pending = ide->count ? ide->count : ATA_MAX_SECTORS;
    if (ide->device & 0x40) {
        ide->lba = ((uint32_t)(ide->device & 15u) << 24) |
                   ((uint32_t)ide->address[2] << 16) | ((uint32_t)ide->address[1] << 8) | ide->address[0];
    } else {
        unsigned track = ((unsigned)ide->address[2] << 8) | ide->address[1];
        if (!ide->address[0] || ide->address[0] > 63) {
            fail(ide, ATA_IDNF);
            return;
        }
        ide->lba = (track * 16 + (ide->device & 15u)) * 63 + ide->address[0] - 1;
    }
    if (ide->lba >= ide->sectors || ide->pending > ide->sectors - ide->lba)
        fail(ide, ATA_IDNF);
}

static bool task_file(WarIde *ide, unsigned reg, unsigned width, bool write, uint64_t *value)
{
    if (reg == 0) {
        if (width != 2 && width != 4) return false;
        if (write) return true; /* A rejected write command never enters DRQ. */
        if (!(ide->status & ATA_DRQ) || width > ATA_SECTOR_BYTES - ide->cursor) {
            *value = width == 2 ? UINT16_MAX : UINT32_MAX;
            return true;
        }
        *value = 0;
        for (unsigned lane = 0; lane < width; ++lane)
            *value |= (uint32_t)ide->sector[ide->cursor++] << (8 * lane);
        if (ide->cursor == ATA_SECTOR_BYTES) {
            if (ide->pending) complete_sectors(ide, 1);
            ide->status = ide->pending ? ATA_BUSY : ATA_READY;
            ide->delay = ide->pending ? ATA_INTERSECTOR_TICKS : 0;
        }
        return true;
    }
    if (width != 1) return false;
    const uint8_t data = write ? (uint8_t)*value : 0;
    switch (reg) {
    case 1: if (write) ide->feature = data; else *value = ide->error; return true;
    case 2: if (write) ide->count = data; else *value = ide->count; return true;
    case 3: case 4: case 5:
        if (write) ide->address[reg - 3] = data; else *value = ide->address[reg - 3];
        return true;
    case 6: if (write) ide->device = data; else *value = ide->device; return true;
    case 7: case 8:
        if (!write) {
            *value = ide->device & 0x10u ? 0 : ide->status;
            if (reg == 7) ide->irq = false;
        } else if (reg == 7) {
            issue(ide, data);
        } else {
            ide->control = data;
            if (data & 4u) {
                ide->resetting = true;
                ide->irq = false;
                ide->status = ATA_BUSY;
            } else if (ide->resetting) {
                reset_task_file(ide);
                ide->resetting = false;
                ide->status = ATA_BUSY;
                ide->delay = ATA_CMD_TICKS;
            }
        }
        return true;
    }
    return false;
}

static bool bus_master(WarIde *ide, unsigned reg, unsigned width, bool write, uint64_t *value)
{
    if ((reg == 0 && (width == 1 || width == 4)) || (reg == 2 && width == 1)) {
        if (write) {
            const uint8_t data = write ? (uint8_t)*value : 0;
            if (reg == 0) {
                ide->bm_command = data & 9;
                if (data & 1u) ide->bm_status |= BM_ACTIVE;
                else ide->bm_status &= (uint8_t)~BM_ACTIVE;
            } else {
                ide->bm_status &= (uint8_t)~(data & (BM_ERROR | BM_IRQ));
            }
        } else {
            *value = reg == 0 ? ide->bm_command : ide->bm_status | (ide->image ? BM_PRESENT : 0);
            if (reg == 0 && width == 4)
                *value |= (uint32_t)(ide->bm_status | (ide->image ? BM_PRESENT : 0)) << 16;
        }
        return true;
    }
    if (reg == 4 && width == 4) {
        if (write) ide->prd_address = (uint32_t)*value & ~3u;
        else *value = ide->prd_address;
        return true;
    }
    return false;
}

bool war_ide_port(WarIde *ide, uint32_t port, unsigned width, bool write, uint64_t *value)
{
    if (!(ide->pci_command & 1u)) return false;
    const uint32_t task = ide->bar[0] & ~7u, control = (ide->bar[1] & ~3u) + 2u;
    const uint32_t bm = ide->bar[4] & ~15u;
    if (port >= task && port - task < 8) return task_file(ide, port - task, width, write, value);
    if (port == control) return task_file(ide, 8, width, write, value);
    if (bm && port >= bm && port - bm < 8) return bus_master(ide, port - bm, width, write, value);
    return false;
}
