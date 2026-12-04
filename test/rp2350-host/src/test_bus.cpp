/*
 *  test_bus.cpp - Host tests of the KNX TP1 bus (sblib src/eib/bus.cpp, unchanged) on top of the
 *                 RP2350 timer emulation (src/rp2350/timer.cpp) and the Pico SDK simulation.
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
#include "rp2350/timer_emulation.h"
#include "pico_sim.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace bustest
{

    TestAddrTables addrTables;
    TestCallback callback;
    std::unique_ptr<Bus> bus;

    std::vector<Pulse> txPulses()
    {
        std::vector<Pulse> result;
        const auto& log = sim::pinLog(PIN_EIB_TX);
        for (size_t i = 0; i + 1 < log.size(); ++i)
        {
            if (log[i].level && !log[i + 1].level)
            {
                result.push_back({log[i].timeUs, static_cast<uint32_t>(log[i + 1].timeUs - log[i].timeUs)});
            }
        }
        return result;
    }

    std::vector<SentChar> decodePulses(const std::vector<Pulse>& pulses)
    {
        std::vector<SentChar> chars;
        size_t i = 0;
        while (i < pulses.size())
        {
            SentChar c{pulses[i].startUs, 0, false, 0, {pulses[i].widthUs}};
            int ones = 0;
            bool parity = true;
            size_t j = i + 1;
            for (uint32_t bit = 1; bit <= 10; ++bit)
            {
                const int64_t expected = static_cast<int64_t>(c.startUs) + bit * BitTime;
                bool zero = false;
                if (j < pulses.size() && std::llabs(static_cast<int64_t>(pulses[j].startUs) - expected) <= 20)
                {
                    zero = true;
                    c.maxBitOffsetUs =
                            std::max(c.maxBitOffsetUs,
                                     static_cast<int>(std::llabs(static_cast<int64_t>(pulses[j].startUs) - expected)));
                    c.widths.push_back(pulses[j].widthUs);
                    ++j;
                }
                if (bit <= 8 && !zero)
                {
                    c.value |= static_cast<uint8_t>(1u << (bit - 1));
                    ++ones;
                }
                if (bit == 9)
                {
                    if (zero)
                    {
                        parity = (ones % 2 == 0);
                    }
                    else
                    {
                        parity = (ones % 2 == 1);
                    }
                }
                if (bit == 10 && zero)
                {
                    parity = false; // stop bit must be 1
                }
            }
            c.parityOk = parity;
            chars.push_back(c);
            i = j;
        }
        return chars;
    }

    std::vector<SentChar> decodeTx()
    {
        return decodePulses(txPulses());
    }

    void remoteSend(const uint64_t startUs, const std::vector<uint8_t>& bytes)
    {
        for (size_t n = 0; n < bytes.size(); ++n)
        {
            const uint64_t charStart = startUs + n * CharBits * BitTime;
            const uint8_t b = bytes[n];
            int ones = 0;
            sim::remoteLow(charStart, PulseTime); // start bit
            for (uint32_t bit = 0; bit < 8; ++bit)
            {
                if (b & (1u << bit))
                {
                    ++ones;
                }
                else
                {
                    sim::remoteLow(charStart + (bit + 1) * BitTime, PulseTime);
                }
            }
            if (ones % 2 == 0) // even parity: parity bit 0
            {
                sim::remoteLow(charStart + 9 * BitTime, PulseTime);
            }
        }
    }

    std::vector<uint8_t> withChecksum(std::vector<uint8_t> tel)
    {
        uint8_t checksum = 0xff;
        for (const auto b: tel)
        {
            checksum ^= b;
        }
        tel.push_back(checksum);
        return tel;
    }

    void busTimerInterrupt(uint8_t timerNum);

    void startBus(const uint32_t echoDelayUs)
    {
        timertest::fresh();
        timertest::handlerHook = busTimerInterrupt;
        sim::connectBus(PIN_EIB_TX, PIN_EIB_RX, echoDelayUs);
        callback = TestCallback{};
        bus = std::make_unique<Bus>(&addrTables, timer16_1, PIN_EIB_RX, PIN_EIB_TX, CAP0, TIMER_MATCH_MAT0, &callback);
        bus->begin(OwnAddress);
        sim::advance(20000); // 42 bit times INIT + 50 bit times wait -> IDLE
    }

    void printChars(const char* title, const std::vector<SentChar>& chars)
    {
        std::printf("%s\n", title);
        for (size_t n = 0; n < chars.size(); ++n)
        {
            long long deltaUs = 0;
            if (n)
            {
                deltaUs = static_cast<long long>(chars[n].startUs - chars[n - 1].startUs);
            }
            std::printf("  #%zu t=%llu dt=%lld 0x%02x parity=%d maxOffset=%d widths:", n,
                        static_cast<uint64_t>(chars[n].startUs), deltaUs, chars[n].value, chars[n].parityOk,
                        chars[n].maxBitOffsetUs);
            for (const auto w: chars[n].widths)
            {
                std::printf(" %u", w);
            }
            std::printf("\n");
        }
    }

} // namespace bustest

using namespace bustest;

namespace
{

    // Duration of the timer interrupt handler of the bus before and after bus.cpp (busy wait), like
    // bus.cpp running from the flash with cache misses (up to about 40 us on the test board)
    uint32_t handlerBeforeUs = 0;
    uint32_t handlerAfterUs = 0;
    uint32_t captureHandlerAfterUs = 0; // additionally for capture events (own echo)

    void busyWaitUs(const uint32_t us)
    {
        const uint32_t endUs = static_cast<uint32_t>(timer_hw->timerawl) + us;
        while (static_cast<int32_t>(endUs - static_cast<uint32_t>(timer_hw->timerawl)) > 0)
        {
            // the handler is busy
        }
    }

} // namespace

namespace bustest
{

    // Interrupt handler of the bus timer (timer16_1), the other timers are not used
    void busTimerInterrupt(const uint8_t timerNum)
    {
        if (timerNum != TIMER16_1 || !bus)
        {
            return;
        }
        const bool capture = timer16_1.flag(CAP0);
        busyWaitUs(handlerBeforeUs);
        bus->timerInterruptHandler();
        busyWaitUs(handlerAfterUs);
        if (capture)
        {
            busyWaitUs(captureHandlerAfterUs);
        }
    }

} // namespace bustest

// The pins are configured by the timer emulation (pinMode of the bus pins has no own function)
void pinMode(uint32_t, uint32_t)
{}

// sblib/utils.h: TX pin that fatalError() switches off (fatalError() throws in the tests)
void setKNX_TX_Pin(int)
{}

uint32_t millis()
{
    return static_cast<uint32_t>(sim::now() / 1000);
}

namespace bustest
{

    std::vector<uint8_t> groupWrite()
    {
        return {0xBC, 0x00, 0x00, 0x00, GroupAddress, 0xE1, 0x00, 0x81};
    }

    std::vector<uint8_t> sendBuffer;

    std::vector<uint8_t> send(const std::vector<uint8_t>& tel)
    {
        sendBuffer = tel;
        sendBuffer.resize(32, 0);
        bus->sendTelegram(sendBuffer.data(), static_cast<uint16_t>(tel.size()));
        std::vector<uint8_t> expected = tel;
        expected[1] = OwnAddress >> 8;
        expected[2] = OwnAddress & 0xff;
        return withChecksum(expected);
    }

    std::vector<SentChar> runUntilSent(const size_t count, const uint64_t maxUs)
    {
        const uint64_t end = sim::now() + maxUs;
        while (sim::now() < end)
        {
            sim::advance(200);
            if (decodeTx().size() >= count)
            {
                sim::advance(11 * BitTime); // complete the last character
                return decodeTx();
            }
        }
        return decodeTx();
    }

    uint64_t endOfStopBit(const uint64_t charStartUs)
    {
        return charStartUs + 11 * BitTime;
    }

    void checkFrame(const std::vector<SentChar>& chars, const size_t first, const std::vector<uint8_t>& expected)
    {
        REQUIRE(chars.size() >= first + expected.size());
        for (size_t n = 0; n < expected.size(); ++n)
        {
            const SentChar& c = chars[first + n];
            INFO("character " << n);
            CHECK(c.value == expected[n]);
            CHECK(c.parityOk);
            CHECK(c.maxBitOffsetUs == 0);
            for (const auto w: c.widths)
            {
                CHECK(w == PulseTime);
            }
            if (n > 0)
            {
                CHECK(c.startUs - chars[first + n - 1].startUs == CharTimeUs);
            }
        }
    }

} // namespace bustest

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
        // the repetition starts at least 50 bit times after the acknowledge window
        CHECK(chars[k * expected.size()].startUs - endOfStopBit(chars[k * expected.size() - 1].startUs) >=
              50 * BitTime);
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

TEST_CASE("bus: a telegram with a wrong checksum is neither taken nor acknowledged", "[rp2350][bus]")
{
    startBus();
    auto rx = withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80});
    rx.back() ^= 0x01;
    remoteSend(sim::now() + 1000, rx);
    sim::advance(50000);
    CHECK_FALSE(bus->telegramReceived());
    CHECK(decodeTx().empty());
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
    // RX edge interrupt).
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

TEST_CASE("bus: a reflection after the pulse end during a long echo interrupt is no collision", "[rp2350][bus]")
{
    // The own echo of a 0 bit runs the handler longer than the pulse (38 us on the test board). The TX edge
    // interrupt ends the pulse in time; a reflection 1 us after the pulse end must still be ignored by bus.cpp
    // (REFLECTION_IGNORE_DELAY), i.e. its capture value must be relative to the counter reset at the pulse end.
    const std::vector<uint8_t> longTelegram = {0xBC, 0x00, 0x00, 0x00, 0x01, 0x64, 0x62, 0x41, 0x01, 0x0E, 0xE0};
    for (const uint32_t echoUs: {0u, 20u, 34u, 36u, 38u, 40u})
    {
        DYNAMIC_SECTION("echo handler " << echoUs << " us")
        {
            startBus();
            captureHandlerAfterUs = echoUs;
            sim::onPinChange(PIN_EIB_TX,
                             [](const bool level)
                             {
                                 if (!level)
                                 {
                                     sim::atHardware(sim::now() + 1, [] { sim::fallingEdge(PIN_EIB_RX); });
                                 }
                             });
            const auto expected = send(longTelegram);
            const auto chars = runUntilSent(expected.size());
            remoteSend(endOfStopBit(chars.back().startUs) + AckDelayUs, {0xCC});
            sim::advance(50000);
            captureHandlerAfterUs = 0;

            const auto all = decodeTx();
            CHECK(all.size() == expected.size()); // sent once
            checkFrame(all, 0, expected);
            CHECK(callback.lastSuccessful);
        }
    }
}

TEST_CASE("bus explore: send and receive timing", "[.explore]")
{
    startBus();
    uint8_t tel[16] = {0xBC, 0x00, 0x00, 0x00, GroupAddress, 0xE1, 0x00, 0x81};
    bus->sendTelegram(tel, 8);
    sim::advance(200000);
    printChars("send without ACK:", decodeTx());
    std::printf("finished=%d ok=%d\n", callback.finished, callback.lastSuccessful);

    startBus();
    const auto rx = withChecksum({0xB0, 0x11, 0x02, 0x11, 0x65, 0x60, 0x80});
    const uint64_t t0 = sim::now() + 1000;
    remoteSend(t0, rx);
    sim::advance(50000);
    const uint64_t endOfStop = t0 + (rx.size() - 1) * CharBits * BitTime + 11 * BitTime;
    printChars("receive, our ACK:", decodeTx());
    std::printf("end of last stop bit t=%llu, telegramReceived=%d len=%d\n", static_cast<uint64_t>(endOfStop),
                bus->telegramReceived(), bus->telegramLen);
}

TEST_CASE("Pause of an idle bus never waits for another IRQ", "[bus][pause]")
{
    using namespace bustest;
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

TEST_CASE("Pause waits with PRIMASK until a real timer IRQ makes the bus pausable", "[bus][pause]")
{
    using namespace bustest;
    using Boundary = sim::InterruptBoundary;
    const auto injection = GENERATE(Boundary::BeforeDisable, Boundary::Disabled, Boundary::BeforeWait);
    startBus();
    bus->resume(); // INIT cannot pause; the real timer callback changes it after the timeout.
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
                    sim::advance(5000); // real alarm source, pending until PRIMASK is cleared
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

TEST_CASE("Pause wakes for future and unrelated IRQs and rechecks the real bus condition", "[bus][pause]")
{
    using namespace bustest;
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

TEST_CASE("Pause with no enabled wake source is bounded by the simulator", "[bus][pause]")
{
    using namespace bustest;
    startBus();
    bus->resume();
    for (uint num = 0; num < IRQ_COUNT; ++num)
    {
        irq_set_enabled(num, false);
    }
    uint32_t waits = 0;
    sim::setInterruptBoundaryHook(
            [&](const sim::InterruptBoundary boundary)
            {
                if (boundary == sim::InterruptBoundary::BeforeWait)
                {
                    REQUIRE_FALSE(sim::interruptsEnabled());
                    REQUIRE(++waits <= 2);
                }
            });
    REQUIRE_THROWS_WITH(bus->pause(), "pico_sim: WFI without wake IRQ within 10000 us");
    // A real WFI would remain asleep; this exception is a host-test escape only.
    sim::setInterruptBoundaryHook({});
    enable_interrupts();
}

TEST_CASE("Pause preserves the enqueued telegram across pause and resume", "[bus][pause]")
{
    using namespace bustest;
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

TEST_CASE("Pause can wait for an enqueued telegram to finish", "[bus][pause]")
{
    using namespace bustest;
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

TEST_CASE("Pause rechecks its condition when WFI returns without an IRQ", "[bus][pause]")
{
    using namespace bustest;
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

TEST_CASE("Masked wait leaves a pending IRQ for the caller to dispatch", "[bus][pause]")
{
    timertest::fresh();
    static uint32_t calls = 0;
    calls = 0;
    irq_set_exclusive_handler(TIMER1_IRQ_3, [] { ++calls; });
    irq_set_enabled(TIMER1_IRQ_3, true);
    noInterrupts();
    irq_set_pending(TIMER1_IRQ_3);
    const uint64_t start = sim::now();
    waitForInterruptMasked();
    REQUIRE(sim::now() == start);
    REQUIRE_FALSE(sim::interruptsEnabled());
    REQUIRE(calls == 0);
    interrupts();
    REQUIRE(calls == 1);
    REQUIRE(sim::interruptsEnabled());
}

TEST_CASE("NVIC-disabled pending IRQ does not wake the masked wait model", "[bus][pause]")
{
    timertest::fresh();
    noInterrupts();
    irq_set_pending(TIMER1_IRQ_3); // NVIC enable bit deliberately remains clear
    REQUIRE_THROWS_WITH(waitForInterruptMasked(), "pico_sim: WFI without wake IRQ within 10000 us");
    REQUIRE_FALSE(sim::interruptsEnabled());
    interrupts();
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

    // Another device acknowledges our frames of groupWrite() with replies in turn, 15 bit times after the stop bit
    struct Acknowledger
    {
        std::vector<uint8_t> replies;
        uint64_t lastPulseStartUs = 0;

        void attach()
        {
            replies.clear();
            lastPulseStartUs = 0;
            sim::onPinChange(PIN_EIB_TX, [this](const bool level) { txChanged(level); });
        }

        void txChanged(const bool level)
        {
            if (!level)
            {
                return;
            }
            const uint64_t now = sim::now();
            // within a frame the next pulse follows within a character time, frames are 50 bit times apart
            const bool frameStart = lastPulseStartUs == 0 || now - lastPulseStartUs > CharTimeUs;
            lastPulseStartUs = now;
            if (!frameStart || replies.empty())
            {
                return;
            }
            const uint64_t lastCharStartUs = now + groupWrite().size() * CharTimeUs; // 9 characters with checksum
            remoteSend(endOfStopBit(lastCharStartUs) + AckDelayUs, {replies.front()});
            replies.erase(replies.begin());
        }
    };

    void startActivity(const Activity activity, Acknowledger& peer)
    {
        switch (activity)
        {
        case Activity::Restart:
            bus->resume();
            break;
        case Activity::Receive:
            remoteSend(sim::now() + 100, withChecksum({0xB0, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80}));
            break;
        case Activity::SendAcknowledged:
            peer.replies = {SB_BUS_ACK};
            send(groupWrite());
            break;
        case Activity::SendNoAcknowledge:
            send(groupWrite());
            break;
        }
    }

} // namespace

TEST_CASE("Pause returns in every phase of receiving and sending, the bus continues after resume", "[bus][pause]")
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
    static Acknowledger peer; // outlives the observer of the TX pin until the next simulation
    for (const auto& phase: phases)
    {
        DYNAMIC_SECTION(phase.name)
        {
            for (uint32_t pauseAtUs = 0; pauseAtUs <= phase.durationUs; pauseAtUs += phase.stepUs)
            {
                INFO("pause() " << pauseAtUs << " us after the start");
                startBus();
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
                peer.replies = {SB_BUS_ACK};
                send(groupWrite());
                sim::advance(50000);
                REQUIRE(callback.finished == 1);
                REQUIRE(callback.lastSuccessful);
            }
        }
    }
}
