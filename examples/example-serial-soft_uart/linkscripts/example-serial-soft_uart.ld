/*
 * Linker script for example-serial-soft_uart (LPC1115/303), MCUXpresso (both configurations) and CMake
 *
 * Defines the memory regions and the stack reserve. The sections (start-up code, heap, checksum of the vectors 0..6,
 * image symbols) are those of the applications: lpc11xx/lpc11xx_app_sections.ld of the library, included below.
 *
 * Copyright 2008-2013 Code Red Technologies Ltd,
 * Copyright 2013-2026 NXP
 * SPDX-License-Identifier: BSD-3-Clause
 * Generated linker script file for LPC1115/303
 * Created from linkscript.ldt by FMCreateLinkLibraries
 * Using Freemarker v2.3.30
 * MCUXpresso IDE v25.6 [Build 136] [2025-06-27] on 19.04.2026, 06:45:09
 */

MEMORY
{
    /* Define each memory region */
    MFlash64 (rx) : ORIGIN = 0x0, LENGTH = 0xf000
    RamLoc8 (rwx) : ORIGIN = 0x10000000, LENGTH = 0x2000
}

      /* Define a symbol for the top of each memory region */
      __base_MFlash64 = 0x0; /* MFlash64 */
      __base_Flash = 0x0; /* Flash */
      __top_MFlash64 = 0x0 + 0xf000; /* 60K bytes */
      __top_Flash = 0x0 + 0xf000; /* 60K bytes */
      __base_RamLoc8 = 0x10000000; /* RamLoc8 */
      __base_RAM = 0x10000000; /* RAM */
      __top_RamLoc8 = 0x10000000 + 0x2000; /* 8K bytes */
      __top_RAM = 0x10000000 + 0x2000; /* 8K bytes */

/* Stack reserve, _sbrk() keeps the heap below __StackLimit.
 * 2 KB: for the call chain of main() and the interrupt handlers, the heap gets the rest of the RAM.
 */
__StackSize = 0x800;

/* Sections of the library. The path is relative to the build directory examples/example-serial-soft_uart/<configuration>
 * (MCUXpresso) and to the directory of this script (CMake passes it with -L); both are three levels below the
 * library root.
 */
INCLUDE ../../../lpc11xx/lpc11xx_app_sections.ld
