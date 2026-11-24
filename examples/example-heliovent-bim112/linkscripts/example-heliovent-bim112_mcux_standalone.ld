/*
 * Linker script of the MCUXpresso build configurations (own start-up code).
 * Memory layout: flash 0x0 up to 0xE900 (MemMapper from 0xE900), RAM 0x10000000 up to 0x10002000 (8 KB).
 * Stack reserve as sb_lpc11xx_firmware() of the CMake build of the applications.
 * Sections: lpc11xx/lpc11xx_app_sections.ld of the library
 *
 * Copyright 2008-2013 Code Red Technologies Ltd,
 * Copyright 2013-2026 NXP
 * SPDX-License-Identifier: BSD-3-Clause
 */

MEMORY
{
    /* Define each memory region */
    MFlash64 (rx) : ORIGIN = 0x0, LENGTH = 0xE900
    RamLoc8 (rwx) : ORIGIN = 0x10000000, LENGTH = 0x2000
}

      /* Define a symbol for the top of each memory region */
      __base_MFlash64 = 0x0; /* MFlash64 */
      __base_Flash = 0x0; /* Flash */
      __top_MFlash64 = 0x0 + 0xE900;
      __top_Flash = 0x0 + 0xE900;
      __base_RamLoc8 = 0x10000000; /* RamLoc8 */
      __base_RAM = 0x10000000; /* RAM */
      __top_RamLoc8 = 0x10000000 + 0x2000;
      __top_RAM = 0x10000000 + 0x2000;

/* Stack reserve, _sbrk() keeps the heap below __StackTop - __StackSize. 2 KB as the CMake build. */
__StackSize = 0x800;

/* Path relative to the build directory examples/example-heliovent-bim112/<configuration> */
INCLUDE ../../../lpc11xx/lpc11xx_app_sections.ld
