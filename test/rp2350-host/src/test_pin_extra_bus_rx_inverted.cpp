/*
 *  test_pin_extra_bus_rx_inverted.cpp - Host tests of pinMode() (sblib/src/rp2350/digital_pin.cpp) with a further bus
 *                                       whose bus coupler gives its RX pin inverted (RxPolarity::Inverted of its
 *                                       ExtraBusTimer, CMake option SBLIB_BUS_COUNT 2): every pinMode() of that pin
 *                                       inverts its input in the pad again, bus 0 and the TX pins keep their input.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/digital_pin.h"
#include "sblib/extra_bus.h"
#include "sblib/io_pin_names.h"
#include "pico_sim.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    static_assert(PIN_EIB_RX_INVERTED == 0, "bus 0 of these cases has the polarity of the LPC11xx");

    constexpr uint32_t LINE_B_RX = GPIO1;
    constexpr uint32_t LINE_B_TX = GPIO0;
    constexpr uint32_t ECHO_DELAY_US = 0; // the line follows the TX pin at once

    // The further bus in PIO1 with an inverting bus coupler
    ExtraBusTimer timerLineB(TIMER_BUS1, pio1, LINE_B_RX, LINE_B_TX, RxPolarity::Inverted);

    const uint LINE_B_RX_GPIO = digitalPinToGpio(LINE_B_RX);

    // Fresh simulation with the idle lines: bus 0 as with the LPC11xx, the line of bus 1 with its inverting coupler
    void startLines()
    {
        sim::reset();
        sim::connectBus(PIN_EIB_TX, PIN_EIB_RX, ECHO_DELAY_US);
        sim::invertLineRx(sim::connectLine(LINE_B_TX, LINE_B_RX, ECHO_DELAY_US));
    }

} // namespace

// The handler of the timer of the further bus (the four of the LPC11xx: timer_test_support.cpp); not begun here
extern "C" void TIMER_BUS1_IRQHandler()
{}

TEST_CASE("inverted RX of a further bus: each pinMode() of its RX pin inverts the input", "[pin][extra][rx_inverted]")
{
    startLines();
    REQUIRE_FALSE(digitalRead(LINE_B_RX));          // without pinMode(): the pad, LOW
    pinMode(LINE_B_RX, INPUT_CAPTURE | HYSTERESIS); // as Bus::begin()
    CHECK(sim::pinConfig(LINE_B_RX_GPIO).inputInverted);
    CHECK(digitalRead(LINE_B_RX)); // the idle line reads HIGH, as with the LPC11xx

    const uint32_t mode = GENERATE(as<uint32_t>{}, INPUT, INPUT_CAPTURE | HYSTERESIS);
    pinMode(LINE_B_RX, mode);
    CHECK(sim::pinConfig(LINE_B_RX_GPIO).inputInverted);
    CHECK(sim::pinConfig(LINE_B_RX_GPIO).inversionEnds == 0); // not even for a moment
    CHECK(digitalRead(LINE_B_RX));
}

TEST_CASE("inverted RX of a further bus: bus 0 and the TX pins keep their input", "[pin][extra][rx_inverted]")
{
    startLines();
    pinMode(LINE_B_TX, OUTPUT_MATCH);
    pinMode(PIN_EIB_TX, OUTPUT_MATCH);
    pinMode(PIN_EIB_RX, INPUT_CAPTURE | HYSTERESIS);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(LINE_B_TX)).inputInverted);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(PIN_EIB_TX)).inputInverted);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(PIN_EIB_RX)).inputInverted);
    CHECK(digitalRead(PIN_EIB_RX)); // the idle line of bus 0 reads HIGH without inversion
}
