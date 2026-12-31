/*
 *  test_bus_extra_shared_pio.cpp - Host tests of two further buses in one PIO block (CMake option SBLIB_BUS_COUNT 3,
 *                                  sblib/src/rp2350/bus_extra.cpp): bus 1 and bus 2 both in PIO1 share the programs
 *                                  that the first of them loaded there; the programs stay until the last of them ends.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "bus_test_support.h"

#include "sblib/eib/bus.h"
#include "sblib/extra_bus.h"
#include "sblib/io_pin_names.h"

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

#include <hardware/pio.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace bustest;

namespace
{
    // The pins of the further lines, as in test_bus_extra.cpp: line B RX 1 / TX 0, line C RX 3 / TX 2
    constexpr uint32_t LINE_B_RX = GPIO1;
    constexpr uint32_t LINE_B_TX = GPIO0;
    constexpr uint32_t LINE_C_RX = GPIO3;
    constexpr uint32_t LINE_C_TX = GPIO2;
    constexpr uint16_t LINE_B_ADDRESS = 0x1201; // 1.2.1
    constexpr uint16_t LINE_C_ADDRESS = 0x1301; // 1.3.1
    constexpr uint32_t ECHO_DELAY_US = 2;       // as startBus()
    constexpr uint64_t FRAME_RUN_US = 40000;    // a standard frame and its acknowledge with room

    // KNX 03_02_02 v01.03.03 2.2.7, Figure 37, p. 32: short acknowledgement ACK
    constexpr uint8_t ACK_CHAR = 0xCC;

    // Both further buses in PIO1: bus 1 begins first and loads the programs there, bus 2 runs them as well
    ExtraBusTimer timerLineB(TIMER_BUS1, pio1, LINE_B_RX, LINE_B_TX);
    ExtraBusTimer timerLineC(TIMER_BUS2, pio1, LINE_C_RX, LINE_C_TX);

    TestAddrTables tablesB;
    TestAddrTables tablesC;
    TestCallback callbackB;
    TestCallback callbackC;
    std::unique_ptr<TestBus> busB;
    std::unique_ptr<TestBus> busC;
    uint simLineC = 0;

    /** Fresh simulation with bus 0 (startBus()), bus 1 and then bus 2, each on its line, all idle */
    void startBuses()
    {
        timerLineB.end();
        timerLineC.end();
        startBus(ECHO_DELAY_US);
        static_cast<void>(sim::connectLine(LINE_B_TX, LINE_B_RX, ECHO_DELAY_US));
        simLineC = sim::connectLine(LINE_C_TX, LINE_C_RX, ECHO_DELAY_US);
        callbackB = TestCallback{};
        callbackC = TestCallback{};
        busB = std::make_unique<TestBus>(&tablesB, timerLineB, LINE_B_RX, LINE_B_TX, CAP0, TIMER_MATCH_MAT0,
                                         &callbackB);
        busC = std::make_unique<TestBus>(&tablesC, timerLineC, LINE_C_RX, LINE_C_TX, CAP0, TIMER_MATCH_MAT0,
                                         &callbackC);
        busB->begin(LINE_B_ADDRESS);
        busC->begin(LINE_C_ADDRESS);
        sim::advance(BUS_IDLE_US);
    }

} // namespace

BUS_TIMER_INTERRUPT_HANDLER(TIMER_BUS1_IRQHandler, (*busB))
BUS_TIMER_INTERRUPT_HANDLER(TIMER_BUS2_IRQHandler, (*busC))

TEST_CASE("several buses in one PIO block: the programs stay until the last bus there ends", "[rp2350][bus][extra]")
{
    startBuses();
    // The programs once in PIO1, as many words as bus 0 has in PIO0
    const uint32_t programWords = sim::pioProgramWordsUsed(pio0);
    REQUIRE(programWords > 0);
    CHECK(sim::pioProgramWordsUsed(pio1) == programWords);

    // Bus 1, which loaded them, ends: bus 2 keeps the programs and receives on
    timerLineB.end();
    CHECK(sim::pioProgramWordsUsed(pio1) == programWords);
    const std::vector<uint8_t> frame = remoteGroupWrite(1);
    const uint64_t startUs = sim::now() + REMOTE_START_DELAY_US;
    remoteSend(simLineC, startUs, frame);
    sim::advance(FRAME_RUN_US);
    REQUIRE(busC->telegramReceived());
    CHECK(std::vector<uint8_t>(busC->telegram, busC->telegram + busC->telegramLen) == frame);
    const std::vector<SentChar> chars = decodeTx(LINE_C_TX);
    REQUIRE(chars.size() == 1);
    CHECK(chars[0].value == ACK_CHAR);
    const uint64_t lastCharUs = startUs + (frame.size() - 1) * RemoteCharUs;
    const int64_t delayUs = static_cast<int64_t>(chars[0].startUs - endOfStopBit(lastCharUs));
    CHECK(std::llabs(delayUs - static_cast<int64_t>(AckDelayUs)) <= AckSlotToleranceUs);

    // Bus 2, the last bus in PIO1, ends: no instruction word of PIO1 stays in use
    timerLineC.end();
    CHECK(sim::pioProgramWordsUsed(pio1) == 0);
    CHECK(sim::pioProgramWordsUsed(pio0) == programWords); // bus 0 keeps its own
}
