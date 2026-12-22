/*
 *  ram_function.h - Place an inline function of the interrupt path in RAM on the RP2350.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_RAM_FUNCTION_H_
#define SBLIB_RAM_FUNCTION_H_

#include "sblib/platform_detect.h"

/**
 * @def SBLIB_RAM_FUNCTION
 * @brief Places an inline function that the bus interrupt calls in RAM on the RP2350, whichever object emits it.
 * @details The RP2350 memory map (sblib/linker/rp2350/memmap_default.ld) moves the interrupt path to RAM by object
 *          file. An inline function of a header, e.g. a virtual one that is called through the vtable, is emitted in
 *          every object that needs it, and the linker keeps one of these copies, often the one of an application object
 *          in flash. With this attribute every copy goes to the RAM section .time_critical of the Pico SDK (the same as
 *          __not_in_flash("sblib") of pico/platform/sections.h). Without effect on the LPC11xx.
 */
#if defined(SBLIB_PLATFORM_RP2350)
#   define SBLIB_RAM_FUNCTION [[gnu::section(".time_critical.sblib")]]
#else
#   define SBLIB_RAM_FUNCTION
#endif

#endif /* SBLIB_RAM_FUNCTION_H_ */
