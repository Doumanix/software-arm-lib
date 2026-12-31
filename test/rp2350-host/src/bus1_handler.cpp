/*
 *  bus1_handler.cpp - The interrupt handler of the timer of bus 1 (sblib/extra_bus.h) for the bus tests of bus 0 built
 *                     with SBLIB_BUS_COUNT 2 (rp2350_bus_tests_count2_bus0): the timer emulation refers to it, the
 *                     cases never begin bus 1, so it is never called.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

extern "C" void TIMER_BUS1_IRQHandler()
{}
