#include "war_firmware.h"
#include "dcs.h"

#include <stdint.h>
#include <stdio.h>

bool war_dcs_load(const char *path)
{
    uint8_t rom[0x8000];
    FILE *source = fopen(path, "rb");
    if (!source) {
        return false;
    }
    const size_t count = fread(rom, 1, sizeof rom, source);
    const bool exact = count == sizeof rom && fgetc(source) == EOF && !ferror(source);
    fclose(source);
    if (!exact) {
        return false;
    }
    uint64_t digest = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < sizeof rom; ++i) {
        digest = (digest ^ rom[i]) * UINT64_C(1099511628211);
    }
    return digest == UINT64_C(0x2ef678c1450a0962) && dcs_init(rom, sizeof rom);
}
