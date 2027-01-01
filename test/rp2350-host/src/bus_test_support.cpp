/*
 *  bus_test_support.cpp - Helpers of the KNX bus host tests, see bus_test_support.h.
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
#include "sblib/io_pin_names.h"
#include "pico_sim.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr uint BUS0_LINE = 0;      // the line of sim::connectBus()
    constexpr uint8_t ACK_CHAR = 0xCC; // KNX 03_02_02 v01.03.03 2.2.7, Figure 37, p. 32: short acknowledgement ACK
} // namespace

namespace bustest
{

    TestAddrTables addrTables;
    TestCallback callback;
    std::unique_ptr<TestBus> bus;

    std::vector<Pulse> txPulses(const uint gpio)
    {
        std::vector<Pulse> result;
        const auto& log = sim::pinLog(gpio);
        for (size_t i = 0; i + 1 < log.size(); ++i)
        {
            if (log[i].level && !log[i + 1].level)
            {
                result.push_back({log[i].timeUs, static_cast<uint32_t>(log[i + 1].timeUs - log[i].timeUs)});
            }
        }
        return result;
    }

    std::vector<Pulse> txPulses()
    {
        return txPulses(PIN_EIB_TX);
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

    std::vector<SentChar> decodeTx(const uint gpio)
    {
        return decodePulses(txPulses(gpio));
    }

    void remoteSend(const uint line, const uint64_t startUs, const std::vector<uint8_t>& bytes)
    {
        for (size_t n = 0; n < bytes.size(); ++n)
        {
            const uint64_t charStart = startUs + n * CharBits * BitTime;
            const uint8_t b = bytes[n];
            int ones = 0;
            sim::remoteLow(line, charStart, PulseTime); // start bit
            for (uint32_t bit = 0; bit < 8; ++bit)
            {
                if (b & (1u << bit))
                {
                    ++ones;
                }
                else
                {
                    sim::remoteLow(line, charStart + (bit + 1) * BitTime, PulseTime);
                }
            }
            if (ones % 2 == 0) // even parity: parity bit 0
            {
                sim::remoteLow(line, charStart + 9 * BitTime, PulseTime);
            }
        }
    }

    void remoteSend(const uint64_t startUs, const std::vector<uint8_t>& bytes)
    {
        remoteSend(0, startUs, bytes);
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
        if (RX_INVERTED)
        {
            sim::invertLineRx(BUS0_LINE);
        }
        callback = TestCallback{};
        bus = std::make_unique<TestBus>(&addrTables, timer16_1, PIN_EIB_RX, PIN_EIB_TX, CAP0, TIMER_MATCH_MAT0,
                                        &callback);
        bus->begin(OwnAddress);
        sim::advance(BUS_IDLE_US); // 42 bit times INIT + 50 bit times wait -> IDLE
    }

    uint32_t handlerBeforeUs = 0;
    uint32_t handlerAfterUs = 0;

} // namespace bustest

namespace
{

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
        busyWaitUs(handlerBeforeUs);
        bus->timerInterruptHandler();
        busyWaitUs(handlerAfterUs);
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

    void checkAcknowledgeOnTime(const std::vector<SentChar>& chars, const uint64_t lastCharUs)
    {
        REQUIRE(chars.size() == 1);
        CHECK(chars.front().value == ACK_CHAR);
        const int64_t delayUs = static_cast<int64_t>(chars.front().startUs - endOfStopBit(lastCharUs));
        CHECK(std::llabs(delayUs - static_cast<int64_t>(AckDelayUs)) <= ACK_EDGE_TOLERANCE_US);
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

namespace bustest
{

    const BitOffset noOffset = [](size_t, uint32_t) { return 0; };

    uint64_t endOfStop(const uint64_t charStartUs)
    {
        return charStartUs + StopEndUs;
    }


    // Positions (0 start bit .. 9 parity bit) of the 0 bits of a character
    std::vector<uint32_t> zeroBits(const uint8_t value)
    {
        std::vector<uint32_t> zeros = {0};
        int ones = 0;
        for (uint32_t bit = 0; bit < 8; ++bit)
        {
            if (value & (1u << bit))
            {
                ++ones;
            }
            else
            {
                zeros.push_back(bit + 1);
            }
        }
        if (ones % 2 == 0) // even parity: parity bit 0
        {
            zeros.push_back(9);
        }
        return zeros;
    }

    // Another device sends the bytes with shifted bit edges; character n nominally at startUs + n * 1352 us
    void remoteSendTimed(const uint64_t startUs, const std::vector<uint8_t>& bytes, const BitOffset& offset,
                         const uint32_t pulseUs)
    {
        for (size_t n = 0; n < bytes.size(); ++n)
        {
            const int64_t charStart = static_cast<int64_t>(startUs + n * RemoteCharUs);
            for (const uint32_t k: zeroBits(bytes[n]))
            {
                const int o = offset(n, k);
                if (o != OmitBit)
                {
                    sim::remoteLow(static_cast<uint64_t>(charStart + static_cast<int64_t>(k * BitTime) + o), pulseUs);
                }
            }
        }
    }

    std::string hex(const std::vector<uint8_t>& bytes)
    {
        std::ostringstream s;
        s << std::hex << std::uppercase << std::setfill('0');
        for (size_t n = 0; n < bytes.size(); ++n)
        {
            if (n > 0)
            {
                s << ' ';
            }
            s << std::setw(2) << static_cast<int>(bytes[n]);
        }
        return s.str();
    }

    // The frame with the repeat flag cleared (repeated frame) and the checksum corrected
    std::vector<uint8_t> repeated(std::vector<uint8_t> frame)
    {
        frame[0] &= ~SB_TEL_REPEAT_FLAG;
        frame.pop_back();
        return withChecksum(frame);
    }

    // Telegrams of another device (1.1.2), with checksum
    std::vector<uint8_t> remoteGroupWrite(const uint8_t value)
    {
        return withChecksum({0xBC, 0x11, 0x02, 0x00, GroupAddress, 0xE1, 0x00, static_cast<uint8_t>(0x80 | value)});
    }

    std::vector<uint8_t> remoteConnect(const uint8_t control)
    {
        return withChecksum({control, 0x11, 0x02, OwnAddress >> 8, OwnAddress & 0xff, 0x60, 0x80});
    }
    // Main loop: run the simulation for us microseconds, the consumer polls every stepUs
    void runMain(Consumer& consumer, const uint64_t us, const uint32_t stepUs)
    {
        const uint64_t end = sim::now() + us;
        while (sim::now() < end)
        {
            sim::advance(std::min<uint64_t>(stepUs, end - sim::now()));
            consumer.poll();
        }
    }


} // namespace bustest
