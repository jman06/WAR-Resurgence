#ifndef WAR_FIRMWARE_H
#define WAR_FIRMWARE_H

#include <stdbool.h>

/* Reads the known local WAR sound EPROM and initializes one DCS2 instance. */
bool war_dcs_load(const char *path);

#endif
