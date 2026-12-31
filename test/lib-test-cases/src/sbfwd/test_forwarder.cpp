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

    /**
     * A port whose received frames, busy state, sending result and refusal the case sets, for the results of
     * sending that the bus line model does not produce (NotSent, Lost) or not on demand
     */
    class ScriptedPort : public ForwardingPort
    {
    public:
        explicit ScriptedPort(const PortSide portSide) :
            ForwardingPort(portSide)
        {}

        bool send(const uint8_t* frame, const uint16_t length) override
        {
            if (refuse)
            {
                return false;
            }
            sent.emplace_back(frame, frame + length);
            result = PortSendResult::Pending;
            return true;
        }

        [[nodiscard]] ReceivedFrame received() const override
        {
            ReceivedFrame frame;
            if (!incoming.empty())
            {
                frame.octets = incoming.front().data();
                frame.length = static_cast<uint16_t>(incoming.front().size());
            }
            return frame;
        }

        void discardReceived() override { incoming.erase(incoming.begin()); }

        [[nodiscard]] bool busy() const override { return result == PortSendResult::Pending; }

        [[nodiscard]] PortSendResult sendResult() const override { return result; }

        [[nodiscard]] bool mediumFailure() const override { return failed; }

        std::vector<Data> incoming;                   //!< the frames the port hands out, oldest first
        std::vector<Data> sent;                       //!< the frames taken by send()
        PortSendResult result = PortSendResult::None; //!< the result of the frame taken last
        bool refuse = false;                          //!< send() refuses every frame although the port is free
        bool failed = false;                          //!< the medium of the port has failed
    };

    /** The network layer of the coupler 1.1.0 with GROUP_ROUTED and GROUP_SECOND in its filter table, two ports */
    struct ScriptedCoupler
    {
        ScriptedCoupler() :
            layer(filterTable),
            toPrimary(toPrimaryPlaces),
            toSecondary(toSecondaryPlaces),
            forwarder(layer, primary, secondary, toPrimary, toSecondary)
        {
            filterTable.set(GROUP_ROUTED, true);
            filterTable.set(GROUP_SECOND, true);
            CouplerNetworkLayer::Parameters parameters;
            parameters.deviceObjectLoaded = true;
            parameters.filterTableLoaded = true;
            layer.setParameters(parameters);
            layer.setOwnAddress(COUPLER);
        }

        GroupFilterTable filterTable;
        CouplerNetworkLayer layer;
        ScriptedPort primary{PortSide::Primary};
        ScriptedPort secondary{PortSide::Secondary};
        QueuedFrame toPrimaryPlaces[PLACES];
        QueuedFrame toSecondaryPlaces[PLACES];
        FrameQueue toPrimary;
        FrameQueue toSecondary;
        Forwarder forwarder;
    };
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

// The results of the sending of a routed frame. Both group frames come from the main line with hop count 6 and are
// routed to the line with hop count 5 (Figure 5, p. 18; ROUTE_DECREMENTED, 2.4.2.4.5.1, p. 14).

TEST_CASE("Forwarder: a frame that was not sent at all is sent again", "[sbfwd][forwarder]")
{
    ScriptedCoupler coupler;
    coupler.primary.incoming = {groupWrite(ON_MAIN_LINE, GROUP_ROUTED), groupWrite(ON_MAIN_LINE, GROUP_SECOND)};
    const Data first = groupWrite(ON_MAIN_LINE, GROUP_ROUTED, HOP_COUNT_5);

    coupler.forwarder.loop();
    REQUIRE(coupler.secondary.sent == std::vector<Data>{first});
    // NotSent: another attempt after the collision (KNX 03_02_02 v01.03.03 2.3.1, p. 35), the same frame again
    coupler.secondary.result = PortSendResult::NotSent;
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent == std::vector<Data>{first, first});
}

TEST_CASE("Forwarder: after a frame that was lost or not confirmed the next one follows", "[sbfwd][forwarder]")
{
    // Lost: discarded by the port or result not known; NotConfirmed: the data link layer has repeated it nak_retry or
    // busy_retry times (KNX 03_02_02 v01.03.03 2.4.2, p. 40). Neither is sent again.
    const PortSendResult result = GENERATE(PortSendResult::Lost, PortSendResult::NotConfirmed);
    ScriptedCoupler coupler;
    coupler.primary.incoming = {groupWrite(ON_MAIN_LINE, GROUP_ROUTED), groupWrite(ON_MAIN_LINE, GROUP_SECOND)};
    const Data first = groupWrite(ON_MAIN_LINE, GROUP_ROUTED, HOP_COUNT_5);
    const Data second = groupWrite(ON_MAIN_LINE, GROUP_SECOND, HOP_COUNT_5);

    coupler.forwarder.loop();
    REQUIRE(coupler.secondary.sent == std::vector<Data>{first});
    coupler.secondary.result = result;
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent == std::vector<Data>{first, second});
}

TEST_CASE("Forwarder: a frame that a free port refuses is dropped", "[sbfwd][forwarder]")
{
    ScriptedCoupler coupler;
    coupler.primary.incoming = {groupWrite(ON_MAIN_LINE, GROUP_ROUTED), groupWrite(ON_MAIN_LINE, GROUP_SECOND)};
    coupler.secondary.refuse = true;

    // the port is free but refuses the first frame (e.g. too long for the medium): it would never take it
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent.empty());
    coupler.secondary.refuse = false;
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent == std::vector<Data>{groupWrite(ON_MAIN_LINE, GROUP_SECOND, HOP_COUNT_5)});
}

TEST_CASE("Forwarder: a port with a failed medium gets its frames in order once the medium is back",
          "[sbfwd][forwarder]")
{
    // KNX 03_03_03 v02.01.01 has no rule for the queue of a coupler on a failed medium (2.4.2.1.2, p. 11, only an
    // error message is recommended): the frames are kept. The queue is a FIFO (normal FIFO mode, as KNX 03_08_05
    // v01.05.02 3.7.2, p. 13 asks of a router).
    ScriptedCoupler coupler;
    coupler.secondary.failed = true;
    coupler.primary.incoming = {groupWrite(ON_MAIN_LINE, GROUP_ROUTED), groupWrite(ON_MAIN_LINE, GROUP_SECOND)};
    const Data first = groupWrite(ON_MAIN_LINE, GROUP_ROUTED, HOP_COUNT_5);
    const Data second = groupWrite(ON_MAIN_LINE, GROUP_SECOND, HOP_COUNT_5);

    coupler.forwarder.loop();
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent.empty());
    CHECK(coupler.primary.incoming.empty()); // both are taken into the queue
    CHECK_FALSE(coupler.toSecondary.empty());

    coupler.secondary.failed = false;
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent == std::vector<Data>{first});
    coupler.secondary.result = PortSendResult::Confirmed;
    coupler.forwarder.loop();
    CHECK(coupler.secondary.sent == std::vector<Data>{first, second});

    // the other way is not stopped by the failed port: only the queue to it waits
    coupler.secondary.failed = true;
    coupler.secondary.incoming = {groupWrite(ON_LINE, GROUP_ROUTED)};
    coupler.forwarder.loop();
    CHECK(coupler.primary.sent == std::vector<Data>{groupWrite(ON_LINE, GROUP_ROUTED, HOP_COUNT_5)});
}

#endif
