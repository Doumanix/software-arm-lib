/*
 * Linker script of the MCUXpresso build configurations "Flashstart 0x3000" (own start-up code,
 * behind the bootloader). Memory layout as before with linkscripts/memory.ldt: flash 0x3000 up to 0xF000,
 * RAM from 0x100000D4, the bootloader copies 0xD4 bytes to the start of the RAM.
 * Stack reserve as sb_lpc11xx_firmware() of the CMake build of the applications.
 * Sections: common/lpc11xx/lpc11xx_app_sections.ld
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
    MFlash64 (rx) : ORIGIN = 0x3000, LENGTH = 0xC000
    RamLoc8 (rwx) : ORIGIN = 0x100000D4, LENGTH = 0x1F2C
}

      /* Define a symbol for the top of each memory region */
      __base_MFlash64 = 0x3000; /* MFlash64 */
      __base_Flash = 0x3000; /* Flash */
      __top_MFlash64 = 0x3000 + 0xC000;
      __top_Flash = 0x3000 + 0xC000;
      __base_RamLoc8 = 0x100000D4; /* RamLoc8 */
      __base_RAM = 0x100000D4; /* RAM */
      __top_RamLoc8 = 0x100000D4 + 0x1F2C;
      __top_RAM = 0x100000D4 + 0x1F2C;

/* Stack reserve, _sbrk() keeps the heap below __StackTop - __StackSize. 2 KB as the CMake build. */
__StackSize = 0x800;

/* Path relative to the build directory examples/example-busmonitor2/<configuration> */
INCLUDE ../../common/lpc11xx/lpc11xx_app_sections.ld
