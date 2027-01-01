/*
 *  test_pico_sim.cpp - Host tests of the Pico SDK simulation of the RP2350 host tests (sim/pico_sim.cpp): the
 *                      properties of the alarms, the PIO pins and the WFI model that the tests of the timer emulation
 *                      and of the bus build on.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_test_support.h"
#include "sblib/timer.h"
#include "sblib/interrupt.h"
#include "sblib/io_pin_names.h"
#include "sblib/digital_pin.h"
#include "rp2350/timer_emulation.h"
#include "pico_sim.h"

#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace timertest;

// ---------------------------------------------------------------------------------------------
// Properties of the simulation the timer tests build on
// ---------------------------------------------------------------------------------------------

TEST_CASE("pico_sim: three of the four alarms of TIMER0 are free, the default alarm pool holds alarm 3",
          "[rp2350][timer][pico_sim]")
{
    // hardware_alarm_claim_unused() takes the alarms 0 ... 3 of TIMER0 (hardware_timer/timer.c); the default alarm
    // pool claims PICO_TIME_DEFAULT_ALARM_POOL_HARDWARE_ALARM_NUM = 3 before main() (pico/time.h, pico_time/time.c)
    constexpr int PoolAlarm = 3;
    fresh();
    std::vector<int> claimed;
    for (int i = 0; i < PoolAlarm; ++i)
    {
        claimed.push_back(hardware_alarm_claim_unused(false));
    }
    CHECK(claimed == std::vector<int>{0, 1, 2});
    CHECK(hardware_alarm_claim_unused(false) == -1);
    CHECK_THROWS_WITH(hardware_alarm_claim_unused(true), "pico_sim: No alarms available");
}

TEST_CASE("pico_sim: alarmIrqCount() counts the alarm interrupts, not the DMA interrupt of the capture",
          "[rp2350][timer][pico_sim]")
{
    constexpr uint32_t EdgeUs = 10;
    constexpr uint32_t MatchUs = 100;
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_1.match(TIMER_MATCH_MAT1, MatchUs);
    timer16_1.interrupts();
    timer16_1.restart();
    sim::advance(EdgeUs);
    sim::fallingEdge(PIN_EIB_RX);
    REQUIRE(calls.size() == 1); // the capture, from the DMA interrupt
    CHECK(sim::alarmIrqCount() == 0);
    sim::advance(MatchUs);
    REQUIRE(calls.size() == 2); // the match, from the alarm interrupt
    CHECK(sim::alarmIrqCount() == 1);
}

TEST_CASE("pico_sim: PIO0 drives the TX pin only with the function PIO0 and the PIO output direction",
          "[rp2350][timer][bus][pio][pico_sim]")
{
    // RP2350 datasheet, GPIO function select and PIO pin directions: the pad follows PIO0 only with FUNCSEL PIO0
    // and the output enable of PIO0 (pindirs). The bus tests see TX pulses only through this pin.
    fresh();
    const auto t0 = startBusPulse(104);
    const uint sm = static_cast<uint>(timer_emulation::busOf(TIMER16_1).tx.sm);
    SECTION("function PIO0 and output direction (pioTxBegin()): the pulse is on the pin")
    {
        sim::advance(300);
        CHECK(txEdges(true) == std::vector<uint64_t>{t0 + 104});
    }
    SECTION("PIO input direction: the pin is not driven")
    {
        pio_sm_set_consecutive_pindirs(pio0, sm, PIN_EIB_TX, 1, false);
        sim::advance(300);
        CHECK(sim::pinLog(PIN_EIB_TX).empty());
    }
    SECTION("function SIO: the pin follows gpio_put(), not PIO0")
    {
        gpio_set_function(PIN_EIB_TX, GPIO_FUNC_SIO);
        sim::advance(300);
        CHECK(sim::pinLog(PIN_EIB_TX).empty());
        gpio_put(PIN_EIB_TX, true);
        CHECK(txEdges(true) == std::vector<uint64_t>{sim::now()});
    }
}

TEST_CASE("pico_sim: a masked WFI returns for an enabled pending interrupt and throws after 10 ms without one",
          "[rp2350][bus][pause][pico_sim]")
{
    // Bus::pause() waits with waitForInterruptMasked() (PRIMASK set, WFI). The pause cases build on this model: an
    // interrupt enabled in the NVIC and pending wakes the wait and runs after interrupts(); without one the
    // simulation ends the wait with an exception after 10 ms, so a pause without wake source fails instead of hanging.
    constexpr uint IrqWithoutLibraryHandler = TIMER1_IRQ_3; // the library takes its alarms from TIMER0
    constexpr uint64_t WfiLimitUs = 10000;
    static uint32_t handlerCalls;
    handlerCalls = 0;
    timertest::fresh();
    irq_set_exclusive_handler(IrqWithoutLibraryHandler, [] { ++handlerCalls; });
    noInterrupts();
    const uint64_t startUs = sim::now();
    SECTION("enabled and pending: the wait returns at once, the handler runs after interrupts()")
    {
        irq_set_enabled(IrqWithoutLibraryHandler, true);
        irq_set_pending(IrqWithoutLibraryHandler);
        waitForInterruptMasked();
        CHECK(sim::now() == startUs);
        CHECK(handlerCalls == 0);
        interrupts();
        CHECK(handlerCalls == 1);
    }
    SECTION("pending, but disabled in the NVIC: no wake, the exception after 10 ms")
    {
        irq_set_pending(IrqWithoutLibraryHandler);
        CHECK_THROWS_WITH(waitForInterruptMasked(), "pico_sim: WFI without wake IRQ within 10000 us");
        CHECK(sim::now() - startUs == WfiLimitUs);
        interrupts();
        CHECK(handlerCalls == 0);
    }
}

TEST_CASE("pico_sim: a polling loop on gpio_get() without the time advancing throws after 100000 calls",
          "[rp2350][pico_sim]")
{
    // The time of the simulation advances only when the code reads it or waits for an interrupt. A loop that does
    // neither would hang; the simulation ends it with an exception instead, so the case fails with a message.
    constexpr uint32_t PollLimit = 100000;
    const uint PolledGpio = digitalPinToGpio(PIN_EIB_RX);
    timertest::fresh();
    const uint64_t startUs = sim::now();
    uint32_t calls = 0;
    // The loop of the test ends one call after the limit, so the case fails with a message if the simulation does not
    // throw, instead of hanging.
    const auto poll = [&calls, PolledGpio]
    {
        while (calls <= PollLimit)
        {
            ++calls;
            static_cast<void>(gpio_get(PolledGpio));
        }
    };
    CHECK_THROWS_WITH(poll(), "pico_sim: gpio_get() 100000 times without the time advancing");
    CHECK(calls == PollLimit);
    CHECK(sim::now() == startUs);
}

TEST_CASE("pico_sim: the input override INVERT inverts the input of a GPIO to SIO and PIO, gpio_set_function() ends it",
          "[rp2350][timer][pio][pico_sim]")
{
    // RP2350 datasheet, Figure 44 (9.1) and GPIO0_CTRL.INOVER (9.11.1): the override inverts the input between the pad
    // and the function select, where SIO and PIO take it. gpio_set_function() of the SDK writes the whole CTRL
    // register (hardware_gpio/gpio.c), which ends the override.
    constexpr uint32_t EDGE_US = 10;
    constexpr uint32_t AFTER_EDGE_US = 100;
    constexpr uint32_t ECHO_DELAY_US = 0;
    constexpr uint BUS_LINE = 0; // the line of connectBus()
    const uint rxGpio = digitalPinToGpio(PIN_EIB_RX);
    fresh();
    sim::connectBus(PIN_EIB_TX, PIN_EIB_RX, ECHO_DELAY_US);
    sim::invertLineRx(BUS_LINE);
    CHECK_FALSE(gpio_get(rxGpio)); // idle line: the pad is LOW
    gpio_set_inover(rxGpio, GPIO_OVERRIDE_INVERT);
    CHECK(gpio_get(rxGpio));
    CHECK(sim::pinConfig(rxGpio).inputInverted);

    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.interrupts();
    timer16_1.restart();
    const uint64_t edgeUs = sim::now() + EDGE_US;
    sim::remoteLow(edgeUs, BitPulseTime); // the pad rises: the falling edge of the input
    sim::advance(AFTER_EDGE_US);
    REQUIRE(calls.size() == 1);
    CHECK(calls.front().timeUs == edgeUs);

    SECTION("gpio_set_function() ends the override: the input falls, the state machine takes it as an edge")
    {
        gpio_set_function(rxGpio, GPIO_FUNC_SIO);
        const uint64_t functionUs = sim::now();
        CHECK_FALSE(sim::pinConfig(rxGpio).inputInverted);
        CHECK_FALSE(gpio_get(rxGpio));
        sim::advance(AFTER_EDGE_US);
        REQUIRE(calls.size() == 2);
        CHECK(calls.back().timeUs == functionUs);
    }
    SECTION("GPIO_OVERRIDE_NORMAL ends it as well, the other values are not simulated")
    {
        gpio_set_inover(rxGpio, GPIO_OVERRIDE_NORMAL);
        CHECK_FALSE(gpio_get(rxGpio));
        CHECK_THROWS_WITH(gpio_set_inover(rxGpio, GPIO_OVERRIDE_LOW),
                          "pico_sim: gpio_set_inover() simulates only NORMAL and INVERT");
    }
}

TEST_CASE("pico_sim: a write of GPIOx_CTRL sets the function and the input override at once", "[rp2350][pico_sim]")
{
    // RP2350 datasheet, GPIO0_CTRL (9.11.1): FUNCSEL bits 4:0 and INOVER bits 17:16 of one register
    const uint rxGpio = digitalPinToGpio(PIN_EIB_RX);
    fresh();
    gpio_set_inover(rxGpio, GPIO_OVERRIDE_INVERT);
    REQUIRE(sim::pinConfig(rxGpio).inputInverted);

    SECTION("one write with INOVER INVERT: the inversion does not end")
    {
        io_bank0_hw->io[rxGpio].ctrl = (GPIO_FUNC_SIO << IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB) |
                                       (GPIO_OVERRIDE_INVERT << IO_BANK0_GPIO0_CTRL_INOVER_LSB);
        CHECK(sim::pinConfig(rxGpio).function == GPIO_FUNC_SIO);
        CHECK(sim::pinConfig(rxGpio).inputInverted);
        CHECK(sim::pinConfig(rxGpio).inversionEnds == 0);
        CHECK(io_bank0_hw->io[rxGpio].ctrl == ((GPIO_FUNC_SIO << IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB) |
                                               (GPIO_OVERRIDE_INVERT << IO_BANK0_GPIO0_CTRL_INOVER_LSB)));
    }
    SECTION("gpio_set_function() and then gpio_set_inover(): the inversion ends for a moment, counted")
    {
        gpio_set_function(rxGpio, GPIO_FUNC_SIO);
        gpio_set_inover(rxGpio, GPIO_OVERRIDE_INVERT);
        CHECK(sim::pinConfig(rxGpio).inputInverted);
        CHECK(sim::pinConfig(rxGpio).inversionEnds == 1);
        CHECK((pads_bank0_hw->io[rxGpio] & PADS_BANK0_GPIO0_IE_BITS) != 0);
        CHECK((pads_bank0_hw->io[rxGpio] & PADS_BANK0_GPIO0_ISO_BITS) == 0);
    }
    SECTION("the other overrides are not simulated")
    {
        constexpr uint32_t OUTOVER_LSB = 12; // GPIO0_CTRL bits 13:12 OUTOVER
        constexpr uint32_t OUTOVER_INVERT = GPIO_OVERRIDE_INVERT << OUTOVER_LSB;
        CHECK_THROWS_WITH(io_bank0_hw->io[rxGpio].ctrl = OUTOVER_INVERT,
                          "pico_sim: GPIOx_CTRL simulates only FUNCSEL and INOVER NORMAL or INVERT");
    }
}
