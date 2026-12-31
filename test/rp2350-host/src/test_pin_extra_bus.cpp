/*
 *  test_pin_extra_bus.cpp - Host tests of pinMode() (sblib/src/rp2350/digital_pin.cpp) with further buses (CMake option
 *                           SBLIB_BUS_COUNT): OUTPUT_MATCH gives the TX pin of each bus the function of the PIO block
 *                           whose state machine drives it.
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
    // RP2350 datasheet, 9.4 Function select: F5 SIO, F6 PIO0, F7 PIO1
    constexpr gpio_function_t FUNCTION_SIO = GPIO_FUNC_SIO;
    constexpr gpio_function_t FUNCTION_PIO0 = GPIO_FUNC_PIO0;
    constexpr gpio_function_t FUNCTION_PIO1 = GPIO_FUNC_PIO1;

    constexpr uint32_t LINE_B_RX = GPIO1;
    constexpr uint32_t LINE_B_TX = GPIO0;
    constexpr uint32_t OTHER_PIN = GPIO2; // no TX pin of a bus

    // The further bus in PIO1, so that its function differs from the one of bus 0 (PIO0)
    ExtraBusTimer timerLineB(TIMER_BUS1, pio1, LINE_B_RX, LINE_B_TX);

} // namespace

// The handler of the timer of the further bus (the four of the LPC11xx: timer_test_support.cpp); not begun here
extern "C" void TIMER_BUS1_IRQHandler()
{}

TEST_CASE("several buses: OUTPUT_MATCH gives the TX pin of each bus the function of its PIO block", "[pin][extra]")
{
    sim::reset();

    pinMode(LINE_B_TX, OUTPUT_MATCH);
    CHECK(sim::pinConfig(digitalPinToGpio(LINE_B_TX)).function == FUNCTION_PIO1);
    CHECK(sim::pinConfig(digitalPinToGpio(LINE_B_TX)).output);

    pinMode(PIN_EIB_TX, OUTPUT_MATCH);
    CHECK(sim::pinConfig(digitalPinToGpio(PIN_EIB_TX)).function == FUNCTION_PIO0);

    // Another pin with OUTPUT_MATCH stays an SIO output, as with one bus
    pinMode(OTHER_PIN, OUTPUT_MATCH);
    CHECK(sim::pinConfig(digitalPinToGpio(OTHER_PIN)).function == FUNCTION_SIO);
    CHECK(sim::pinConfig(digitalPinToGpio(OTHER_PIN)).output);

    // The RX pin is read by its state machine at any function: an SIO input
    pinMode(LINE_B_RX, INPUT_CAPTURE);
    CHECK(sim::pinConfig(digitalPinToGpio(LINE_B_RX)).function == FUNCTION_SIO);
    CHECK_FALSE(sim::pinConfig(digitalPinToGpio(LINE_B_RX)).output);
}
