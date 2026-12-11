/*
 * Linker script of the MCUXpresso build configurations with flash start 0x0 (own start-up code).
 * Memory layout and stack reserve as sb_lpc11xx_firmware() in lpc11xx_firmware.cmake.
 * Sections: lpc11xx_app_sections.ld
 *
 * Shared by all MCUXpresso projects. A project names it without a path (-T lpc11xx_mcux_standalone.ld) and adds
 * -L "${workspace_loc:/${ProjName}/src/lpc11xx}" (the linked folder of the project); ld finds this script and
 * the INCLUDE below only through that -L.
 * A project with other values sets them in its .cproject (linker, other options):
 *   --defsym=SB_FLASH_END=<end of the application flash>   (default 0xF000)
 *   --defsym=SB_STACK_SIZE=<stack reserve>                 (default 0x800)
 *
 * Copyright 2008-2013 Code Red Technologies Ltd,
 * Copyright 2013-2026 NXP
 * SPDX-License-Identifier: BSD-3-Clause
 */

PROVIDE(SB_FLASH_END = 0xF000);
PROVIDE(SB_STACK_SIZE = 0x800);

MEMORY
{
    /* Define each memory region */
    MFlash64 (rx) : ORIGIN = 0x0, LENGTH = SB_FLASH_END - 0x0
    RamLoc8 (rwx) : ORIGIN = 0x10000000, LENGTH = 0x2000
}

      /* Define a symbol for the top of each memory region */
      __base_MFlash64 = 0x0; /* MFlash64 */
      __base_Flash = 0x0; /* Flash */
      __top_MFlash64 = SB_FLASH_END;
      __top_Flash = SB_FLASH_END;
      __base_RamLoc8 = 0x10000000; /* RamLoc8 */
      __base_RAM = 0x10000000; /* RAM */
      __top_RamLoc8 = 0x10000000 + 0x2000;
      __top_RAM = 0x10000000 + 0x2000;

/* Stack reserve, _sbrk() keeps the heap below __StackTop - __StackSize */
__StackSize = SB_STACK_SIZE;

INCLUDE lpc11xx_app_sections.ld
