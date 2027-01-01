/*
 *  test_bus_rx_inverted.cpp - Host tests of bus 0 with a bus coupler that gives PIN_EIB_RX inverted
 *                             (PIN_EIB_RX_INVERTED of the board header, sblib/src/rp2350/timer_emulation.h): the pad
 *                             of the pin inverts the input back, the bus receives as with the LPC11xx polarity, also
 *                             after a new start of its timer. Built with the bus tests in rp2350_bus_tests_rx_inverted,
 *                             where all of them run on the inverted line.
 *
 *  The simulation models the input override INOVER and the inverting coupler (pico_sim.h), not the pad on the chip.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/digital_pin.h"
#include "sblib/eib/bus.h"
#include "sblib/io_pin_names.h"
#include "sblib/timer.h"

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

namespace
{
    static_assert(RX_INVERTED, "the cases need PIN_EIB_RX_INVERTED 1");

    const uint RX_GPIO = digitalPinToGpio(PIN_EIB_RX);

    /**
     * A frame of another device reaches the bus as it was sent, and the bus acknowledges it in time with the edges:
     * read without the inversion, the edges would come a pulse later (the ACK too)
     */
    void checkReceives()
    {
        const std::vector<uint8_t> frame = remoteGroupWrite(1);
        const uint64_t startUs = sim::now() + REMOTE_START_DELAY_US;
        remoteSend(startUs, frame);
        sim::advance(FRAME_AND_ACK_DONE_US);
        REQUIRE(bus->telegramReceived());
        CHECK(std::vector<uint8_t>(bus->telegram, bus->telegram + bus->telegramLen) == frame);
        checkAcknowledgeOnTime(decodeTx(), startUs + (frame.size() - 1) * RemoteCharUs);
    }

} // namespace

TEST_CASE("inverted RX of bus 0: the pad inverts the line back, the bus receives the frame",
          "[rp2350][bus][rx_inverted]")
{
    startBus();
    CHECK_FALSE(sim::pinLevel(RX_GPIO)); // the pad: LOW on the idle line
    CHECK(sim::pinConfig(RX_GPIO).inputInverted);
    CHECK(gpio_get(RX_GPIO)); // the input of SIO and PIO: HIGH, as with the LPC11xx
    checkReceives();
}

TEST_CASE("inverted RX of bus 0: a new start of the bus timer inverts the input again", "[rp2350][bus][rx_inverted]")
{
    // A new setup of the pin with gpio_set_function() ends the inversion (it writes the whole GPIOx_CTRL register); the
    // new start of the RX state machine inverts it again
    startBus();
    timer16_1.end();
    gpio_set_function(RX_GPIO, GPIO_FUNC_SIO);
    REQUIRE_FALSE(sim::pinConfig(RX_GPIO).inputInverted);
    bus->begin(OwnAddress);
    sim::advance(BUS_IDLE_US);
    CHECK(sim::pinConfig(RX_GPIO).inputInverted);
    checkReceives();
}
