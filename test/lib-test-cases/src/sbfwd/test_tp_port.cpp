/*
 * The TP port of a coupler (TpPort): its acknowledge in the bus interrupt and the frames that reach the BCU of its bus
 *
 * The coupler of coupler_lines.h: 1.1.0 between the main line and the line 1.1, the port of the main line on the bus
 * of the BCU. The cases see only public things: the acknowledges on the line, the frames that the BCU answers and the
 * receive queue of the bus of the BCU (Bus::telegramReceived, Bus::telegramHeld). The expected values are written
 * from KNX 03_03_03 v02.01.01 and KNX 03_03_07 v02.01.01, not taken from the code.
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
    constexpr uint8_t PLACES = 4;                 //!< places of each queue
    constexpr uint8_t ONE_PLACE = 1;              //!< a queue that is full with the frame being sent
    constexpr uint16_t GROUP_SECOND = 0x0A03;     //!< 1/2/3, a second group of the filter table
    constexpr uint8_t SOURCE_HIGH_INDEX = 1;      //!< octets 1 and 2: source address (KNX 03_02_02 Figure 30, p. 27)
    constexpr uint8_t DESTINATION_HIGH_INDEX = 3; //!< octets 3 and 4: destination address

    /** The address in the two octets of @p octets from @p index on */
    uint16_t address(const Data& octets, const uint8_t index)
    {
        return static_cast<uint16_t>((octets[index] << BITS_PER_OCTET) | octets[index + 1]);
    }
} // namespace

TEST_CASE("TP port: a frame to the own address reaches the transport layer", "[sbfwd][tpPort]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);

    // Figure 6 (p. 20): the own address (ZS own, D = 0) is FORWARD_LOCALLY, not routed. The own management answers
    // A_DeviceDescriptor_Read with A_DeviceDescriptor_Response (KNX 03_03_07 v02.01.01 2.1 Table 1, p. 10).
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    const std::vector<Data> answers = dataFrames(lines.mainModel);
    REQUIRE(answers.size() == 1);
    CHECK(address(answers.front(), SOURCE_HIGH_INDEX) == COUPLER);
    CHECK(address(answers.front(), DESTINATION_HIGH_INDEX) == ON_MAIN_LINE);
    CHECK((answers.front()[APCI_HIGH_INDEX] & APCI_HIGH_Msk) == DEVICE_DESCRIPTOR_READ_HIGH);
    CHECK(answers.front()[APCI_LOW_INDEX] == DEVICE_DESCRIPTOR_RESPONSE_LOW);
    CHECK(dataFrames(lines.lineModel).empty());
}

TEST_CASE("TP port: a frame to route does not reach the transport layer", "[sbfwd][tpPort]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    Bus& bus = *f.bcu->bus;

    // Figure 6 (p. 20): a device of the line is routed, the frame is acknowledged on the main line
    const Data foreign = deviceDescriptorRead(ON_MAIN_LINE, ON_LINE);
    lines.onMainLine(foreign);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    // the bus holds it for the coupler: the BCU does not see it, also if its loop runs first
    REQUIRE(bus.telegramHeld());
    CHECK_FALSE(bus.telegramReceived());
    f.bcu->loop();
    CHECK(bus.telegramHeld());
    // the coupler routes it and drops it: the BCU never gets it
    lines.forwarder.loop();
    CHECK_FALSE(bus.telegramHeld());
    CHECK_FALSE(bus.telegramReceived());
    f.bcu->loop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel).empty());
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(foreign, HOP_COUNT_5)});
}

