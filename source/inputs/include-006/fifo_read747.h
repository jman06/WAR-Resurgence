/* The original game's recorded PCI windows; all other configurations fall back. */
#ifndef WAR_FIFO_READ747_H
#define WAR_FIFO_READ747_H
#include "vegas_bus.h"
static inline bool fifo_read747(const VegasBus *bus, uint32_t address,
                                unsigned width, uint64_t *value)
{
    /* ADC accepts offset zero on a 2 MiB aligned base; this is not such an
       address. Other earlier chip handlers reject width4. The recorded IDE
       I/O window covers04000000..041fffff; this address is outside it.
       The128 MiB graphics window maps080001e8 to live BAR08000000+1e8.
       Match complete current registers: never retain a pointer/ready value. */
    if (width != 4 || address != 0x080001e8u ||
        bus->nile[0x68/4] != 0x08000099u || bus->nile[0xf8/4] != 0x080000d6u ||
        bus->nile[0x60/4] != 0x0400009fu || bus->nile[0xf0/4] != 0x04000012u ||
        !(bus->voodoo_command & 2u) || bus->voodoo_bar != 0x08000000u)
        return false;
    *value = bus->voodoo_fifo_read;
    return true;
}
#endif
