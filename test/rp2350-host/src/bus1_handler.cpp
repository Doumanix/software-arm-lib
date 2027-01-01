/*
 *  bus1_handler.cpp - The interrupt handlers of the timers of bus 1 and bus 2 (sblib/extra_bus.h) for the bus tests of
 *                     bus 0 built with SBLIB_BUS_COUNT 2 and 3 (rp2350_bus_tests_count2_bus0, _count3_bus0): the
 *                     timer emulation refers to them, the cases never begin a further bus, so they are never called.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

extern "C" void TIMER_BUS1_IRQHandler()
{}

#if SBLIB_BUS_COUNT > 2
extern "C" void TIMER_BUS2_IRQHandler()
{}
#endif
