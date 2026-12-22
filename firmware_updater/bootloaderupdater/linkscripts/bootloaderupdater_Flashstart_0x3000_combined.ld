/*
 * Linker script of the bootloaderupdater at 0x3000 (LPC1115), CMake and the MCUXpresso configurations
 * "Flashstart 0x3000 ...": memory layout, stack reserve and size check of the embedded bootloader.
 * Sections and symbols are in lpc11xx/lpc11xx_app_sections.ld of the library.
 * bootloaderupdater_Flashstart_0x7000_debug.ld differs in the flash start and the size check only; change both
 * together.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

/* The RAM ends 256 bytes below the end of the on-chip RAM, so the IAP RAM at the top stays free anyway */
MEMORY
{
    flash (rx) : ORIGIN = 0x3000, LENGTH = 0x10000 - 0x3000
    ram (rwx) : ORIGIN = 0x100000D4, LENGTH = 0x1F00 - 0xD4
}
__IapRamSize = 0;

/* 5.5 KB: main() has a 4 KB buffer on the stack, the rest is for its calls and the interrupt handlers */
__StackSize = 0x1600;

/* MCUXpresso resolves the path from the build folder firmware_updater/bootloaderupdater/<configuration>, CMake from
 * the folder of this script (-L); both are three levels below the root of the library. */
INCLUDE ../../../lpc11xx/lpc11xx_app_sections.ld

/* The updater writes the embedded bootloader (incbin_bl_start to incbin_bl_end, src/bootloader_bin.s) below its own
 * start. The MCUXpresso configurations check the size with --defsym=__blu_bootloader_size_check=1; CMake does not,
 * so that the CMake Debug updater links with the Debug bootloader. */
ASSERT(!DEFINED(__blu_bootloader_size_check) || incbin_bl_end - incbin_bl_start <= ORIGIN(flash),
       "Embedded bootloader does not fit below the updater (Debug bootloader with Flashstart 0x3000?)")
