/*
 *  test_bus.cpp - Host tests of the KNX TP1 bus (sblib src/eib/bus.cpp) on top of the RP2350 timer
 *                 emulation (src/rp2350/timer*.cpp) and the Pico SDK simulation.
 *
 *  The simulated bus (sim::connectBus): PIN_EIB_TX HIGH pulls the bus low after an echo delay,
 *  PIN_EIB_RX reads the bus, another device sends with sim::remoteLow(). The tests check the
 *  bit timing of sent frames, reception with acknowledge, retries and the own echo.
 *
 *  KNX TP1 character: start bit (0), 8 data bits LSB first, even parity, stop bit (1), then at
 *  least 2 bit times pause; a 0 bit is a 35 us pulse at the start of its 104 us bit time.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"
#include "timer_test_support.h"

#include "sblib/eib/addr_tables.h"
#include "sblib/eib/bcu_const.h"
#include "sblib/eib/bus.h"
#include "sblib/interrupt.h"
#include "sblib/io_pin_names.h"
#include "pico_sim.h"

#include <functional>
#include <memory>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

TEST_CASE("bus: sends a telegram on the 104 us bit raster with 35 us pulses", "[rp2350][bus]")
{
    startBus();
    const auto expected = send(groupWrite());
    const auto chars = runUntilSent(expected.size());
    checkFrame(chars, 0, expected);
}

TEST_CASE("bus: an acknowledged telegram is sent once and reported as successful", "[rp2350][bus]")
{
    for (const uint32_t echoDelay: {0u, 2u, 5u})
    {
        DYNAMIC_SECTION("own echo after " << echoDelay << " us")
        {
            startBus(echoDelay);
            const auto expected = send(groupWrite());
            auto chars = runUntilSent(expected.size());
            REQUIRE(chars.size() == expected.size());
            remoteSend(endOfStopBit(chars.back().startUs) + AckDelayUs, {0xCC});
            sim::advance(50000);

            chars = decodeTx();
            CHECK(chars.size() == expected.size()); // no repetition: the own echo was no collision
            checkFrame(chars, 0, expected);
            CHECK(callback.finished == 1);
            CHECK(callback.lastSuccessful);
            CHECK_FALSE(bus->sendingFrame());
        }
    }
}

TEST_CASE("bus: without acknowledge the telegram is repeated 3 times, then reported as failed", "[rp2350][bus]")
{
    startBus();
    const auto expected = send(groupWrite());
    sim::advance(200000);

    auto repeated = expected;
    repeated[0] &= ~SB_TEL_REPEAT_FLAG; // repeat flag cleared = repeated frame
    repeated.pop_back();
    repeated = withChecksum(repeated);

    const auto chars = decodeTx();
    REQUIRE(chars.size() == 4 * expected.size());
    checkFrame(chars, 0, expected);
    for (size_t k = 1; k < 4; ++k)
    {
        INFO("repetition " << k);
        checkFrame(chars, k * expected.size(), repeated);
        // Without acknowledge the frame is repeated 50 bit times after the acknowledge time-out of 15 bit times
        // + 30 us (KNX 03_02_02 2.4.2 p. 40, A.7 p. 47), so the 50 bit times line idle of 2.3.1 ("since the last
        // bit of the preceding Data Link Layer message cycle") follow the acknowledge window (NoAckRepeatGapUs).
        const uint64_t frameEndUs = endOfStopBit(chars[k * expected.size() - 1].startUs);
        CHECK(chars[k * expected.size()].startUs >= frameEndUs + NoAckRepeatGapUs);
    }
    CHECK(callback.finished == 1);
    CHECK_FALSE(callback.lastSuccessful);
}

TEST_CASE("bus: receives a telegram for the own address and acknowledges after 15 bit times", "[rp2350][bus]")
{
    startBus();
    const auto rx = withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80});
    const uint64_t t0 = sim::now() + 1000;
    remoteSend(t0, rx);
    sim::advance(50000);

    REQUIRE(bus->telegramReceived());
    REQUIRE(bus->telegramLen == rx.size());
    CHECK(std::vector<uint8_t>(bus->telegram, bus->telegram + rx.size()) == rx);

    const auto chars = decodeTx();
    REQUIRE(chars.size() == 1);
    CHECK(chars[0].value == 0xCC);
    const auto lastCharStart = t0 + (rx.size() - 1) * CharBits * BitTime;
    const auto ackDelay = static_cast<int64_t>(chars[0].startUs) - static_cast<int64_t>(endOfStopBit(lastCharStart));
    INFO("acknowledge " << ackDelay << " us after the stop bit");
    CHECK(std::llabs(ackDelay - AckDelayUs) <= 3);
    CHECK(chars[0].widths.size() == 6); // 0xCC: start bit, data bits 0, 1, 4, 5, parity
    for (const auto w: chars[0].widths)
    {
        CHECK(w == PulseTime);
    }
}

TEST_CASE("bus: acknowledges a group telegram of the address table, ignores others", "[rp2350][bus]")
{
    SECTION("known group address")
    {
        startBus();
        remoteSend(sim::now() + 1000, withChecksum({0xBC, 0x11, 0x02, 0x00, GroupAddress, 0xE1, 0x00, 0x80}));
        sim::advance(50000);
        CHECK(bus->telegramReceived());
        const auto chars = decodeTx();
        REQUIRE(chars.size() == 1);
        CHECK(chars[0].value == 0xCC);
    }
    SECTION("unknown group address")
    {
        startBus();
        remoteSend(sim::now() + 1000, withChecksum({0xBC, 0x11, 0x02, 0x00, GroupAddress + 1, 0xE1, 0x00, 0x80}));
        sim::advance(50000);
        CHECK_FALSE(bus->telegramReceived());
        CHECK(decodeTx().empty());
    }
    SECTION("other physical address")
    {
        startBus();
        remoteSend(sim::now() + 1000, withChecksum({0xB0, 0x11, 0x02, 0x11, 0x66, 0x60, 0x80}));
        sim::advance(50000);
        CHECK_FALSE(bus->telegramReceived());
        CHECK(decodeTx().empty());
    }
}

TEST_CASE("bus: a telegram with a wrong checksum is not taken and gets a NAK", "[rp2350][bus]")
{
    // KNX 03_02_02 2.4.2 p. 39: "If the received Frame is not correct (see above) then the remote Data Link Layer
    // shall send NAK-acknowledge." NAK is 0000 1100 (2.2.7, Figure 37 p. 32). More cases: test_bus_receive.cpp.
    startBus();
    auto rx = withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80});
    rx.back() ^= 0x01;
    remoteSend(sim::now() + 1000, rx);
    sim::advance(50000);
    CHECK_FALSE(bus->telegramReceived());
    const auto chars = decodeTx();
    REQUIRE(chars.size() == 1);
    CHECK(chars[0].value == 0x0C);
}

TEST_CASE("bus: late timer interrupts keep the frame and the pulse width", "[rp2350][bus]")
{
    // The state machine switches the TX edges at their time: exact raster with any alarm interrupt latency
    for (const uint32_t latency: {1u, 3u, 4u, 8u})
    {
        DYNAMIC_SECTION("alarm interrupt latency " << latency << " us")
        {
            startBus();
            sim::setAlarmLatency(latency);
            const auto expected = send(groupWrite());
            auto chars = runUntilSent(expected.size());
            REQUIRE(chars.size() == expected.size());
            remoteSend(endOfStopBit(chars.back().startUs) + AckDelayUs, {0xCC});
            sim::advance(50000);

            chars = decodeTx();
            REQUIRE(chars.size() == expected.size());
            for (size_t n = 0; n < expected.size(); ++n)
            {
                INFO("character " << n);
                CHECK(chars[n].value == expected[n]);
                CHECK(chars[n].maxBitOffsetUs == 0);
                for (const auto w: chars[n].widths)
                {
                    CHECK(w == PulseTime);
                }
            }
            CHECK(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus: a slow timer interrupt handler (bus.cpp from flash) keeps the frame and the pulse width",
          "[rp2350][bus]")
{
    // The state machine switches the TX edges independent of the handler, the match processing follows it.
    // Up to 40 us per handler call in total (test board: at most 30 us in the alarm interrupt, 38 us in the
    // capture interrupt).
    const std::vector<uint8_t> longTelegram = {0xBC, 0x00, 0x00, 0x00, 0x01, 0x64, 0x62, 0x41, 0x01, 0x0E, 0xE0};
    for (const uint32_t before: {0u, 10u, 30u})
    {
        for (const uint32_t after: {0u, 10u, 30u})
        {
            if (before + after > 40)
            {
                continue;
            }
            for (const bool isLong: {false, true})
            {
                DYNAMIC_SECTION("handler " << before << " + " << after << " us, long " << isLong)
                {
                    startBus();
                    handlerBeforeUs = before;
                    handlerAfterUs = after;
                    std::vector<uint8_t> expected;
                    if (isLong)
                    {
                        expected = send(longTelegram);
                    }
                    else
                    {
                        expected = send(groupWrite());
                    }
                    const auto chars = runUntilSent(expected.size());
                    REQUIRE_FALSE(chars.empty());
                    remoteSend(endOfStopBit(chars.back().startUs) + AckDelayUs, {0xCC});
                    sim::advance(50000);
                    handlerBeforeUs = 0;
                    handlerAfterUs = 0;

                    const auto all = decodeTx();
                    CHECK(all.size() == expected.size()); // sent once
                    checkFrame(all, 0, expected);
                    CHECK(callback.lastSuccessful);
                }
            }
        }
    }
}

TEST_CASE("bus: a reflection right after the end of our start bit is no collision", "[rp2350][bus]")
{
    // Bus line without echo delay: the bus is high at the end of the start bit. A reflection pulls it low again 1 us
    // later, for 5 us, longer than a spike (ZERO_BIT_MIN_TIME). SEND_BITS_OF_BYTE ignores a falling edge less than
    // REFLECTION_IGNORE_DELAY (3 us) after our rising edge, i.e. its capture value must be relative to the counter
    // reset at the pulse end; a later one would be a collision. Only the start bit of the frame is reflected: after
    // the last 0 bit of a character bus.cpp no longer checks for reflections.
    constexpr uint32_t ReflectionAfterUs = 1;
    constexpr uint32_t ReflectionUs = 5;
    const std::vector<uint8_t> longTelegram = {0xBC, 0x00, 0x00, 0x00, 0x01, 0x64, 0x62, 0x41, 0x01, 0x0E, 0xE0};
    startBus(0);
    static uint64_t lastPulseEndUs;
    lastPulseEndUs = 0;
    sim::onPinChange(PIN_EIB_TX,
                     [](const bool level)
                     {
                         if (level)
                         {
                             return;
                         }
                         const bool firstOfFrame = sim::now() - lastPulseEndUs > 2 * CharTimeUs;
                         lastPulseEndUs = sim::now();
                         if (firstOfFrame)
                         {
                             sim::remoteLow(sim::now() + ReflectionAfterUs, ReflectionUs);
                         }
                     });
    const auto expected = send(longTelegram);
    const auto chars = runUntilSent(expected.size());
    REQUIRE_FALSE(chars.empty());
    remoteSend(endOfStopBit(chars.back().startUs) + AckDelayUs, {0xCC});
    sim::advance(50000);

    const auto all = decodeTx();
    CHECK(all.size() == expected.size()); // sent once
    checkFrame(all, 0, expected);
    CHECK(callback.lastSuccessful);
}

TEST_CASE("bus pause: pause() of an idle bus never waits for another IRQ", "[rp2350][bus][pause]")
{
    startBus();
    uint32_t waits = 0;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (boundary == sim::InterruptBoundary::BeforeWait)
                {
                    ++waits;
                }
            });
    const uint64_t start = sim::now();
    bus->pause();
    REQUIRE(waits == 0);
    REQUIRE(sim::now() == start);
    REQUIRE(sim::interruptsEnabled());
    bus->resume();
    sim::advance(20000);
    bus->pause();
    REQUIRE(waits == 0);
}

TEST_CASE("bus pause: pause() waits with PRIMASK until a timer IRQ makes the bus pausable", "[rp2350][bus][pause]")
{
    using Boundary = sim::InterruptBoundary;
    const auto injection = GENERATE(Boundary::BeforeDisable, Boundary::Disabled, Boundary::BeforeWait);
    startBus();
    bus->resume(); // INIT cannot pause; the timer callback changes it after the timeout.
    bool injected = false;
    uint32_t waits = 0;
    uint32_t handlersBeforeWait = 0;
    const uint32_t initialIrqs = sim::alarmIrqCount();
    sim::setInterruptBoundaryHook(
            [&](const Boundary boundary)
            {
                if (!injected && boundary == injection)
                {
                    injected = true;
                    sim::advance(5000); // the alarm of the bus timer, pending until PRIMASK is cleared
                    handlersBeforeWait = sim::alarmIrqCount() - initialIrqs;
                }
                if (boundary == Boundary::BeforeWait)
                {
                    ++waits;
                    REQUIRE_FALSE(sim::interruptsEnabled());
                    REQUIRE(waits <= 2); // also bounds a broken polling implementation
                }
            });
    bus->pause();
    REQUIRE(injected);
    if (injection == Boundary::BeforeDisable)
    {
        REQUIRE(handlersBeforeWait == 1);
        REQUIRE(waits == 0);
    }
    else
    {
        REQUIRE(handlersBeforeWait == 0);
        REQUIRE(waits == 1);
    }
    REQUIRE(sim::alarmIrqCount() > initialIrqs);
    REQUIRE(sim::interruptsEnabled());
}

TEST_CASE("bus pause: pause() wakes for future and unrelated IRQs and rechecks the bus condition",
          "[rp2350][bus][pause]")
{
    const bool unrelatedIrq = GENERATE(false, true);
    startBus();
    bus->resume();
    static uint32_t unrelatedCalls = 0;
    unrelatedCalls = 0;
    irq_set_exclusive_handler(TIMER1_IRQ_3, [] { ++unrelatedCalls; });
    irq_set_enabled(TIMER1_IRQ_3, true);
    if (unrelatedIrq)
    {
        sim::atHardware(sim::now() + 10, [] { irq_set_pending(TIMER1_IRQ_3); });
    }
    uint32_t waits = 0;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (boundary == sim::InterruptBoundary::BeforeWait)
                {
                    ++waits;
                    REQUIRE_FALSE(sim::interruptsEnabled());
                    REQUIRE(waits <= 3);
                }
            });
    bus->pause();
    uint32_t expectedWaits = 1;
    uint32_t expectedUnrelatedCalls = 0;
    if (unrelatedIrq)
    {
        expectedWaits = 2;
        expectedUnrelatedCalls = 1;
    }
    REQUIRE(waits == expectedWaits);
    REQUIRE(unrelatedCalls == expectedUnrelatedCalls);
    REQUIRE(sim::interruptsEnabled());
}

TEST_CASE("bus pause: pause() preserves the enqueued telegram across pause and resume", "[rp2350][bus][pause]")
{
    startBus();
    send(groupWrite());
    uint32_t waits = 0;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (boundary == sim::InterruptBoundary::BeforeWait)
                {
                    REQUIRE_FALSE(sim::interruptsEnabled());
                    REQUIRE(++waits < 100);
                }
            });
    bus->pause(false);
    REQUIRE(waits == 0);
    REQUIRE(callback.finished == 0);
    bus->resume();
    sim::advance(200000);
    REQUIRE(callback.finished == 1);
    REQUIRE(sim::interruptsEnabled());
}

TEST_CASE("bus pause: pause() can wait for an enqueued telegram to finish", "[rp2350][bus][pause]")
{
    startBus();
    send(groupWrite());
    uint32_t waits = 0;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (boundary == sim::InterruptBoundary::BeforeWait)
                {
                    REQUIRE_FALSE(sim::interruptsEnabled());
                    REQUIRE(++waits < 2000);
                }
            });
    bus->pause(true);
    REQUIRE(waits > 0);
    REQUIRE(callback.finished == 1);
    REQUIRE(sim::interruptsEnabled());
}

TEST_CASE("bus pause: pause() rechecks its condition when WFI returns without an IRQ", "[rp2350][bus][pause]")
{
    startBus();
    bus->resume();
    sim::setWfiSpuriousReturns(2);
    uint32_t waits = 0;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (boundary == sim::InterruptBoundary::BeforeWait)
                {
                    REQUIRE_FALSE(sim::interruptsEnabled());
                    REQUIRE(++waits <= 3);
                }
            });
    bus->pause();
    REQUIRE(waits == 3);
    REQUIRE(sim::interruptsEnabled());
}

namespace
{

    // What the bus does while pause() is called
    enum class Activity
    {
        Restart,           // resume() after a pause: INIT, then IDLE
        Receive,           // a telegram to us and our acknowledge
        SendAcknowledged,  // our telegram, acknowledged
        SendNoAcknowledge, // our telegram and its 3 repetitions without acknowledge
    };

    void startActivity(const Activity activity, Peer& peer)
    {
        switch (activity)
        {
        case Activity::Restart:
            bus->resume();
            break;
        case Activity::Receive:
            peer.send(sim::now() + 100,
                      withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80}));
            break;
        case Activity::SendAcknowledged:
            send(groupWrite());
            break;
        case Activity::SendNoAcknowledge:
            peer.otherwise = Reply::None;
            send(groupWrite());
            break;
        }
    }

} // namespace

TEST_CASE("bus pause: pause() returns in every phase of receiving and sending, the bus continues after resume",
          "[rp2350][bus][pause]")
{
    // pause() waits with interrupts masked until the bus may pause; an interrupt of the bus timer must wake it in
    // every phase. The simulation ends a wait without a wake source after 10 ms with an exception; for this reason
    // the 150 bit times wait after a BUSY (15.6 ms) is not among the phases.
    struct Phase
    {
        const char* name;
        Activity activity;
        uint32_t durationUs; // the activity has ended after this time
        uint32_t stepUs;     // pause() is called 0, stepUs, 2 * stepUs, ... us after the start of the activity
    };
    const Phase phases[] = {
            {"restart", Activity::Restart, 12000, 97},
            {"receive", Activity::Receive, 16000, 37},
            {"send, acknowledged", Activity::SendAcknowledged, 20000, 37},
            {"send, no acknowledge", Activity::SendNoAcknowledge, 120000, 499},
    };
    static Peer peer; // outlives the observer of the TX pin until the next simulation
    for (const auto& phase: phases)
    {
        DYNAMIC_SECTION(phase.name)
        {
            for (uint32_t pauseAtUs = 0; pauseAtUs <= phase.durationUs; pauseAtUs += phase.stepUs)
            {
                INFO("pause() " << pauseAtUs << " us after the start");
                startBus();
                peer = Peer{};
                peer.attach();
                startActivity(phase.activity, peer);
                sim::advance(pauseAtUs);
                uint32_t waits = 0;
                sim::setInterruptBoundaryHook(
                        [&waits](const sim::InterruptBoundary boundary)
                        {
                            if (boundary == sim::InterruptBoundary::BeforeWait)
                            {
                                REQUIRE(++waits < 5000); // also bounds a wait that never ends
                            }
                        });
                bus->pause();
                sim::setInterruptBoundaryHook({});
                REQUIRE(sim::interruptsEnabled());

                bus->resume();
                sim::advance(150000);
                if (phase.activity == Activity::SendAcknowledged ||
                    phase.activity == Activity::SendNoAcknowledge)
                {
                    REQUIRE(callback.finished == 1);
                }
                // the bus still sends, and the acknowledge is taken
                callback = TestCallback{};
                peer.otherwise = Reply::Ack;
                send(groupWrite());
                sim::advance(50000);
                REQUIRE(callback.finished == 1);
                REQUIRE(callback.lastSuccessful);
            }
        }
    }
}

namespace
{

    // A paused or ended bus is started again with resume() or begin()
    enum class Restart
    {
        Resume,
        Begin,
    };

    // pause() and end() of a paused or ended bus: the bus timer has no source of its interrupt, so a wait would never
    // end (the simulation ends a wait without a wake source after 10 ms with an exception). They return at once.
    void requireNoWait(const std::function<void()>& call)
    {
        uint32_t waits = 0;
        sim::setInterruptBoundaryHook(
                [&waits](const sim::InterruptBoundary boundary)
                {
                    if (boundary == sim::InterruptBoundary::BeforeWait)
                    {
                        ++waits;
                    }
                });
        const uint64_t start = sim::now();
        call();
        sim::setInterruptBoundaryHook({});
        REQUIRE(waits == 0);
        REQUIRE(sim::now() == start);
        REQUIRE(sim::interruptsEnabled());
    }

    // After the restart the bus sends a telegram and takes the acknowledge of the peer
    void requireSendsAfter(const Restart restart)
    {
        if (restart == Restart::Resume)
        {
            bus->resume();
        }
        else
        {
            bus->begin(OwnAddress);
        }
        sim::advance(BUS_IDLE_US);
        send(groupWrite());
        sim::advance(FRAME_AND_ACK_DONE_US);
        REQUIRE(callback.finished == 1);
        REQUIRE(callback.lastSuccessful);
    }

} // namespace

TEST_CASE("bus pause: pause() and end() of a paused or ended bus return at once, the bus starts again",
          "[rp2350][bus][pause]")
{
    struct Sequence
    {
        const char* name;
        bool firstEnd;  // end() first, else pause()
        bool secondEnd; // then end(), else pause()
    };
    const Sequence sequences[] = {
            {"end() after pause()", false, true},
            {"end() twice", true, true},
            {"pause() twice", false, false},
            {"pause() after end()", true, false},
    };
    struct RestartCall
    {
        const char* name;
        Restart restart;
    };
    const RestartCall restarts[] = {
            {"resume()", Restart::Resume},
            {"begin()", Restart::Begin},
    };
    static Peer peer; // outlives the observer of the TX pin until the next simulation
    for (const auto& sequence: sequences)
    {
        for (const auto& restart: restarts)
        {
            DYNAMIC_SECTION(sequence.name << ", then " << restart.name)
            {
                startBus();
                peer = Peer{};
                peer.attach();
                const auto call = [](const bool end)
                {
                    if (end)
                    {
                        bus->end();
                    }
                    else
                    {
                        bus->pause();
                    }
                };
                call(sequence.firstEnd);
                requireNoWait([&] { call(sequence.secondEnd); });
                requireSendsAfter(restart.restart);
            }
        }
    }
}
