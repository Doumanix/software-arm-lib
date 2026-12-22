/*
 * Linker script of example-serial-soft_uart (LPC1115), CMake and both MCUXpresso configurations: memory layout and
 * stack reserve. Sections and symbols are in lpc11xx/lpc11xx_app_sections.ld of the library.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

/* Flash up to the UserEeprom sector at 0xF000, all of the RAM */
MEMORY
{
    flash (rx) : ORIGIN = 0x0, LENGTH = 0xF000
    ram (rwx) : ORIGIN = 0x10000000, LENGTH = 0x2000
}

/* 2 KB for main() and the interrupt handlers, the heap gets the rest */
__StackSize = 0x800;

/* MCUXpresso resolves the path from the build folder examples/example-serial-soft_uart/<configuration>, CMake from
 * the folder of this script (-L); both are three levels below the root of the library. */
INCLUDE ../../../lpc11xx/lpc11xx_app_sections.ld
