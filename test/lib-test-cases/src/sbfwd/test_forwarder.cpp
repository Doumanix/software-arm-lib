/*
 * The forwarding of a line coupler between its two TP ports (Forwarder), on two lines of the bus line model
 *
 * The coupler of coupler_lines.h: 1.1.0 between the main line and the line 1.1. The cases send frames on one line and
 * check what the coupler acknowledges there and sends on the other line. The expected frames are written from the
 * flow charts of KNX 03_03_03 v02.01.01 2.4.2.4.5 and the frame layout of KNX 03_02_02, not taken from the code.
 * The cases exist only with the bus hooks of sbfwd_tp (preset x64_bus_options).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <cstdint>

#if defined(SBLIB_BUS_ACK_FILTER) && defined(SBLIB_BUS_SEND_RESULT) && defined(SBLIB_BUS_SEND_KEEP_SOURCE)

#   include "coupler_lines.h"

#   include <catch.hpp> // If possible, include catch.hpp as last header

using namespace coupler_lines;
using F = Mask0701Fixture;

namespace
{
    constexpr uint8_t PLACES = 4;                //!< places of each queue in most cases
    constexpr size_t TRANSMISSIONS_WITH_NAK = 4; //!< the frame and nak_retry = 3 repetitions (see the NAK case)
    constexpr uint16_t GROUP_SECOND = 0x0A03;    //!< 1/2/3, a second group of the filter table
} // namespace

TEST_CASE("Forwarder: a group frame of the filter table is routed both ways, another one is blocked",
          "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);

    // Figure 5 (p. 18): filter table positive, hop count 6: ROUTE_DECREMENTED, acknowledged on the first side
    const Data down = groupWrite(ON_MAIN_LINE, GROUP_ROUTED);
    lines.onMainLine(down);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(down, HOP_COUNT_5)});

    const Data up = groupWrite(ON_LINE, GROUP_ROUTED);
    lines.onLine(up);
    CHECK(acknowledges(lines.lineModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel) == std::vector<Data>{routed(up, HOP_COUNT_5)});

    // filter table negative: IGNORE_TOTALLY, no acknowledge and nothing on the other side
    lines.onMainLine(groupWrite(ON_MAIN_LINE, GROUP_BLOCKED));
    CHECK(acknowledges(lines.mainModel).empty());
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel).empty());
}

TEST_CASE("Forwarder: an individual frame goes down to the line and back up", "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);

    // Main Line to Line (Figure 6, p. 20): ZS of the destination is the own one, D is not 0: ROUTE_DECREMENTED
    const Data down = deviceDescriptorRead(ON_MAIN_LINE, ON_LINE);
    lines.onMainLine(down);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(down, HOP_COUNT_5)});

    // Line to Main Line (Figure 8, p. 21): the destination is outside the line: ROUTE_DECREMENTED
    const Data up = deviceDescriptorRead(ON_LINE, ON_MAIN_LINE);
    lines.onLine(up);
    CHECK(acknowledges(lines.lineModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel) == std::vector<Data>{routed(up, HOP_COUNT_5)});

    // counter-check, Figure 6: a destination on another line is ignored totally on the main line
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, ON_OTHER_LINE));
    CHECK(acknowledges(lines.mainModel).empty());
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel).empty());
}

TEST_CASE("Forwarder: a broadcast frame is routed and reaches the own management", "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    f.bcu->layerStatus() |= BCU_STATUS_PROGRAMMING_MODE;
    REQUIRE(f.bcu->programmingMode());

    // Figure 14 (p. 26): ROUTE_DECREMENTED and FORWARD_LOCALLY. A device in programming mode answers
    // A_IndividualAddress_Read (KNX 03_03_07 v02.01.01 3.2.3, p. 19), so the answer shows the own management.
    const Data broadcast = individualAddressRead(ON_MAIN_LINE);
    lines.onMainLine(broadcast);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(broadcast, HOP_COUNT_5)});
    const std::vector<Data> answers = dataFrames(lines.mainModel);
    REQUIRE(answers.size() == 1);
    CHECK((answers.front()[APCI_HIGH_INDEX] & APCI_HIGH_Msk) == INDIVIDUAL_ADDRESS_READ_HIGH);
    CHECK(answers.front()[APCI_LOW_INDEX] == INDIVIDUAL_ADDRESS_RESPONSE_LOW);
}

TEST_CASE("Forwarder: the hop count of a routed frame", "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);

    // 2.4.2.4.5.2.2 (p. 17): the network layer decrements the hop count 7 as well
    const Data seven = groupWrite(ON_MAIN_LINE, GROUP_ROUTED, HOP_COUNT_7);
    lines.onMainLine(seven);
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(seven, HOP_COUNT_6)});

    // hop count 0: IGNORE_ACKED, acknowledged but not routed
    lines.onMainLine(groupWrite(ON_MAIN_LINE, GROUP_ROUTED, HOP_COUNT_0));
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel).empty());
}

TEST_CASE("Forwarder: a busy port keeps the frame in the queue and sends it later", "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.filterTable.set(GROUP_SECOND, true);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    const Data first = groupWrite(ON_MAIN_LINE, GROUP_ROUTED);
    const Data second = groupWrite(ON_MAIN_LINE, GROUP_SECOND);

    // the line does not run meanwhile: the port of the line still sends the first frame when the second comes
    lines.onMainLine(first);
    lines.mainLoop();
    lines.onMainLine(second);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    REQUIRE(lines.lineModel.runUntilQuiet(QUIET_LIMIT_US));
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(first, HOP_COUNT_5)});

    // the port is free again: the next pass of the main loop sends the second frame
    lines.lineModel.clearSent();
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(second, HOP_COUNT_5)});
}

TEST_CASE("Forwarder: a port busy with a frame of the own device keeps the routed frame", "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);

    // the BCU answers a frame to the own address (Figure 6, p. 20: FORWARD_LOCALLY) on the main line, which does not
    // run meanwhile: its bus is busy with the answer when a frame from the line comes to route there
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    lines.mainLoop();
    const Data up = groupWrite(ON_LINE, GROUP_ROUTED);
    lines.onLine(up);
    CHECK(acknowledges(lines.lineModel) == Data{TP1_ACK});
    lines.mainLoop();
    REQUIRE(lines.mainModel.runUntilQuiet(QUIET_LIMIT_US));
    const std::vector<Data> answered = dataFrames(lines.mainModel);
    REQUIRE(answered.size() == 1);
    CHECK(answered.front() != routed(up, HOP_COUNT_5));

    // the main line is free again: the routed frame follows
    lines.mainModel.clearSent();
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel) == std::vector<Data>{routed(up, HOP_COUNT_5)});
}

TEST_CASE("Forwarder: a frame with NAK is repeated by the data link layer only", "[sbfwd][forwarder]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.filterTable.set(GROUP_SECOND, true);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_NAK);
    const Data first = groupWrite(ON_MAIN_LINE, GROUP_ROUTED);

    // NAK: the data link layer repeats the frame nak_retry times (KNX 03_02_02 v01.03.03 2.4.2, p. 40), 3 by default
    // (KNX 03_05_01 v01.10.01 4.3.3, p. 44); a repetition has the repeat flag 0 (Figure 28, p. 26)
    lines.onMainLine(first);
    lines.mainLoop();
    lines.runLines();
    const std::vector<Data> sent = dataFrames(lines.lineModel);
    REQUIRE(sent.size() == TRANSMISSIONS_WITH_NAK);
    CHECK(sent.front() == routed(first, HOP_COUNT_5));
    Data repeated = routed(first, HOP_COUNT_5);
    repeated.front() &= static_cast<uint8_t>(~CONTROL_NOT_REPEATED_Msk);
    repeated = BusLineModel::withChecksum(Data(repeated.begin(), repeated.end() - 1));
    CHECK(sent.back() == repeated);

    // the forwarder sends it no more and goes on with the next frame
    lines.lineModel.clearSent();
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel).empty());
    lines.lineModel.answerWith(TP1_ACK);
    const Data second = groupWrite(ON_MAIN_LINE, GROUP_SECOND);
    lines.onMainLine(second);
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(second, HOP_COUNT_5)});
}

#endif
