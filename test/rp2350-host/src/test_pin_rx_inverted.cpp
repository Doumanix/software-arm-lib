/*
 *  test_pin_rx_inverted.cpp - Host tests of pinMode() (sblib/src/rp2350/digital_pin.cpp) with a bus coupler that gives
 *                             PIN_EIB_RX inverted (PIN_EIB_RX_INVERTED 1): every pinMode() of the pin sets its
 *                             function and the inversion of its input in one write, so the inversion never ends
 *                             (the RX state machine of a running bus would take an edge).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/digital_pin.h"
#include "sblib/io_pin_names.h"
#include "pico_sim.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    static_assert(PIN_EIB_RX_INVERTED == 1, "the cases need PIN_EIB_RX_INVERTED 1");

    constexpr uint BUS0_LINE = 0;         // the line of sim::connectBus()
    constexpr uint32_t ECHO_DELAY_US = 0; // the line follows the TX pin at once
    constexpr uint64_t PULSE_START_US = 10;
    constexpr uint32_t PULSE_US = 35; // KNX 03_02_02 1.2.2.7, Figure 20, page 16: a 0 bit pulls the bus low 35 us
    constexpr uint64_t IN_PULSE_US = PULSE_START_US + 1;
    constexpr uint32_t OTHER_PIN = GPIO2; // no pin of the bus

    const uint RX_GPIO = digitalPinToGpio(PIN_EIB_RX);

    // Fresh simulation with the idle line of bus 0 at an inverting bus coupler: the pad of PIN_EIB_RX is LOW
    void startLine()
    {
        sim::reset();
        sim::connectBus(PIN_EIB_TX, PIN_EIB_RX, ECHO_DELAY_US);
        sim::invertLineRx(BUS0_LINE);
    }

} // namespace

TEST_CASE("inverted RX of bus 0: pinMode() of PIN_EIB_RX inverts its input, digitalRead() sees the LPC11xx polarity",
          "[pin][rx_inverted]")
{
    startLine();
    REQUIRE_FALSE(digitalRead(PIN_EIB_RX));          // without pinMode(): the pad, LOW
    pinMode(PIN_EIB_RX, INPUT_CAPTURE | HYSTERESIS); // as Bus::begin()
    CHECK(sim::pinConfig(RX_GPIO).inputInverted);
    CHECK(digitalRead(PIN_EIB_RX)); // the idle line reads HIGH

    const uint64_t startUs = sim::now();
    sim::remoteLow(startUs + PULSE_START_US, PULSE_US);
    sim::advance(IN_PULSE_US);
    CHECK_FALSE(digitalRead(PIN_EIB_RX)); // a 0 bit reads LOW
}

TEST_CASE("inverted RX of bus 0: a second pinMode() of PIN_EIB_RX keeps the inversion", "[pin][rx_inverted]")
{
    startLine();
    pinMode(PIN_EIB_RX, INPUT_CAPTURE | HYSTERESIS);
    const uint32_t mode = GENERATE(as<uint32_t>{}, INPUT, INPUT_CAPTURE | HYSTERESIS, INPUT | PULL_UP);
    pinMode(PIN_EIB_RX, mode);
    CHECK(sim::pinConfig(RX_GPIO).inputInverted);
    CHECK(sim::pinConfig(RX_GPIO).inversionEnds == 0); // not even for a moment (gpio_set_function() would end it)
    CHECK(digitalRead(PIN_EIB_RX));
}

TEST_CASE("inverted RX of bus 0: the other pins keep their input, PIN_EIB_TX among them", "[pin][rx_inverted]")
{
    startLine();
    pinMode(PIN_EIB_TX, OUTPUT_MATCH);
    pinMode(OTHER_PIN, INPUT);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(PIN_EIB_TX)).inputInverted);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(OTHER_PIN)).inputInverted);
}