TEST_CASE("TP port: the frames routed to a failed line wait until the application reports it back", "[sbfwd][tpPort]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    CHECK_FALSE(lines.linePort.mediumFailure());
    lines.linePort.setMediumFailure(true);
    CHECK(lines.linePort.mediumFailure());
    CHECK_FALSE(lines.mainPort.mediumFailure());

    // Figure 5 (p. 18): a group of the filter table is routed, acknowledged on the main line and queued
    const Data frame = groupWrite(ON_MAIN_LINE, GROUP_ROUTED);
    lines.onMainLine(frame);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel).empty());

    // 2.4.2.1.2 (p. 11) asks nothing for the queue of a coupler on a failed medium: the frame is kept and sent later
    lines.linePort.setMediumFailure(false);
    CHECK_FALSE(lines.linePort.mediumFailure());
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(frame, HOP_COUNT_5)});
}

TEST_CASE("TP port: a frame to route gets BUSY while the queue of the other side is full", "[sbfwd][tpPort]")
{
    F f;
    CouplerLines<ONE_PLACE> lines(f);
    lines.filterTable.set(GROUP_SECOND, true);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    const Data first = groupWrite(ON_MAIN_LINE, GROUP_ROUTED);
    const Data second = groupWrite(ON_MAIN_LINE, GROUP_SECOND);

    // the line does not run meanwhile: the one place holds the first frame while it is sent
    lines.onMainLine(first);
    lines.mainLoop();
    // BUSY concerning the routing outweighs the ACK (KNX 03_03_03 v02.01.01 2.4.2.4.4 Table 1, EXAMPLE 1, p. 14);
    // the frame is not taken, the sender repeats it
    lines.onMainLine(second);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_BUSY});
    CHECK_FALSE(f.bcu->bus->telegramHeld());
    // counter-check: a frame that is not routed keeps its acknowledge, here none (Figure 5, p. 18)
    lines.onMainLine(groupWrite(ON_MAIN_LINE, GROUP_BLOCKED));
    CHECK(acknowledges(lines.mainModel).empty());

    // the first frame is sent, the place is free: the second frame, sent again, is taken and routed
    REQUIRE(lines.lineModel.runUntilQuiet(QUIET_LIMIT_US));
    lines.mainLoop();
    lines.onMainLine(second);
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.lineModel) == std::vector<Data>{routed(second, HOP_COUNT_5)});
}

TEST_CASE("TP port: end() leaves no held frame behind", "[sbfwd][tpPort]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    Bus& bus = *f.bcu->bus;

    // a frame to route waits held for the coupler (Figure 6, p. 20), then the port ends before it routes it
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, ON_LINE));
    REQUIRE(bus.telegramHeld());
    lines.mainPort.end();
    CHECK_FALSE(bus.telegramHeld());

    // without the port the BCU works as a classic device: it discards that frame and answers one to its own address
    // (KNX 03_03_07 v02.01.01 2.1 Table 1, p. 10)
    f.bcu->loop();
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    f.bcu->loop();
    REQUIRE(lines.mainModel.runUntilQuiet(QUIET_LIMIT_US));
    const std::vector<Data> answers = dataFrames(lines.mainModel);
    REQUIRE(answers.size() == 1);
    CHECK(address(answers.front(), SOURCE_HIGH_INDEX) == COUPLER);
    CHECK(answers.front()[APCI_LOW_INDEX] == DEVICE_DESCRIPTOR_RESPONSE_LOW);
}

TEST_CASE("TP port: the result of a sending stays when the BCU sends later", "[sbfwd][tpPort]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);

    // a frame from the line is routed to the main line (Figure 8, p. 21) and acknowledged there
    lines.onLine(groupWrite(ON_LINE, GROUP_ROUTED));
    lines.mainLoop();
    lines.runLines();
    REQUIRE(lines.mainPort.sendResult() == PortSendResult::Confirmed);

    // then the BCU answers a frame to the own address on the same bus: the result of the port stays confirmed
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    lines.mainLoop();
    lines.runLines();
    REQUIRE(dataFrames(lines.mainModel).size() == 1);
    CHECK(lines.mainPort.sendResult() == PortSendResult::Confirmed);
    CHECK_FALSE(lines.mainPort.busy());
}

#endif
