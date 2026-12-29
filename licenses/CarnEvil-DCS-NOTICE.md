# CarnEvil DCS component

Adapted from CarnEvil commit `2868bcd31868901f177c6d7e2c2166dac0675cdb`. The original CarnEvil build uses the Seattle ADSP-2115 configuration. WAR's changes use the ADSP-2104 internal program/data sizes, 4 MiB of SDRC DRAM, explicit host/DSP mailbox and ACK behavior, and a host-driven 16 MHz DSP schedule.

The inherited BSD-3-Clause headers identify the original authors and the standalone C port's provenance. `LICENSE-CarnEvil` accompanies the imported files. No MAME executable or libraries are needed by the WAR runtime.
