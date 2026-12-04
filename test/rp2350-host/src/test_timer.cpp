/*
 *  test_timer.cpp - Host unit tests of the RP2350 emulation of the LPC11xx timers
 *                   (sblib/src/rp2350/timer.cpp; the bus by PIO: test_timer_pio.cpp).
 *
 *  The emulation is linked as it is. Every test starts with fresh() (timer_test_support.h): end()
 *  of all timers releases the alarms and state machines, sim::reset() starts the simulation again,
 *  and the configuration of the timers (internal header timer_emulation.h) gets its start values.
 *  The Pico SDK is simulated by sim/pico_sim.cpp (time, alarms, PIO, DMA).
 *
 *  Expected behaviour is the one of the LPC11xx timers as used by src/eib/bus.cpp
 *  (UM10398 chapter 18, 16-bit counter/timer CT16B0/1), with the timer counting microseconds:
 *  - a match event happens when TC == MR; with RESET the TC holds MR for one tick and is 0
 *    in the next tick, so a RESET cycle has MR + 1 ticks (bus.cpp: match(timeChannel, time - 1))
 *  - the PWM output of the bus (MAT0 -> TX HIGH) ends with the cycle reset by MAT2,
 *    so the pulse lasts MR2 + 1 - MR0 ticks (bus.cpp: match(pwm, t), match(time, t + 35 - 1))
 *  Deliberate deviations of the emulation are named "deviation" in the test name.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "timer_test_support.h"
#include "sblib/timer.h"
#include "sblib/interrupt.h"
#include "sblib/io_pin_names.h"
#include "rp2350/timer_emulation.h"
#include "pico_sim.h"

#include <algorithm>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace timertest;

// ---------------------------------------------------------------------------------------------
// Counter
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: value counts microseconds and wraps at 16 bit", "[rp2350][timer]")
{
    fresh();
    timer16_0.begin();
    timer16_0.start();
    sim::advance(1234);
    REQUIRE(timer16_0.value() == 1234);
    sim::advance(65536 - 1234 + 5);
    REQUIRE(timer16_0.value() == 5);

    timer32_0.begin();
    timer32_0.start();
    sim::advance(70000);
    REQUIRE(timer32_0.value() == 70000);
}

TEST_CASE("RP2350 timer: value is continuous over the 32 bit wrap of TIMERAWL", "[rp2350][timer]")
{
    fresh(0xffffff00u);
    timer16_0.begin();
    timer16_0.start();
    timer32_0.begin();
    timer32_0.start();
    sim::advance(0x200);
    REQUIRE(sim_timer_hw.timerawl == 0x100u);
    REQUIRE(timer16_0.value() == 0x200);
    REQUIRE(timer32_0.value() == 0x200);
}

TEST_CASE("RP2350 timer: stop/start keep the value, value(), reset() and restart()", "[rp2350][timer]")
{
    fresh();
    timer16_0.begin();
    REQUIRE(timer16_0.value() == 0); // not started yet
    sim::advance(10);
    REQUIRE(timer16_0.value() == 0);

    timer16_0.start();
    sim::advance(100);
    timer16_0.stop();
    sim::advance(50);
    REQUIRE(timer16_0.value() == 100);
    timer16_0.start();
    sim::advance(10);
    REQUIRE(timer16_0.value() == 110);

    timer16_0.value(500);
    sim::advance(5);
    REQUIRE(timer16_0.value() == 505);

    timer16_0.restart();
    sim::advance(7);
    REQUIRE(timer16_0.value() == 7);

    timer16_0.reset();
    REQUIRE(timer16_0.value() == 0);
    sim::advance(3);
    REQUIRE(timer16_0.value() == 3);
}

// ---------------------------------------------------------------------------------------------
// Match
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: match with INTERRUPT calls the handler at the match time", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT1, 500);
    timer16_0.interrupts();
    timer16_0.start();

    sim::advance(499);
    REQUIRE(calls.empty());
    REQUIRE_FALSE(timer16_0.flag(TIMER_MATCH_MAT1));

    sim::advance(1);
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].timerNum == TIMER16_0);
    CHECK(calls[0].timeUs == t0 + 500);
    CHECK(calls[0].flags == Timer::flagMask(TIMER_MATCH_MAT1));
    CHECK(timer16_0.match(TIMER_MATCH_MAT1) == 500);
}

TEST_CASE("RP2350 timer: match without RESET fires once per counter cycle (TC == MR)", "[rp2350][timer]")
{
    // LPC11xx: the next match event is when the 16 bit counter reaches MR again (65536 us later).
    // bus.cpp uses INTERRUPT without RESET e.g. for MAX_INTER_CHAR_TIME and the ACK timeout.
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT1, 500);
    timer16_0.interrupts();
    timer16_0.start();

    sim::advance(1000);
    CHECK(calls.size() == 1);
    CHECK(sim::alarmIrqCount() <= 2);

    sim::advance(65536);
    REQUIRE(calls.size() >= 2);
    CHECK(calls[1].timeUs == t0 + 500 + 65536);
}

TEST_CASE("RP2350 timer: deviation - a match value already passed fires at once", "[rp2350][timer]")
{
    // LPC11xx: no match until the counter wraps. The emulation fires as soon as possible, so a
    // match value set too late (e.g. timer.match(pwm, timer.value() + 1) delayed by an
    // interrupt) does not get lost for a whole counter cycle.
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.interrupts();
    timer16_0.start();
    sim::advance(300);
    timer16_0.match(TIMER_MATCH_MAT1, 200);
    sim::advance(1);
    REQUIRE(calls.size() >= 1);
    CHECK(calls[0].timeUs == t0 + 301);
}

TEST_CASE("RP2350 timer: a match that becomes due while its alarm is programmed calls the handler at once",
          "[rp2350][timer]")
{
    // MAT1 is due 10 us after match(MAT0, ...). Programming the alarm takes longer: the new pulse start goes to the
    // TX state machine first, and that write is delayed by 20 us (e.g. a slow memory access). An alarm fires when
    // ALARMx equals TIMELR (RP2350 datasheet, TIMER, register ALARM0): a time already passed when it is written
    // fires only after the 32 bit wrap, so the emulation raises the interrupt itself.
    const auto t0 = fresh();
    timer16_1.begin();
    timer16_1.pwmEnable(TIMER_MATCH_MAT0);
    timer16_1.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_1.match(TIMER_MATCH_MAT1, 50);
    timer16_1.interrupts();
    timer16_1.start();
    const auto startUs = sim::now() - t0; // begin() takes some microseconds (start of the TX state machine)
    sim::advance(40);

    constexpr uint32_t PutDelayUs = 20;
    sim::stallNextPioPut(PutDelayUs);
    timer16_1.match(TIMER_MATCH_MAT0, 100);
    const auto mat1 = std::find_if(calls.begin(), calls.end(),
                                   [](const HandlerCall& c) { return c.flags & Timer::flagMask(TIMER_MATCH_MAT1); });
    REQUIRE(mat1 != calls.end());
    CHECK(mat1->timeUs == t0 + startUs + 40 + PutDelayUs);
}

// Also covered by the bus PWM tests below.
TEST_CASE("RP2350 timer: RESET cycle has MR + 1 microseconds", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT2, INTERRUPT | RESET);
    timer16_0.match(TIMER_MATCH_MAT2, 99); // bus.cpp style: period 100 us
    timer16_0.interrupts();
    timer16_0.start();

    sim::advance(99);
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].timeUs == t0 + 99); // match event at TC == MR
    sim::advance(1);
    CHECK(timer16_0.value() == 0); // TC == 0 one tick after the match
    sim::advance(10);
    CHECK(timer16_0.value() == 10);

    sim::runUntil(t0 + 99 + 10 * 100);
    REQUIRE(calls.size() == 11);
    for (uint32_t k = 0; k < calls.size(); ++k)
    {
        INFO("cycle " << k);
        CHECK(calls[k].timeUs == t0 + 99 + 100 * k);
    }
}

TEST_CASE("RP2350 timer: RESET without INTERRUPT resets the counter, sets no flag, calls no handler", "[rp2350][timer]")
{
    // The interrupt register IR flags a match only if it generates an interrupt (UM10398 Rev. 12.4, 18.7.1,
    // table 287)
    fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, RESET);
    timer16_0.match(TIMER_MATCH_MAT1, 99);
    timer16_0.interrupts();
    timer16_0.start();
    sim::advance(250);
    CHECK(timer16_0.value() == 50); // RESET cycle of 100 us
    CHECK_FALSE(timer16_0.flag(TIMER_MATCH_MAT1));
    CHECK(calls.empty());
}

TEST_CASE("RP2350 timer: STOP stops the counter at the match value", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT | STOP);
    timer16_0.match(TIMER_MATCH_MAT1, 300);
    timer16_0.interrupts();
    timer16_0.start();

    sim::advance(1000);
    CHECK(timer16_0.value() == 300);
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].timeUs == t0 + 300);
}

TEST_CASE("RP2350 timer: RESET holds the match value for one microsecond (value and capture)", "[rp2350][timer]")
{
    fresh();
    uint32_t captureInIrq = 0;
    handlerHook = [&](uint8_t)
    {
        if (timer16_1.flag(TIMER_MATCH_MAT2) && calls.size() == 1)
        {
            sim::fallingEdge(PIN_EIB_RX); // edge in the same microsecond as the match event
        }
        if (timer16_1.flag(CAP0))
        {
            captureInIrq = timer16_1.capture(CAP0);
        }
        timer16_1.resetFlags();
    };
    timer16_1.begin();
    const auto t0 = sim::now(); // with PIO, begin() takes some microseconds (start of the TX state machine)
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT2, INTERRUPT | RESET);
    timer16_1.match(TIMER_MATCH_MAT2, 99);
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(99);
    REQUIRE(calls.size() == 2); // match event, then the capture
    CHECK(calls[0].timeUs == t0 + 99);
    CHECK(calls[0].value == 99); // TC == MR in the interrupt
    CHECK(captureInIrq == 99);
    CHECK(timer16_1.value() == 99);
    sim::advance(1);
    CHECK(timer16_1.value() == 0);
}

TEST_CASE("RP2350 timer: a fired match without RESET is re-armed by match() and value()", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT1, 100);
    timer16_0.interrupts();
    timer16_0.start();

    sim::advance(150);
    REQUIRE(calls.size() == 1);
    timer16_0.match(TIMER_MATCH_MAT1, 200);
    sim::advance(100);
    REQUIRE(calls.size() == 2);
    CHECK(calls[1].timeUs == t0 + 200);

    timer16_0.value(0); // at t0 + 250
    sim::advance(300);
    REQUIRE(calls.size() == 3);
    CHECK(calls[2].timeUs == t0 + 450);
}

TEST_CASE("RP2350 timer: after STOP, start() does not match again in the same counter cycle", "[rp2350][timer]")
{
    fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT | STOP);
    timer16_0.match(TIMER_MATCH_MAT1, 300);
    timer16_0.interrupts();
    timer16_0.start();
    sim::advance(1000);
    REQUIRE(calls.size() == 1);

    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    const auto restartTime = sim::now();
    timer16_0.start();
    sim::advance(1000);
    CHECK(timer16_0.value() == 1300);
    CHECK(calls.size() == 1);

    sim::runUntil(restartTime + 65536); // the counter reaches 300 again after the wrap
    REQUIRE(calls.size() == 2);
    CHECK(calls[1].timeUs == restartTime + 65536);
}

TEST_CASE("RP2350 timer: 32 bit timer, a fired match waits for match()", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer32_0.begin();
    timer32_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer32_0.match(TIMER_MATCH_MAT1, 100);
    timer32_0.interrupts();
    timer32_0.start();
    sim::advance(200000);
    REQUIRE(calls.size() == 1);
    CHECK(sim::alarmIrqCount() == 1);

    timer32_0.match(TIMER_MATCH_MAT1, 300000);
    sim::advance(200000);
    REQUIRE(calls.size() == 2);
    CHECK(calls[1].timeUs == t0 + 300000);
}

// The sentinels of the bus (MAT0 >= 0xffff and MAT2 >= 0xfffe are off) belong to the bus timer only
TEST_CASE("RP2350 timer: 32 bit timer matches MAT0 and MAT2 above 16 bit", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer32_0.begin();
    timer32_0.matchMode(TIMER_MATCH_MAT0, INTERRUPT);
    timer32_0.match(TIMER_MATCH_MAT0, 300000);
    timer32_0.matchMode(TIMER_MATCH_MAT2, INTERRUPT);
    timer32_0.match(TIMER_MATCH_MAT2, 100000);
    timer32_0.interrupts();
    timer32_0.start();
    sim::advance(400000);
    REQUIRE(calls.size() == 2);
    CHECK(calls[0].timeUs == t0 + 100000);
    CHECK(calls[0].flags == Timer::flagMask(TIMER_MATCH_MAT2));
    CHECK(calls[1].timeUs == t0 + 300000);
    CHECK(calls[1].flags == Timer::flagMask(TIMER_MATCH_MAT0));
}

TEST_CASE("RP2350 timer: 16 bit timer matches MAT2 at 0xffff", "[rp2350][timer]")
{
    // A match event at TC == MR, also for the last counter value before the wrap
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT2, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT2, 0xffff);
    timer16_0.interrupts();
    timer16_0.start();
    sim::advance(0x10000);
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].timeUs == t0 + 0xffff);
    CHECK(calls[0].flags == Timer::flagMask(TIMER_MATCH_MAT2));
}

TEST_CASE("RP2350 timer: MAT0 of a timer without bus pins leaves the match output LOW", "[rp2350][timer]")
{
    // LPC11xx: EM0 reflects the match output MAT0; without a pin action (EMR[5:4] = 0 after reset) a match does
    // not change it (UM10398 Rev. 12.4, table 291). Only the bus timer has the emulated PWM output.
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT0, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT0, 100);
    timer16_0.matchMode(TIMER_MATCH_MAT2, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT2, 110);
    timer16_0.interrupts();
    timer16_0.start();
    sim::advance(105);
    CHECK_FALSE(timer16_0.getMatchChannelLevel(TIMER_MATCH_MAT0));
    sim::advance(100);
    REQUIRE(calls.size() == 2);
    CHECK(calls[0].timeUs == t0 + 100);
    CHECK(calls[1].timeUs == t0 + 110);
    CHECK(calls[1].flags == Timer::flagMask(TIMER_MATCH_MAT2));
}

TEST_CASE("RP2350 timer: match on a stopped timer does not fire", "[rp2350][timer]")
{
    fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT1, 10);
    timer16_0.interrupts();
    sim::advance(1000);
    CHECK(calls.empty());
    CHECK(sim::alarmIrqCount() == 0);
}

// ---------------------------------------------------------------------------------------------
// Interrupt enable
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: flags set while the timer interrupt is disabled run the handler on interrupts()",
          "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT1, 50);
    timer16_0.noInterrupts();
    timer16_0.start();

    sim::advance(60);
    CHECK(calls.empty());
    CHECK(timer16_0.flag(TIMER_MATCH_MAT1));

    timer16_0.interrupts(); // like a pending NVIC interrupt: runs at once
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].timeUs == t0 + 60);
    CHECK(calls[0].flags == Timer::flagMask(TIMER_MATCH_MAT1));
}

TEST_CASE("RP2350 timer: a match during a global interrupt lock runs after the lock", "[rp2350][timer]")
{
    const auto t0 = fresh();
    timer16_0.begin();
    timer16_0.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    timer16_0.match(TIMER_MATCH_MAT1, 50);
    timer16_0.interrupts();
    timer16_0.start();

    noInterrupts();
    sim::advance(80);
    CHECK(calls.empty());
    interrupts();
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].timeUs == t0 + 80);
}

TEST_CASE("RP2350 timer: resetFlag() clears only the given flag", "[rp2350][timer]")
{
    fresh();
    timer16_1.begin();
    timer16_1.matchMode(TIMER_MATCH_MAT2, INTERRUPT);
    timer16_1.match(TIMER_MATCH_MAT2, 20);
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.noInterrupts();
    timer16_1.start();
    sim::advance(10);
    sim::fallingEdge(PIN_EIB_RX);
    sim::advance(20);
    REQUIRE(timer16_1.flag(CAP0));
    REQUIRE(timer16_1.flag(TIMER_MATCH_MAT2));

    timer16_1.resetFlag(CAP0);
    CHECK_FALSE(timer16_1.flag(CAP0));
    CHECK(timer16_1.flag(TIMER_MATCH_MAT2));
    timer16_1.resetFlag(TIMER_MATCH_MAT2);
    CHECK(timer16_1.flags() == 0);
}

// ---------------------------------------------------------------------------------------------
// Bus PWM (timer16_1: MAT0 pulse start, MAT2 pulse end with RESET)
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: bus PWM pulse lasts MR2 + 1 - MR0 (35 us)", "[rp2350][timer][bus]")
{
    fresh();
    const auto t0 = startBusPulse(104);
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1); // MAT0 is one-shot until the next match(MAT0, ...)
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] - high[0] == BitPulseTime);
    CHECK_FALSE(sim::pinLevel(PIN_EIB_TX));

    // the match value stays readable (bus.cpp compares the own echo with match(pwmChannel))
    CHECK(timer16_1.match(TIMER_MATCH_MAT0) == 104);
    REQUIRE(calls.size() >= 1);
    // MAT2 event at TC == MR2: the state machine ends the pulse one microsecond later, the interrupt calls the
    // handler at once. The handler reads TC == MR2 (held for the reset tick), as on the LPC11xx.
    CHECK(calls[0].timeUs == t0 + 104 + BitPulseTime - 1);
    CHECK(calls[0].value == 104 + BitPulseTime - 1);
}

TEST_CASE("RP2350 timer: bus PWM pulse keeps 35 us with alarm interrupt latency", "[rp2350][timer][bus]")
{
    // The state machine switches both edges at their time, independent of the alarm interrupt latency
    for (const uint32_t latency: {1u, 2u, 4u, 5u, 10u, 20u})
    {
        DYNAMIC_SECTION("latency " << latency << " us")
        {
            fresh();
            sim::setAlarmLatency(latency);
            const auto t0 = startBusPulse(104);
            sim::advance(300);
            const auto high = txEdges(true);
            const auto low = txEdges(false);
            REQUIRE(high.size() == 1);
            REQUIRE(low.size() == 1);
            CHECK(high[0] == t0 + 104);
            CHECK(low[0] - high[0] == BitPulseTime);
        }
    }
}

TEST_CASE("RP2350 timer: bus PWM late interrupt keeps the pulse width", "[rp2350][timer][bus]")
{
    // Pulse start and pulse end are due in the same (late) alarm interrupt
    fresh();
    const auto t0 = startBusPulse(104);
    noInterrupts();
    sim::advance(104 + 40);
    interrupts();
    sim::advance(200);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 104); // the state machine switches the planned pulse during the lock
    CHECK(low[0] - high[0] == BitPulseTime);
}

TEST_CASE("RP2350 timer: bus PWM sentinels 0xffff (MAT0) and 0xfffe (MAT2) are off", "[rp2350][timer][bus]")
{
    fresh();
    timer16_1.begin();
    timer16_1.pwmEnable(TIMER_MATCH_MAT0);
    timer16_1.matchMode(TIMER_MATCH_MAT2, RESET);
    timer16_1.match(TIMER_MATCH_MAT2, 0xfffe);
    timer16_1.match(TIMER_MATCH_MAT0, 0xffff);
    timer16_1.interrupts();
    timer16_1.restart();
    sim::advance(200000);
    CHECK(sim::pinLog(PIN_EIB_TX).empty());
    CHECK(calls.empty());
    CHECK(sim::alarmIrqCount() == 0);
}

TEST_CASE("RP2350 timer: bus PWM sentinels are off also with INTERRUPT", "[rp2350][timer][bus]")
{
    fresh();
    timer16_1.begin();
    timer16_1.pwmEnable(TIMER_MATCH_MAT0);
    timer16_1.matchMode(TIMER_MATCH_MAT0, INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT2, INTERRUPT | RESET);
    timer16_1.match(TIMER_MATCH_MAT2, 0xfffe);
    timer16_1.match(TIMER_MATCH_MAT0, 0xffff);
    timer16_1.interrupts();
    timer16_1.restart();
    sim::advance(200000);
    CHECK(sim::pinLog(PIN_EIB_TX).empty());
    CHECK(calls.empty());
    CHECK(sim::alarmIrqCount() == 0);
}

TEST_CASE("RP2350 timer: bus PWM next bit re-arms MAT0", "[rp2350][timer][bus]")
{
    // After the first pulse the handler programs the next bit, as bus.cpp does in SEND_BIT_0
    fresh();
    handlerHook = [](uint8_t)
    {
        timer16_1.resetFlags();
        if (calls.size() == 1)
        {
            timer16_1.match(TIMER_MATCH_MAT0, 104 - BitPulseTime);
            timer16_1.match(TIMER_MATCH_MAT2, 104 - 1);
        }
    };
    const auto t0 = startBusPulse(104);
    sim::advance(400);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 2);
    REQUIRE(low.size() == 2);
    // first pulse 104..139: MAT2 event at TC == 138, TC = 0 (new cycle, TX LOW) at 139;
    // second pulse 139 + 69 .. 139 + 104
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] == t0 + 139);
    CHECK(high[1] == t0 + 139 + 69);
    CHECK(low[1] == t0 + 139 + 104);
}

// ---------------------------------------------------------------------------------------------
// Bus PWM: TX edges and long interrupts
// ---------------------------------------------------------------------------------------------

namespace
{

    // The timer interrupt handler takes durationUs for a capture event (busy wait), like bus.cpp
    // from the flash with a cold cache; for a match it only resets the flags
    void slowCaptureHandler(const uint32_t durationUs)
    {
        handlerHook = [durationUs](uint8_t)
        {
            const bool capture = timer16_1.flag(CAP0);
            timer16_1.resetFlags();
            if (capture)
            {
                const uint32_t endUs = timer_emulation::nowUs() + durationUs;
                while (static_cast<int32_t>(endUs - timer_emulation::nowUs()) > 0)
                {
                    // the handler is busy
                }
            }
        };
    }

} // namespace

TEST_CASE("RP2350 timer: bus PWM exact pulse, the state machine confirms both edges", "[rp2350][timer][bus]")
{
    // Both edges at their time and taken over with a matching confirmation: the state machine is not
    // synchronised again (started once by begin())
    fresh();
    const auto t0 = startBusPulse(104);
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] == t0 + 104 + BitPulseTime);
    CHECK(txStateMachineStarts() == 1);
}

TEST_CASE("RP2350 timer: bus PWM with alarm interrupt latency, the state machine stays synchronised",
          "[rp2350][timer][bus]")
{
    // 6 us latency of the alarm interrupt: the state machine switches both edges at their time, the late take over
    // still finds the confirmation
    fresh();
    sim::setAlarmLatency(6);
    const auto t0 = startBusPulse(104);
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] - high[0] == BitPulseTime);
    CHECK(txStateMachineStarts() == 1);
}

TEST_CASE("RP2350 timer: bus PWM - a long capture interrupt does not delay the pulse end", "[rp2350][timer][bus]")
{
    // LPC11xx: the PWM output is hardware, the pulse ends after 35 us whatever interrupt runs.
    // The state machine switches the TX edges independent of the interrupts.
    for (const uint32_t handlerUs: {20u, 33u, 40u, 80u})
    {
        DYNAMIC_SECTION("handler " << handlerUs << " us")
        {
            fresh();
            slowCaptureHandler(handlerUs);
            const auto t0 = startBusPulse(104);
            sim::at(t0 + 105, [] { sim::fallingEdge(PIN_EIB_RX); }); // own echo
            sim::advance(400);

            const auto high = txEdges(true);
            const auto low = txEdges(false);
            REQUIRE(high.size() == 1);
            REQUIRE(low.size() == 1);
            CHECK(high[0] == t0 + 104);
            CHECK(low[0] - high[0] == BitPulseTime);
        }
    }
}

TEST_CASE("RP2350 timer: bus PWM - the match processing after the pulse end keeps the RESET time",
          "[rp2350][timer][bus]")
{
    // The capture interrupt (40 us) delays the alarm interrupt of the pulse end (MAT2 with RESET and
    // INTERRUPT) until t0 + 145. The counter was reset at the MAT2 event + 1 (t0 + 139), as on the LPC11xx,
    // so the handler reads 6.
    fresh();
    slowCaptureHandler(40);
    const auto t0 = startBusPulse(104);
    sim::at(t0 + 105, [] { sim::fallingEdge(PIN_EIB_RX); }); // own echo
    sim::advance(300);

    REQUIRE(calls.size() >= 2); // capture (echo), MAT2 (then MAT2 again every RESET cycle)
    CHECK(calls[0].timeUs == t0 + 105);
    CHECK(calls[1].timeUs == t0 + 145);
    CHECK(calls[1].value == 6);
}

TEST_CASE("RP2350 timer: bus PWM - a long alarm interrupt handler does not delay the pulse end", "[rp2350][timer][bus]")
{
    // MAT1 with INTERRUPT during the pulse: its handler (bus.cpp in the alarm interrupt) takes 40 us
    fresh();
    const auto t0 = startBusPulse(104);
    timer16_1.match(TIMER_MATCH_MAT1, 110);
    timer16_1.matchMode(TIMER_MATCH_MAT1, INTERRUPT);
    handlerHook = [](uint8_t)
    {
        const bool mat1 = timer16_1.flag(TIMER_MATCH_MAT1);
        timer16_1.resetFlags();
        if (mat1)
        {
            const uint32_t endUs = timer_emulation::nowUs() + 40;
            while (static_cast<int32_t>(endUs - timer_emulation::nowUs()) > 0)
            {
                // the handler is busy
            }
        }
    };
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] == t0 + 139);
}

TEST_CASE("RP2350 timer: bus PWM - MAT0 re-armed in a pulse and handled after its end starts no second pulse",
          "[rp2350][timer][bus]")
{
    // bus.cpp syncs its start bit to a foreign edge captured just before its own pulse start: match(pwm, value + 1)
    // while the own pulse runs already. As on the LPC11xx this MAT0 match does not change the HIGH output. Here the
    // alarm interrupt comes only after the end of the pulse (interrupts locked): the match must still count as
    // one within the pulse that has ended, not as the start of a new one.
    fresh();
    const auto t0 = startBusPulse(104);
    sim::advance(104 + 3);
    REQUIRE(sim::pinLevel(PIN_EIB_TX));
    noInterrupts();
    timer16_1.match(TIMER_MATCH_MAT0, timer16_1.value() + 1);
    timer16_1.match(TIMER_MATCH_MAT2, 103 + BitPulseTime - 1);
    sim::advance(BitPulseTime + 10); // the state machine ends the pulse at its time
    interrupts();
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    CHECK(high[0] == t0 + 104);
    CHECK(low[0] == t0 + 103 + BitPulseTime);
}

// ---------------------------------------------------------------------------------------------
// Capture (timer16_1 CAP0 = PIN_EIB_RX)
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: capture latches the value; flag and handler only with INTERRUPT", "[rp2350][timer][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE);
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(250);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(timer16_1.capture(CAP0) == 250);
    CHECK_FALSE(timer16_1.flag(CAP0));
    CHECK(calls.empty());

    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    sim::advance(100);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(timer16_1.capture(CAP0) == 350);
    REQUIRE(calls.size() == 1);
    CHECK(calls[0].flags == Timer::flagMask(CAP0));
}

TEST_CASE("RP2350 timer: capture without FALLING_EDGE ignores edges", "[rp2350][timer][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_1.interrupts();
    timer16_1.start();
    sim::advance(100);
    sim::fallingEdge(PIN_EIB_RX); // capture not enabled
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    CHECK(calls.empty());
    CHECK(timer16_1.capture(CAP0) == 0);
}

TEST_CASE("RP2350 timer: an edge before captureMode() with FALLING_EDGE is discarded", "[rp2350][timer][capture]")
{
    // LPC11xx: the capture register loads only on an edge enabled in CCR (UM10398 Rev. 12.4, 18.7.8, table 289).
    // An edge detected while the capture was off, with its interrupt still pending, is not captured when
    // captureMode() enables the capture.
    fresh();
    timer16_1.begin();
    timer16_1.interrupts();
    timer16_1.start();
    sim::advance(100);
    noInterrupts();
    sim::fallingEdge(PIN_EIB_RX); // capture off, the interrupt of the edge is pending
    sim::advance(10);
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    interrupts();
    CHECK(calls.empty());
    CHECK(timer16_1.capture(CAP0) == 0);

    sim::advance(10);
    sim::fallingEdge(PIN_EIB_RX); // the next edge is captured
    CHECK(timer16_1.capture(CAP0) == 120);
    CHECK(calls.size() == 1);
}

TEST_CASE("RP2350 timer: edges closer than 8 us are captured (no spike filter)", "[rp2350][timer][capture]")
{
    // As the LPC11xx the emulation captures every edge, bus.cpp checks short
    // pulses itself.
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE);
    timer16_1.start();

    sim::advance(100);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(timer16_1.capture(CAP0) == 100);
    sim::advance(5);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(timer16_1.capture(CAP0) == 105);
    sim::advance(3);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(timer16_1.capture(CAP0) == 108);

    timer16_1.restart(); // a new time base, 3 us after the previous edge
    sim::advance(3);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(timer16_1.capture(CAP0) == 3);
}

TEST_CASE("RP2350 timer: an edge one RESET cycle later at a close timer value is captured", "[rp2350][timer][capture]")
{
    // With a match RESET every bit time (bus.cpp while sending), an edge 104 us after the previous one has the
    // same timer value, one at +106 us the value + 2. As on the LPC11xx every edge is captured.
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT2, RESET);
    timer16_1.match(TIMER_MATCH_MAT2, 103); // RESET cycle 104 us, one bit time
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(69);
    sim::fallingEdge(PIN_EIB_RX); // timer value 69
    sim::advance(104);
    REQUIRE(timer16_1.value() == 69);
    sim::fallingEdge(PIN_EIB_RX); // next cycle, timer value 69 again
    sim::advance(106);
    REQUIRE(timer16_1.value() == 71);
    sim::fallingEdge(PIN_EIB_RX); // next cycle, timer value 71

    std::vector<uint32_t> captures; // timer values of the capture interrupts
    for (const auto& c: calls)
    {
        if (c.flags & Timer::flagMask(CAP0))
        {
            captures.push_back(c.value);
        }
    }
    CHECK(captures == std::vector<uint32_t>{69, 69, 71});
}

TEST_CASE("RP2350 timer: edges closer than 8 us are captured also over a RESET", "[rp2350][timer][capture]")
{
    // An edge 5 us after the previous one, with a match RESET in between (lower timer value)
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.matchMode(TIMER_MATCH_MAT2, RESET);
    timer16_1.match(TIMER_MATCH_MAT2, 103);
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(101);
    sim::fallingEdge(PIN_EIB_RX); // timer value 101
    sim::advance(5);
    REQUIRE(timer16_1.value() == 2);
    sim::fallingEdge(PIN_EIB_RX); // 5 us later, after the RESET: a spike, captured
    sim::advance(3);
    sim::fallingEdge(PIN_EIB_RX); // 3 us later: captured

    std::vector<uint32_t> captures;
    for (const auto& c: calls)
    {
        if (c.flags & Timer::flagMask(CAP0))
        {
            captures.push_back(c.value);
        }
    }
    CHECK(captures == std::vector<uint32_t>{101, 2, 5});
}

TEST_CASE("RP2350 timer: edges 1 to 8 us apart are captured each, two in the same microsecond once",
          "[rp2350][timer][capture]")
{
    // Every edge is captured with its own time; two edges in the same microsecond have the same time stamp
    // and give one capture, as the LPC11xx capture register keeps only the last one
    fresh();
    std::vector<uint32_t> captures; // capture values of the interrupt handler calls
    handlerHook = [&captures](uint8_t)
    {
        captures.push_back(timer16_1.capture(CAP0));
        timer16_1.resetFlags();
    };
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.interrupts();
    timer16_1.start();

    sim::advance(100);
    sim::fallingEdge(PIN_EIB_RX);
    sim::advance(5);
    sim::fallingEdge(PIN_EIB_RX); // 5 us
    sim::advance(1);
    sim::fallingEdge(PIN_EIB_RX); // 1 us
    sim::advance(2);
    sim::fallingEdge(PIN_EIB_RX); // 2 us
    sim::fallingEdge(PIN_EIB_RX); // same microsecond
    sim::advance(8);
    sim::fallingEdge(PIN_EIB_RX); // 8 us
    sim::advance(7);
    sim::fallingEdge(PIN_EIB_RX); // 7 us
    CHECK(timer16_1.capture(CAP0) == 123);
    CHECK(captures == std::vector<uint32_t>{100, 105, 106, 108, 116, 123});
}

TEST_CASE("RP2350 timer: edges 3 and 4 us apart during and after an own TX pulse are captured",
          "[rp2350][timer][capture]")
{
    // Pulse t0 + 104 .. t0 + 139 (TX HIGH). An edge during the pulse and one after it, 3 and 4 us
    // after the previous edge: each one is captured with its time and calls the handler.
    fresh();
    const auto t0 = startBusPulse(104);
    std::vector<uint32_t> captures;
    handlerHook = [&captures](uint8_t)
    {
        if (timer16_1.flag(CAP0))
        {
            captures.push_back(timer16_1.capture(CAP0));
        }
        timer16_1.resetFlags();
    };
    sim::at(t0 + 105, [] { sim::fallingEdge(PIN_EIB_RX); }); // own echo
    sim::at(t0 + 108, [] { sim::fallingEdge(PIN_EIB_RX); }); // during the pulse
    sim::at(t0 + 150, [] { sim::fallingEdge(PIN_EIB_RX); }); // after the pulse
    sim::at(t0 + 154, [] { sim::fallingEdge(PIN_EIB_RX); }); // after the pulse
    sim::advance(300);

    const auto high = txEdges(true);
    const auto low = txEdges(false);
    REQUIRE(high.size() == 1);
    REQUIRE(low.size() == 1);
    REQUIRE(high[0] == t0 + 104);
    REQUIRE(low[0] == t0 + 139);
    // RESET at the MAT2 event t0 + 138: the counter restarts at t0 + 139
    CHECK(captures == std::vector<uint32_t>{105, 108, 150 - 139, 154 - 139});
}

TEST_CASE("RP2350 timer: capture during a global interrupt lock is handled after the lock", "[rp2350][timer][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.interrupts();
    timer16_1.start();
    sim::advance(100);
    noInterrupts();
    sim::fallingEdge(PIN_EIB_RX);
    sim::advance(20);
    CHECK(calls.empty());
    interrupts();
    REQUIRE(calls.size() == 1);
    // PIO and DMA: the time of the edge, as the LPC11xx capture hardware
    CHECK(timer16_1.capture(CAP0) == 100);
}

// ---------------------------------------------------------------------------------------------
// Not emulated: prescaler other than 1 MHz, counter mode, match pin actions, PWM and capture except for the bus
// (fatalError() throws)
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: prescaler() accepts only 1 MHz, another value stops with fatalError()", "[rp2350][timer]")
{
    constexpr unsigned int Prescaler1MHz = SYS_CLK_HZ / 1000000 - 1;   // TIMER_PRESCALER of sblib/eib/bus_const.h
    constexpr unsigned int Prescaler100kHz = SYS_CLK_HZ / 100000 - 1; // 10 us per tick
    fresh();
    timer32_0.begin();
    CHECK_NOTHROW(timer32_0.prescaler(Prescaler1MHz));
    CHECK(timer32_0.prescaler() == Prescaler1MHz);
    CHECK_THROWS(timer32_0.prescaler(Prescaler100kHz));
    CHECK_THROWS(timer32_0.prescaler(0));
}

TEST_CASE("RP2350 timer: counterMode() and matchModePinConfig() accept only DISABLE, else fatalError()",
          "[rp2350][timer]")
{
    fresh();
    timer16_0.begin();
    CHECK_NOTHROW(timer16_0.counterMode(DISABLE, DISABLE));
    CHECK_THROWS(timer16_0.counterMode(CAP0 | RISING_EDGE, DISABLE));
    CHECK_THROWS(timer16_0.counterMode(DISABLE, CAP0 | FALLING_EDGE));
    CHECK_NOTHROW(timer16_0.matchModePinConfig(TIMER_MATCH_MAT0, DISABLE));
    CHECK_THROWS(timer16_0.matchModePinConfig(TIMER_MATCH_MAT0, SET));
}

TEST_CASE("RP2350 timer: matchMode() with a pin action CLEAR, SET or TOGGLE stops with fatalError()", "[rp2350][timer]")
{
    // LPC11xx: matchMode() passes the pin action to matchModePinConfig() (sblib/src/timer.cpp, Timer::matchMode())
    fresh();
    timer16_1.begin();
    timer16_0.begin();
    // Every matchMode() of sblib/src/eib/bus.cpp sets INTERRUPT, RESET or both on timeChannel, MAT2 of timer16_1
    // (BcuBase::BcuBase(), Bus::Bus())
    CHECK_NOTHROW(timer16_1.matchMode(TIMER_MATCH_MAT2, RESET));
    CHECK_NOTHROW(timer16_1.matchMode(TIMER_MATCH_MAT2, INTERRUPT));
    CHECK_NOTHROW(timer16_1.matchMode(TIMER_MATCH_MAT2, INTERRUPT | RESET));
    CHECK_NOTHROW(timer16_0.matchMode(TIMER_MATCH_MAT3, RESET | STOP));
    CHECK_NOTHROW(timer16_0.matchMode(TIMER_MATCH_MAT3, DISABLE));

    CHECK_THROWS_WITH(timer16_0.matchMode(TIMER_MATCH_MAT2, SET), "fatalError() called");
    CHECK_THROWS_WITH(timer16_0.matchMode(TIMER_MATCH_MAT2, CLEAR | INTERRUPT), "fatalError() called");
    CHECK_THROWS_WITH(timer16_0.matchMode(TIMER_MATCH_MAT0, TOGGLE | RESET), "fatalError() called");
    CHECK_THROWS_WITH(timer16_1.matchMode(TIMER_MATCH_MAT0, SET), "fatalError() called");
}

TEST_CASE("RP2350 timer: pwmEnable() only for MAT0 of the bus timer, else fatalError()", "[rp2350][timer]")
{
    fresh();
    timer16_1.begin();
    timer16_0.begin();
    timer32_1.begin();
    // Bus::begin() enables PWM on pwmChannel, MAT0 of timer16_1 (BcuBase::BcuBase())
    CHECK_NOTHROW(timer16_1.pwmEnable(TIMER_MATCH_MAT0));

    CHECK_THROWS_WITH(timer16_1.pwmEnable(TIMER_MATCH_MAT2), "fatalError() called");
    CHECK_THROWS_WITH(timer16_0.pwmEnable(TIMER_MATCH_MAT0), "fatalError() called");
    CHECK_THROWS_WITH(timer16_0.pwmEnable(TIMER_MATCH_MAT2), "fatalError() called");
    CHECK_THROWS_WITH(timer32_1.pwmEnable(TIMER_MATCH_MAT1), "fatalError() called");
}

TEST_CASE("RP2350 timer: captureMode() with an edge only for FALLING_EDGE on CAP0 of the bus timer, else fatalError()",
          "[rp2350][timer][capture]")
{
    fresh();
    timer16_1.begin();
    timer16_0.begin();
    // The bus captures falling edges on captureChannel, CAP0 of timer16_1 (BcuBase::BcuBase(), sblib/src/eib/bus.cpp)
    CHECK_NOTHROW(timer16_1.captureMode(CAP0, FALLING_EDGE));
    CHECK_NOTHROW(timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT));
    // Without an edge the LPC11xx loads no capture register, and CAPnI interrupts only on such a load (UM10398
    // Rev. 12.4, 18.7.8, table 289): accepted on every timer and channel
    CHECK_NOTHROW(timer16_0.captureMode(CAP0, DISABLE));
    CHECK_NOTHROW(timer16_0.captureMode(CAP1, INTERRUPT));
    CHECK_NOTHROW(timer16_1.captureMode(CAP1, DISABLE));

    CHECK_THROWS_WITH(timer16_1.captureMode(CAP0, RISING_EDGE), "fatalError() called");
    CHECK_THROWS_WITH(timer16_1.captureMode(CAP0, RISING_EDGE | FALLING_EDGE), "fatalError() called");
    CHECK_THROWS_WITH(timer16_1.captureMode(CAP1, FALLING_EDGE), "fatalError() called");
    CHECK_THROWS_WITH(timer16_0.captureMode(CAP0, FALLING_EDGE | INTERRUPT), "fatalError() called");
}

// ---------------------------------------------------------------------------------------------
// begin()/end(), priorities
// ---------------------------------------------------------------------------------------------

TEST_CASE("RP2350 timer: begin() claims one alarm per timer, end() releases it", "[rp2350][timer]")
{
    // The alarms come from the four of TIMER0 (hardware_alarm_claim_unused(), hardware_timer/timer.c); the default
    // alarm pool of pico_time holds one of them (pico_time/time.c, runtime_init_default_alarm_pool()), so three
    // timers run at the same time. The fourth begin() finds no alarm: hardware_alarm_claim_unused(true) panics.
    fresh();
    timer16_0.begin();
    timer16_1.begin();
    timer32_0.begin();
    const int alarm16_0 = timer_emulation::timers[TIMER16_0].alarmNum;
    const int alarm16_1 = timer_emulation::timers[TIMER16_1].alarmNum;
    const int alarm32_0 = timer_emulation::timers[TIMER32_0].alarmNum;
    CHECK(alarm16_0 >= 0);
    CHECK(alarm16_1 >= 0);
    CHECK(alarm32_0 >= 0);
    CHECK(alarm16_0 != alarm16_1);
    CHECK(alarm16_0 != alarm32_0);
    CHECK(alarm16_1 != alarm32_0);
    CHECK_THROWS_WITH(timer32_1.begin(), "pico_sim: No alarms available");
    CHECK(timer_emulation::timers[TIMER32_1].alarmNum == -1);

    timer16_1.begin(); // second begin() is a no-op
    timer16_1.end();
    CHECK(timer_emulation::timers[TIMER16_1].alarmNum == -1);
    timer16_1.begin();
    CHECK(timer_emulation::timers[TIMER16_1].alarmNum >= 0);

    timer16_1.captureMode(CAP0, FALLING_EDGE | INTERRUPT);
    timer16_1.interrupts();
    timer16_1.start();
    timer16_1.end();
    sim::advance(10);
    sim::fallingEdge(PIN_EIB_RX);
    CHECK(calls.empty());
}

TEST_CASE("RP2350 timer: setIRQPriority() before begin() applies to the alarm and capture interrupt",
          "[rp2350][timer]")
{
    fresh();
    timer16_1.setIRQPriority(InterruptPriority::highest);
    timer16_1.begin();
    // Alarm and capture interrupt (DMA) with the set priority. The GPIO interrupt (IO_IRQ_BANK0) is left to the
    // application, its priority stays.
    constexpr uint RxIrq = DMA_IRQ_0;
    constexpr uint8_t BusIrqPriority = 0x00;
    CHECK(sim::irqPriority(IO_IRQ_BANK0) == 0x80);
    CHECK(sim::irqPriority(hardware_alarm_get_irq_num(timer_emulation::timers[TIMER16_1].alarmNum)) == BusIrqPriority);
    CHECK(sim::irqPriority(RxIrq) == BusIrqPriority);

    timer16_0.setIRQPriority(InterruptPriority::low);
    timer16_0.begin();
    CHECK(sim::irqPriority(hardware_alarm_get_irq_num(timer_emulation::timers[TIMER16_0].alarmNum)) == 0xc0);
    CHECK(sim::irqPriority(RxIrq) == BusIrqPriority); // timer16_0 has no pins
}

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
