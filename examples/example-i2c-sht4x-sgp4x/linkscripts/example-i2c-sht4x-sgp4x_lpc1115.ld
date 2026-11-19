/*
 * Linker script of the LPC1115 build (CMake, own start-up code of examples/common/lpc11xx).
 * Memory layout as the other examples: flash 0x0 up to 0xF000, RAM 8 KB.
 * Stack reserve as sb_lpc11xx_firmware() of the CMake build of the applications.
 * Sections: common/lpc11xx/lpc11xx_app_sections.ld, found through the library search path (-L in CMakeLists.txt)
 *
 * Copyright (c) 2026 Doumanix <doumanix@gmx.de>
 *
 * Copyright 2008-2013 Code Red Technologies Ltd,
 * Copyright 2013-2026 NXP
 * SPDX-License-Identifier: BSD-3-Clause
 */

MEMORY
{
    /* Define each memory region */
    MFlash64 (rx) : ORIGIN = 0x0, LENGTH = 0xF000
    RamLoc8 (rwx) : ORIGIN = 0x10000000, LENGTH = 0x2000
}

      /* Define a symbol for the top of each memory region */
      __base_MFlash64 = 0x0; /* MFlash64 */
      __base_Flash = 0x0; /* Flash */
      __top_MFlash64 = 0x0 + 0xF000;
      __top_Flash = 0x0 + 0xF000;
      __base_RamLoc8 = 0x10000000; /* RamLoc8 */
      __base_RAM = 0x10000000; /* RAM */
      __top_RamLoc8 = 0x10000000 + 0x2000;
      __top_RAM = 0x10000000 + 0x2000;

/* Stack reserve, _sbrk() keeps the heap below __StackTop - __StackSize. 2 KB as the CMake build of the apps. */
__StackSize = 0x800;

INCLUDE lpc11xx_app_sections.ld
