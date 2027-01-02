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

#include <algorithm>
#include <cstddef>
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
    constexpr uint8_t NO_ANSWER = 0;              //!< the other device does not acknowledge (BusLineModel::answerWith)
    constexpr size_t FIRST_SENDING = 1;           //!< the frame itself, before the repetitions
    // The repetitions of a repeated frame (KNX 03_05_01 v01.10.01 4.5.5, p. 93), of the own frames of the BCU by
    // default 3 without an acknowledge (NACK_RETRY_DEFAULT of bus_const.h)
    constexpr size_t BUSY_REPETITIONS = 6;
    constexpr size_t NACK_REPETITIONS = 3;
    constexpr size_t DEFAULT_BUSY_REPETITIONS = 3; //!< of the own frames: BUSY_RETRY_DEFAULT of bus_const.h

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

TEST_CASE("TP port: a routed frame is repeated by the repetition bit of the side it came from",
          "[sbfwd][tpPort][repeat]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 93) and 4.5.6 (p. 94): 1 = repeated in case of transmission errors, "up to 6
    // times for BUSY acknowledged frames and up to 3 times for other acknowledged or not acknowledged frames" (d),
    // 0 = no repetition. The properties of the side on which the frame was received apply (PID_MAIN_* for the
    // primary side, p. 92).
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    CouplerNetworkLayer::Parameters parameters;
    parameters.deviceObjectLoaded = true;
    parameters.filterTableLoaded = true;
    const Data group = groupWrite(ON_MAIN_LINE, GROUP_ROUTED);
    const Data individual = deviceDescriptorRead(ON_MAIN_LINE, ON_LINE);
    const Data broadcast = individualAddressRead(ON_MAIN_LINE);

    /** The frames on the line for @p frame from the main line, the line answering with @p answer */
    const auto framesOnLine = [&lines, &parameters](const Data& frame, const uint8_t answer)
    {
        lines.layer.setParameters(parameters);
        lines.lineModel.answerWith(answer);
        lines.onMainLine(frame);
        lines.mainLoop();
        lines.runLines();
        lines.mainLoop();
        return dataFrames(lines.lineModel).size();
    };

    SECTION("the defaults repeat 3 times without an acknowledge and 6 times after BUSY")
    {
        CHECK(framesOnLine(group, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
        CHECK(framesOnLine(group, TP1_BUSY) == FIRST_SENDING + BUSY_REPETITIONS);
        CHECK(framesOnLine(individual, TP1_NAK) == FIRST_SENDING + NACK_REPETITIONS);
        CHECK(framesOnLine(broadcast, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
    }
    SECTION("GROUP_REPEAT = 0 of the primary side")
    {
        parameters.fromPrimary.groupRepeat = false;
        CHECK(framesOnLine(group, NO_ANSWER) == FIRST_SENDING);
        CHECK(framesOnLine(group, TP1_BUSY) == FIRST_SENDING);
        CHECK(framesOnLine(individual, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
    }
    SECTION("PHYS_REPEAT = 0 of the primary side")
    {
        parameters.fromPrimary.physRepeat = false;
        CHECK(framesOnLine(individual, NO_ANSWER) == FIRST_SENDING);
        CHECK(framesOnLine(group, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
    }
    SECTION("BROADCAST_REPEAT = 0 of the primary side")
    {
        parameters.fromPrimary.broadcastRepeat = false;
        CHECK(framesOnLine(broadcast, NO_ANSWER) == FIRST_SENDING);
        CHECK(framesOnLine(group, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
    }
    SECTION("the bits of the secondary side do not apply to frames from the primary side")
    {
        parameters.fromSecondary.groupRepeat = false;
        parameters.fromSecondary.physRepeat = false;
        parameters.fromSecondary.broadcastRepeat = false;
        CHECK(framesOnLine(group, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
        CHECK(framesOnLine(individual, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
        CHECK(framesOnLine(broadcast, NO_ANSWER) == FIRST_SENDING + NACK_REPETITIONS);
    }
}

TEST_CASE("TP port: after a routed frame without repetitions the BCU repeats its own frames again",
          "[sbfwd][tpPort][repeat]")
{
    F f;
    CouplerLines<PLACES> lines(f);
    lines.lineModel.answerWith(TP1_ACK);
    CouplerNetworkLayer::Parameters parameters;
    parameters.deviceObjectLoaded = true;
    parameters.filterTableLoaded = true;
    parameters.fromSecondary.groupRepeat = false;
    lines.layer.setParameters(parameters);

    // a group frame from the line to the main line without repetitions (GROUP_REPEAT = 0 of the secondary side)
    lines.mainModel.answerWith(NO_ANSWER);
    lines.onLine(groupWrite(ON_LINE, GROUP_ROUTED));
    lines.mainLoop();
    lines.runLines();
    lines.mainLoop();
    CHECK(dataFrames(lines.mainModel).size() == FIRST_SENDING);

    // the answer of the own management on the same bus gets the default repetitions of the data link layer again
    // (BUSY_RETRY_DEFAULT, NACK_RETRY_DEFAULT): 3 without an acknowledge
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel).size() == FIRST_SENDING + NACK_REPETITIONS);
}

TEST_CASE("TP port: a frame of the own device sent before the coupler loop has the default repetitions",
          "[sbfwd][tpPort][repeat]")
{
    // The main loop of the sblib runs BcuBase::loop before loop() of the application, so the own device may send
    // its next frame before the Forwarder asks the port for the result of the routed frame. The repetitions of
    // the own frame are those of the data link layer (BUSY_RETRY_DEFAULT, NACK_RETRY_DEFAULT of bus_const.h), not
    // those of the routed frame (KNX 03_05_01 v01.10.01 4.5.5, p. 93, applies only to routed frames).
    F f;
    CouplerLines<PLACES> lines(f);
    lines.lineModel.answerWith(TP1_ACK);
    CouplerNetworkLayer::Parameters parameters;
    parameters.deviceObjectLoaded = true;
    parameters.filterTableLoaded = true;
    Bus& bus = *f.bcu->bus;
    const Data own = groupWrite(COUPLER, GROUP_ROUTED);
    uint8_t buffer[TelegramBufferSize] = {};

    SECTION("after a routed frame without repetitions")
    {
        parameters.fromSecondary.groupRepeat = false;
        lines.layer.setParameters(parameters);
        lines.mainModel.answerWith(NO_ANSWER);
        lines.onLine(groupWrite(ON_LINE, GROUP_ROUTED));
        lines.mainLoop();
        lines.runLines();
        REQUIRE(dataFrames(lines.mainModel).size() == FIRST_SENDING);
        lines.mainModel.clearSent();
        std::copy(own.begin(), own.end(), buffer);
        bus.sendTelegram(buffer, static_cast<uint16_t>(own.size()));
        lines.runLines();
        CHECK(dataFrames(lines.mainModel).size() == FIRST_SENDING + NACK_REPETITIONS);
    }
    SECTION("after a routed frame with 6 repetitions after BUSY")
    {
        lines.layer.setParameters(parameters);
        lines.mainModel.answerWith(TP1_BUSY);
        lines.onLine(groupWrite(ON_LINE, GROUP_ROUTED));
        lines.mainLoop();
        lines.runLines();
        REQUIRE(dataFrames(lines.mainModel).size() == FIRST_SENDING + BUSY_REPETITIONS);
        lines.mainModel.clearSent();
        std::copy(own.begin(), own.end(), buffer);
        bus.sendTelegram(buffer, static_cast<uint16_t>(own.size()));
        lines.runLines();
        CHECK(dataFrames(lines.mainModel).size() == FIRST_SENDING + DEFAULT_BUSY_REPETITIONS);
    }
}

TEST_CASE("TP port: PHYS_IACK = 3 refuses a frame to the coupler on the line that holds its address",
          "[sbfwd][tpPort][acknowledge]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 93): PHYS_IACK 3, all frames in point-to-point communication mode get NACK,
    // "the Coupler shall be protected too". The bus of the main line holds the address of the coupler.
    F f;
    CouplerLines<PLACES> lines(f);
    lines.mainModel.answerWith(TP1_ACK);
    lines.lineModel.answerWith(TP1_ACK);
    CouplerNetworkLayer::Parameters parameters;
    parameters.deviceObjectLoaded = true;
    parameters.filterTableLoaded = true;
    parameters.fromPrimary.physAck = PhysAck::Nack;
    lines.layer.setParameters(parameters);

    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    CHECK(acknowledges(lines.mainModel) == Data{TP1_NAK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel).empty()); // the management does not answer
    CHECK(dataFrames(lines.lineModel).empty());

    // counter-check: PHYS_IACK 1 (normal mode, d), the management answers (KNX 03_03_07 v02.01.01 2.1 Table 1, p. 10)
    parameters.fromPrimary.physAck = PhysAck::Normal;
    lines.layer.setParameters(parameters);
    lines.onMainLine(deviceDescriptorRead(ON_MAIN_LINE, COUPLER));
    CHECK(acknowledges(lines.mainModel) == Data{TP1_ACK});
    lines.mainLoop();
    lines.runLines();
    CHECK(dataFrames(lines.mainModel).size() == FIRST_SENDING);
}

#endif
