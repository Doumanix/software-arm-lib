/*
 *  test_extra_bus_timer.cpp - Host tests of the constructor of ExtraBusTimer (sblib/extra_bus.h,
 *                             sblib/src/rp2350/bus_extra.cpp) with SBLIB_BUS_COUNT 3: a timer or a pin that already
 *                             belongs to a bus stops with fatalError() (it throws in the tests, main.cpp).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/extra_bus.h"
#include "sblib/io_pin_names.h"

#include <hardware/pio.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint32_t LINE_B_RX = GPIO1;
    constexpr uint32_t LINE_B_TX = GPIO0;
    constexpr uint32_t FREE_RX = GPIO3; // pins of no bus
    constexpr uint32_t FREE_TX = GPIO2;
    constexpr uint32_t OTHER_FREE_RX = GPIO5;
    constexpr uint32_t OTHER_FREE_TX = GPIO4;

    // Bus 1; the timer of bus 2 stays free: only the case tagged [takes] takes it, CTest runs that one in a process of
    // its own (CMakeLists.txt), so the other cases see it free in any order
    ExtraBusTimer timerLineB(TIMER_BUS1, pio0, LINE_B_RX, LINE_B_TX);

} // namespace

TEST_CASE("ExtraBusTimer: the timer of another further bus stops", "[rp2350][extra]")
{
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS1, pio1, FREE_RX, FREE_TX));
}

TEST_CASE("ExtraBusTimer: a pin of bus 0 stops", "[rp2350][extra]")
{
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS2, pio1, PIN_EIB_RX, FREE_TX));
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS2, pio1, FREE_RX, PIN_EIB_TX));
}

TEST_CASE("ExtraBusTimer: a pin of another further bus stops", "[rp2350][extra]")
{
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS2, pio1, LINE_B_RX, FREE_TX));
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS2, pio1, FREE_RX, LINE_B_TX));
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS2, pio1, LINE_B_TX, FREE_TX));
}

TEST_CASE("ExtraBusTimer: a free timer with free pins is taken, then it is used", "[rp2350][extra][takes]")
{
    CHECK_NOTHROW(ExtraBusTimer(TIMER_BUS2, pio1, FREE_RX, FREE_TX));
    CHECK_THROWS(ExtraBusTimer(TIMER_BUS2, pio1, OTHER_FREE_RX, OTHER_FREE_TX));
}
