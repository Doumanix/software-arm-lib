/*
 * Linker script of the MCUXpresso build configurations "Flashstart 0x7000" (own start-up code, behind the bootloader).
 * RAM from 0x100000D4: the bootloader copies the vector table (192 bytes) to the start of the RAM and expects
 * the BootloaderDescriptor (20 bytes) behind it (firmware_updater/bootloader/src/bootloader.cpp, jumpToApplication()).
 * Memory layout and stack reserve as sb_lpc11xx_firmware() in lpc11xx_firmware.cmake.
 * Sections: lpc11xx_app_sections.ld
 *
 * Shared by all MCUXpresso projects. A project names it without a path (-T lpc11xx_mcux_flashstart_0x7000.ld) and adds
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
    MFlash64 (rx) : ORIGIN = 0x7000, LENGTH = SB_FLASH_END - 0x7000
    RamLoc8 (rwx) : ORIGIN = 0x100000D4, LENGTH = 0x1F2C
}

      /* Define a symbol for the top of each memory region */
      __base_MFlash64 = 0x7000; /* MFlash64 */
      __base_Flash = 0x7000; /* Flash */
      __top_MFlash64 = SB_FLASH_END;
      __top_Flash = SB_FLASH_END;
      __base_RamLoc8 = 0x100000D4; /* RamLoc8 */
      __base_RAM = 0x100000D4; /* RAM */
      __top_RamLoc8 = 0x100000D4 + 0x1F2C;
      __top_RAM = 0x100000D4 + 0x1F2C;

/* Stack reserve, _sbrk() keeps the heap below __StackTop - __StackSize */
__StackSize = SB_STACK_SIZE;

INCLUDE lpc11xx_app_sections.ld
