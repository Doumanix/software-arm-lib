/*
 * The network layer of a coupler between media with a hop count, CouplerNetworkLayer (sbfwd)
 *
 * Every expected course of action is read from the flow charts of KNX 03_03_03 v02.01.01 2.4.2.4 (figure and page at
 * each case), not taken from the code. The frames are written by the layout of KNX 03_02_02 v01.03.03 2.2.4 Figure 30
 * (p. 27) and 2.2.5 Figure 33 and 34 (p. 29-30).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sbfwd/coupler_network_layer.h"

#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using Frame = std::vector<uint8_t>;

namespace
{
    // L_Data_Standard frame, Figure 30 (p. 27): CTRL, source, destination, address type, hop count and length, TPCI
    constexpr uint8_t CONTROL_STANDARD = 0xBC;       //!< FT 1, not repeated, low priority (Figure 28, p. 26)
    constexpr uint8_t ADDRESS_TYPE_GROUP_Msk = 0x80; //!< octet 5 bit 7: group address
    constexpr uint8_t HOP_COUNT_Pos = 4;             //!< octet 5 bits 6..4: hop count
    constexpr uint8_t HOP_COUNT_Msk = 0x70;
    constexpr uint8_t STANDARD_NPCI_INDEX = 5; //!< octet 5
    constexpr uint8_t APDU_LENGTH_1 = 0x01;    //!< octet 5 bits 3..0: one octet after the TPCI
    // L_Data_Extended frame, Figure 33 (p. 29): CTRL with FT 0, CTRLE (Figure 34, p. 30), source, destination, length
    constexpr uint8_t CONTROL_EXTENDED = 0x3C; //!< FT 0, not repeated, low priority
    constexpr uint8_t EXTENDED_CTRLE_INDEX = 1;
    //! CTRLE bits 3..0: EFF 0000b is the address type of the standard frame, any other a special format such as an
    //! LTE address (2.2.5.5, p. 30)
    constexpr uint8_t EFF_STANDARD = 0x0;
    constexpr uint8_t EFF_LTE = 0x4;
    // A_GroupValue_Write with the value 1 and A_SystemNetworkParameter_Read (KNX 03_03_07 v02.01.01 Table 1, p. 9)
    constexpr uint8_t TPCI_GROUP_VALUE_WRITE = 0x00;
    constexpr uint8_t APCI_GROUP_VALUE_WRITE_1 = 0x81;
    constexpr uint8_t TPCI_SYSTEM_NETWORK_PARAMETER_READ = 0x01; //!< T_Data_Broadcast, APCI 01 1100 1000b
    constexpr uint8_t APCI_SYSTEM_NETWORK_PARAMETER_READ = 0xC8;

    constexpr uint8_t BITS_PER_OCTET = 8;
    constexpr uint8_t HOP_COUNT_0 = 0;
    constexpr uint8_t HOP_COUNT_1 = 1;
    constexpr uint8_t HOP_COUNT_6 = 6;
    constexpr uint8_t HOP_COUNT_7 = 7;

    // Individual addresses area.line.device (p. 16)
    constexpr uint16_t LINE_COUPLER = 0x1200;       //!< 1.2.0
    constexpr uint16_t BACKBONE_COUPLER = 0x1000;   //!< 1.0.0
    constexpr uint16_t IN_LINE = 0x1205;            //!< 1.2.5, on the line of the line coupler
    constexpr uint16_t OTHER_LINE = 0x1305;         //!< 1.3.5, same area, other line
    constexpr uint16_t OTHER_AREA = 0x2105;         //!< 2.1.5
    constexpr uint16_t SOURCE = 0x1101;             //!< 1.1.1, sender of the frames
    constexpr uint16_t BROADCAST = 0x0000;          //!< broadcast address (KNX 03_03_03 2.2.3, p. 8)
    constexpr uint16_t GROUP_IN_TABLE = 0x0A01;     //!< 1/2/1, set in the filter table
    constexpr uint16_t GROUP_NOT_IN_TABLE = 0x0A02; //!< 1/2/2, not set
    // The two ranges of PID_MAIN_LCGRPCONFIG and PID_SUB_LCGRPCONFIG (KNX 03_05_01 v01.10.01 4.5.6, p. 93-94)
    constexpr uint16_t GROUP_LOW_LAST = 0x6FFF;   //!< 13/7/255, the last group address of GROUP_6FFF
    constexpr uint16_t GROUP_HIGH_FIRST = 0x7000; //!< 14/0/0, the first group address of GROUP_7000
    constexpr uint16_t GROUP_0_1_1 = 0x0101;      //!< 0/1/1, below 7000h
    constexpr uint16_t GROUP_14_0_1 = 0x7001;     //!< 14/0/1, from 7000h
    //! No coupler address: device address not 0 (p. 16), FFFFh as delivered (KNX 03_05_01 v01.10.01 4.5.10.2, p. 100)
    constexpr uint16_t AS_DELIVERED = 0xFFFF;
    constexpr uint16_t DEVICE_ADDRESS = 0x1205; //!< 1.2.5, an address x.y.z with z not 0

    /** A standard frame from SOURCE to @p destination with the hop count @p hopCount */
    Frame standardFrame(const uint16_t destination, const bool group, const uint8_t hopCount,
                        const uint8_t tpci = TPCI_GROUP_VALUE_WRITE, const uint8_t apci = APCI_GROUP_VALUE_WRITE_1)
    {
        uint8_t npci = static_cast<uint8_t>((hopCount << HOP_COUNT_Pos) | APDU_LENGTH_1);
        if (group)
        {
            npci |= ADDRESS_TYPE_GROUP_Msk;
        }
        return {CONTROL_STANDARD,
                static_cast<uint8_t>(SOURCE >> BITS_PER_OCTET),
                static_cast<uint8_t>(SOURCE),
                static_cast<uint8_t>(destination >> BITS_PER_OCTET),
                static_cast<uint8_t>(destination),
                npci,
                tpci,
                apci};
    }

    /** An extended frame from SOURCE to the individual @p destination with the hop count @p hopCount */
    Frame extendedFrame(const uint16_t destination, const uint8_t hopCount)
    {
        return {CONTROL_EXTENDED,
                static_cast<uint8_t>(hopCount << HOP_COUNT_Pos),
                static_cast<uint8_t>(SOURCE >> BITS_PER_OCTET),
                static_cast<uint8_t>(SOURCE),
                static_cast<uint8_t>(destination >> BITS_PER_OCTET),
                static_cast<uint8_t>(destination),
                APDU_LENGTH_1,
                TPCI_GROUP_VALUE_WRITE,
                APCI_GROUP_VALUE_WRITE_1};
    }

    /** An extended frame from SOURCE to the group @p destination with the extended frame format @p eff */
    Frame extendedGroupFrame(const uint16_t destination, const uint8_t hopCount, const uint8_t eff)
    {
        Frame frame = extendedFrame(destination, hopCount);
        frame[EXTENDED_CTRLE_INDEX] |= static_cast<uint8_t>(ADDRESS_TYPE_GROUP_Msk | eff);
        return frame;
    }

    Frame groupFrame(const uint16_t destination, const uint8_t hopCount)
    {
        return standardFrame(destination, true, hopCount);
    }

    Frame individualFrame(const uint16_t destination, const uint8_t hopCount)
    {
        return standardFrame(destination, false, hopCount);
    }

    uint8_t hopCountOf(const Frame& frame)
    {
        return static_cast<uint8_t>((frame[STANDARD_NPCI_INDEX] & HOP_COUNT_Msk) >> HOP_COUNT_Pos);
    }

    /** A network layer with the filter table of GROUP_IN_TABLE, loaded, filter table in use */
    class Coupler
    {
    public:
        explicit Coupler(const uint16_t ownAddress) :
            layer(table)
        {
            table.set(GROUP_IN_TABLE, true);
            parameters.deviceObjectLoaded = true;
            parameters.filterTableLoaded = true;
            parameters.filterTableUse = true;
            layer.setParameters(parameters);
            layer.setOwnAddress(ownAddress);
        }

        Treatment treatment(const Frame& frame, const PortSide from) const
        {
            return layer.decide(frame.data(), from).treatment;
        }

        void apply() { layer.setParameters(parameters); }

        GroupFilterTable table;
        CouplerNetworkLayer::Parameters parameters;
        CouplerNetworkLayer layer;
    };

    /** A port that keeps the frames it takes, for @ref CouplerNetworkLayer::route */
    class RecordingPort : public ForwardingPort
    {
    public:
        explicit RecordingPort(const PortSide portSide) :
            ForwardingPort(portSide)
        {}

        bool send(const uint8_t* frame, const uint16_t length) override
        {
            if (refuse)
            {
                return false;
            }
            sent.emplace_back(frame, frame + length);
            return true;
        }

        [[nodiscard]] ReceivedFrame received() const override { return {}; }

        void discardReceived() override {}

        [[nodiscard]] bool busy() const override { return refuse; }

        [[nodiscard]] PortSendResult sendResult() const override { return PortSendResult::None; }

        [[nodiscard]] bool mediumFailure() const override { return false; }

        bool refuse = false;     //!< send() refuses every frame
        std::vector<Frame> sent; //!< the frames taken by send()
    };
} // namespace

TEST_CASE("Coupler network layer: group address by the filter table (Figure 5)", "[sbfwd][networkLayer]")
{
    Coupler coupler(LINE_COUPLER);
    for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
    {
        // 2.4.2.4.5.2.2, p. 17: routing condition TRUE and 0 < C <= 7 ROUTE_DECREMENTED, TRUE and C = 0 IGNORE_ACKED
        CHECK(coupler.treatment(groupFrame(GROUP_IN_TABLE, HOP_COUNT_6), from) == Treatment::RouteDecremented);
        CHECK(coupler.treatment(groupFrame(GROUP_IN_TABLE, HOP_COUNT_7), from) == Treatment::RouteDecremented);
        CHECK(coupler.treatment(groupFrame(GROUP_IN_TABLE, HOP_COUNT_1), from) == Treatment::RouteDecremented);
        CHECK(coupler.treatment(groupFrame(GROUP_IN_TABLE, HOP_COUNT_0), from) == Treatment::IgnoreAcked);
        // Figure 5, p. 18: evaluation of the filter table negative, routing condition FALSE: IGNORE_TOTALLY
        CHECK(coupler.treatment(groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_6), from) == Treatment::IgnoreTotally);
        CHECK(coupler.treatment(groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_0), from) == Treatment::IgnoreTotally);
    }
}

TEST_CASE("Coupler network layer: each condition of Figure 5 blocks the group address", "[sbfwd][networkLayer]")
{
    Coupler coupler(LINE_COUPLER);
    const Frame frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);
    SECTION("device object not loaded")
    {
        coupler.parameters.deviceObjectLoaded = false;
    }
    SECTION("filter table not loaded")
    {
        coupler.parameters.filterTableLoaded = false;
    }
    SECTION("Filter Table Use = FALSE")
    {
        coupler.parameters.filterTableUse = false;
    }
    coupler.apply();
    CHECK(coupler.treatment(frame, PortSide::Primary) == Treatment::IgnoreTotally);
    CHECK(coupler.treatment(frame, PortSide::Secondary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: group routing generally blocked or routed in one direction", "[sbfwd][networkLayer]")
{
    // 2.4.2.4.5.2.1, p. 17: "generally block routing, generally route or route according to the Filter Table"
    Coupler coupler(LINE_COUPLER);
    coupler.parameters.fromPrimary.groupLow = GroupRouting::Route;
    coupler.parameters.fromSecondary.groupLow = GroupRouting::Block;
    coupler.parameters.filterTableLoaded = false; // the parameters decide before Figure 5
    coupler.apply();

    CHECK(coupler.treatment(groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_6), PortSide::Primary) ==
          Treatment::RouteDecremented);
    CHECK(coupler.treatment(groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_0), PortSide::Primary) == Treatment::IgnoreAcked);
    CHECK(coupler.treatment(groupFrame(GROUP_IN_TABLE, HOP_COUNT_6), PortSide::Secondary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: line coupler, main line to line (Figure 6)", "[sbfwd][networkLayer]")
{
    // p. 20: ZS = own SNA: D = 00h FORWARD_LOCALLY, else 0 < C <= 7 ROUTE_DECREMENTED, else IGNORE_ACKED;
    // ZS not own SNA IGNORE_TOTALLY
    const Coupler coupler(LINE_COUPLER);
    CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_6), PortSide::Primary) == Treatment::RouteDecremented);
    CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_0), PortSide::Primary) == Treatment::IgnoreAcked);
    CHECK(coupler.treatment(individualFrame(LINE_COUPLER, HOP_COUNT_6), PortSide::Primary) ==
          Treatment::ForwardLocally);
    CHECK(coupler.treatment(individualFrame(LINE_COUPLER, HOP_COUNT_0), PortSide::Primary) ==
          Treatment::ForwardLocally);
    CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_6), PortSide::Primary) == Treatment::IgnoreTotally);
    CHECK(coupler.treatment(individualFrame(OTHER_AREA, HOP_COUNT_6), PortSide::Primary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: line coupler, line to main line (Figure 8)", "[sbfwd][networkLayer]")
{
    // p. 21: ZS = own SNA: D = 00 FORWARD_LOCALLY, else IGNORE_TOTALLY; ZS not own SNA: 0 < C <= 7
    // ROUTE_DECREMENTED, else IGNORE_ACKED
    const Coupler coupler(LINE_COUPLER);
    CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_6), PortSide::Secondary) ==
          Treatment::RouteDecremented);
    CHECK(coupler.treatment(individualFrame(OTHER_AREA, HOP_COUNT_6), PortSide::Secondary) ==
          Treatment::RouteDecremented);
    CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_0), PortSide::Secondary) == Treatment::IgnoreAcked);
    CHECK(coupler.treatment(individualFrame(LINE_COUPLER, HOP_COUNT_6), PortSide::Secondary) ==
          Treatment::ForwardLocally);
    CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_6), PortSide::Secondary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: backbone coupler, backbone line to main line (Figure 10)", "[sbfwd][networkLayer]")
{
    // p. 22-23: Z = own Area Address: SD <> 00h: 0 < C <= 7 ROUTE_DECREMENTED, else IGNORE_ACKED; SD = 00h
    // FORWARD_LOCALLY; Z not own area IGNORE_TOTALLY
    const Coupler coupler(BACKBONE_COUPLER);
    CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_6), PortSide::Primary) == Treatment::RouteDecremented);
    CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_0), PortSide::Primary) == Treatment::IgnoreAcked);
    CHECK(coupler.treatment(individualFrame(BACKBONE_COUPLER, HOP_COUNT_6), PortSide::Primary) ==
          Treatment::ForwardLocally);
    CHECK(coupler.treatment(individualFrame(OTHER_AREA, HOP_COUNT_6), PortSide::Primary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: backbone coupler, main line to backbone line (Figure 12)", "[sbfwd][networkLayer]")
{
    // p. 24-25: Z <> own Area Address: 0 < C <= 7 ROUTE_DECREMENTED, else IGNORE_ACKED; SD = 00h FORWARD_LOCALLY,
    // else IGNORE_TOTALLY
    const Coupler coupler(BACKBONE_COUPLER);
    CHECK(coupler.treatment(individualFrame(OTHER_AREA, HOP_COUNT_6), PortSide::Secondary) ==
          Treatment::RouteDecremented);
    CHECK(coupler.treatment(individualFrame(OTHER_AREA, HOP_COUNT_0), PortSide::Secondary) == Treatment::IgnoreAcked);
    CHECK(coupler.treatment(individualFrame(BACKBONE_COUPLER, HOP_COUNT_6), PortSide::Secondary) ==
          Treatment::ForwardLocally);
    CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_6), PortSide::Secondary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: an extended frame is decided by the same flow chart", "[sbfwd][networkLayer]")
{
    // Figure 6 (p. 20) with the hop count in the CTRLE (Figure 34, p. 30)
    const Coupler coupler(LINE_COUPLER);
    CHECK(coupler.treatment(extendedFrame(IN_LINE, HOP_COUNT_6), PortSide::Primary) == Treatment::RouteDecremented);
    CHECK(coupler.treatment(extendedFrame(IN_LINE, HOP_COUNT_0), PortSide::Primary) == Treatment::IgnoreAcked);
    CHECK(coupler.treatment(extendedFrame(OTHER_LINE, HOP_COUNT_6), PortSide::Primary) == Treatment::IgnoreTotally);
}

TEST_CASE("Coupler network layer: an LTE group address is ignored totally", "[sbfwd][networkLayer][lte]")
{
    // KNX 03_03_03 v02.01.01 2.4.2.4.5.3 (p. 19): the routing condition of an LTE address comes from the LTE Address
    // Routing Table, not from the filter table, and Filter Table Use does not apply. Without that table the routing
    // condition is FALSE: IGNORE_TOTALLY (2.4.2.4.5.2.2, p. 17), no acknowledge (2.4.2.4.5.1, p. 15)
    Coupler coupler(LINE_COUPLER);
    for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
    {
        const Frame lte = extendedGroupFrame(GROUP_IN_TABLE, HOP_COUNT_6, EFF_LTE);
        CHECK(coupler.treatment(lte, from) == Treatment::IgnoreTotally);
        CHECK(coupler.layer.acknowledge(lte.data(), from) == LinkAcknowledge::None);
        // counter-check: the same extended frame with EFF 0000b is a standard group address (Figure 5, p. 18)
        CHECK(coupler.treatment(extendedGroupFrame(GROUP_IN_TABLE, HOP_COUNT_6, EFF_STANDARD), from) ==
              Treatment::RouteDecremented);
    }
}

TEST_CASE("Coupler network layer: broadcast and system broadcast (Figure 14 and 15)", "[sbfwd][networkLayer]")
{
    // Figure 14 (p. 26) and, for system broadcast between closed media, Figure 15 (p. 29-30): 0 < C <= 7
    // ROUTE_DECREMENTED, else IGNORE_ACKED, and FORWARD_LOCALLY in addition; both directions, both roles
    for (const uint16_t own: {LINE_COUPLER, BACKBONE_COUPLER})
    {
        const Coupler coupler(own);
        for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
        {
            const Decision routed = coupler.layer.decide(groupFrame(BROADCAST, HOP_COUNT_6).data(), from);
            CHECK(routed.treatment == Treatment::RouteDecremented);
            CHECK(routed.alsoForwardLocally);

            const Decision lastHop = coupler.layer.decide(groupFrame(BROADCAST, HOP_COUNT_1).data(), from);
            CHECK(lastHop.treatment == Treatment::RouteDecremented);

            const Decision ignored = coupler.layer.decide(groupFrame(BROADCAST, HOP_COUNT_0).data(), from);
            CHECK(ignored.treatment == Treatment::IgnoreAcked);
            CHECK(ignored.alsoForwardLocally);

            const Frame systemBroadcast =
                    standardFrame(BROADCAST, true, HOP_COUNT_6, TPCI_SYSTEM_NETWORK_PARAMETER_READ,
                                  APCI_SYSTEM_NETWORK_PARAMETER_READ);
            const Decision system = coupler.layer.decide(systemBroadcast.data(), from);
            CHECK(system.treatment == Treatment::RouteDecremented);
            CHECK(system.alsoForwardLocally);
        }
    }

    // counter-check: a group frame is not passed to the own management
    const Coupler coupler(LINE_COUPLER);
    CHECK_FALSE(
            coupler.layer.decide(groupFrame(GROUP_IN_TABLE, HOP_COUNT_6).data(), PortSide::Primary).alsoForwardLocally);
}

TEST_CASE("Coupler network layer: the acknowledge of each course of action", "[sbfwd][networkLayer][acknowledge]")
{
    // 2.4.2.4.5.1, p. 14-15: all but IGNORE_TOTALLY acknowledge (BUSY is not recommended with IGNORE_ACKED)
    CHECK(CouplerNetworkLayer::acknowledgeOf(Treatment::RouteDecremented) == LinkAcknowledge::Ack);
    CHECK(CouplerNetworkLayer::acknowledgeOf(Treatment::RouteLast) == LinkAcknowledge::Ack);
    CHECK(CouplerNetworkLayer::acknowledgeOf(Treatment::ForwardLocally) == LinkAcknowledge::Ack);
    CHECK(CouplerNetworkLayer::acknowledgeOf(Treatment::IgnoreAcked) == LinkAcknowledge::Ack);
    CHECK(CouplerNetworkLayer::acknowledgeOf(Treatment::IgnoreTotally) == LinkAcknowledge::None);

    Coupler coupler(LINE_COUPLER);
    const Frame routed = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);
    const Frame ignoredAcked = groupFrame(GROUP_IN_TABLE, HOP_COUNT_0);
    const Frame ignored = groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_6);
    const Frame local = individualFrame(LINE_COUPLER, HOP_COUNT_6);
    const Frame broadcast = groupFrame(BROADCAST, HOP_COUNT_0);
    CHECK(coupler.layer.acknowledge(routed.data(), PortSide::Primary) == LinkAcknowledge::Ack);
    CHECK(coupler.layer.acknowledge(ignoredAcked.data(), PortSide::Primary) == LinkAcknowledge::Ack);
    CHECK(coupler.layer.acknowledge(ignored.data(), PortSide::Primary) == LinkAcknowledge::None);
    CHECK(coupler.layer.acknowledge(local.data(), PortSide::Primary) == LinkAcknowledge::Ack);
    // 2.4.2.4.4 example 3, p. 14: not routed, but passed in the internal stack: acknowledged
    CHECK(coupler.layer.acknowledge(broadcast.data(), PortSide::Secondary) == LinkAcknowledge::Ack);

    // p. 15: the parameter "always acknowledge", independent of the communication mode and the hop count: on the
    // side of the frames GROUP_IACK_ROUT = 0 and PHYS_IACK = 2 (KNX 03_05_01 v01.10.01 4.5.5, p. 93)
    coupler.parameters.fromPrimary.groupAckAll = true;
    coupler.parameters.fromPrimary.physAck = PhysAck::All;
    coupler.apply();
    CHECK(coupler.layer.acknowledge(ignored.data(), PortSide::Primary) == LinkAcknowledge::Ack);
    const Frame otherLine = individualFrame(OTHER_LINE, HOP_COUNT_0);
    CHECK(coupler.layer.acknowledge(otherLine.data(), PortSide::Primary) == LinkAcknowledge::Ack);
}

TEST_CASE("Coupler network layer: the hop count of a routed frame", "[sbfwd][networkLayer][hopCount]")
{
    Coupler coupler(LINE_COUPLER);
    Frame frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);

    // ROUTE_DECREMENTED (p. 14): decremented, the other octets stay
    Frame expected = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6 - 1);
    CHECK(coupler.layer.prepareRouted(frame.data(), Treatment::RouteDecremented));
    CHECK(frame == expected);

    // C = 7 is routed like 1..6 by the network layer (2.4.2.4.5.2.2, p. 17)
    frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_7);
    CHECK(coupler.layer.prepareRouted(frame.data(), Treatment::RouteDecremented));
    CHECK(hopCountOf(frame) == HOP_COUNT_6);

    // with the parameter of KNXnet/IP routing (03_08_05 v01.05.02 3.9, p. 13) 7 stays 7, others are decremented
    coupler.parameters.keepHopCount7 = true;
    coupler.apply();
    frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_7);
    CHECK(coupler.layer.prepareRouted(frame.data(), Treatment::RouteDecremented));
    CHECK(hopCountOf(frame) == HOP_COUNT_7);
    frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);
    CHECK(coupler.layer.prepareRouted(frame.data(), Treatment::RouteDecremented));
    CHECK(hopCountOf(frame) == HOP_COUNT_6 - 1);

    // ROUTE_LAST (p. 15): the hop count of the second Subnetwork is set to zero
    frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);
    CHECK(coupler.layer.prepareRouted(frame.data(), Treatment::RouteLast));
    CHECK(hopCountOf(frame) == HOP_COUNT_0);

    // not routed: the frame stays
    for (const Treatment notRouted: {Treatment::ForwardLocally, Treatment::IgnoreTotally, Treatment::IgnoreAcked})
    {
        frame = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);
        CHECK_FALSE(coupler.layer.prepareRouted(frame.data(), notRouted));
        CHECK(frame == groupFrame(GROUP_IN_TABLE, HOP_COUNT_6));
    }
}

TEST_CASE("Coupler network layer: route() hands a routed frame to the port of the other side",
          "[sbfwd][networkLayer][route]")
{
    Coupler coupler(LINE_COUPLER);
    RecordingPort line(PortSide::Secondary);
    CHECK(line.side() == PortSide::Secondary);

    // ROUTE_DECREMENTED: the port gets the frame with the hop count decremented (p. 14)
    const Frame routed = individualFrame(IN_LINE, HOP_COUNT_6);
    const RouteResult result =
            coupler.layer.route({routed.data(), static_cast<uint16_t>(routed.size())}, PortSide::Primary, line);
    CHECK(result.decision.treatment == Treatment::RouteDecremented);
    CHECK(result.sent);
    REQUIRE(line.sent.size() == 1);
    CHECK(line.sent.front() == individualFrame(IN_LINE, HOP_COUNT_6 - 1));

    // FORWARD_LOCALLY and IGNORE_TOTALLY: nothing for the other side
    for (const Frame& notRouted: {individualFrame(LINE_COUPLER, HOP_COUNT_6), individualFrame(OTHER_LINE, HOP_COUNT_6)})
    {
        const RouteResult kept = coupler.layer.route({notRouted.data(), static_cast<uint16_t>(notRouted.size())},
                                                     PortSide::Primary, line);
        CHECK_FALSE(kept.sent);
    }
    CHECK(line.sent.size() == 1);

    // a port that can't take the frame
    line.refuse = true;
    const RouteResult refused =
            coupler.layer.route({routed.data(), static_cast<uint16_t>(routed.size())}, PortSide::Primary, line);
    CHECK(refused.decision.treatment == Treatment::RouteDecremented);
    CHECK_FALSE(refused.sent);
}

TEST_CASE("Coupler network layer: the defaults of the parameters are the default values of the Router Object",
          "[sbfwd][networkLayer][parameters]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 92-93) and 4.5.6 (p. 93-94), the values marked (d), the same for both sides
    const CouplerNetworkLayer::Parameters parameters;
    for (const CouplerNetworkLayer::SideParameters& side: {parameters.fromPrimary, parameters.fromSecondary})
    {
        CHECK(side.physRouting == PhysRouting::Rout);       // PHYS_FRAME 3 PHYS_ROUT (d)
        CHECK(side.physRepeat);                             // PHYS_REPEAT 1 (d)
        CHECK_FALSE(side.broadcastLock);                    // BROADCAST_LOCK 0 normal (d)
        CHECK(side.broadcastRepeat);                        // BROADCAST_REPEAT 1 (d)
        CHECK_FALSE(side.groupAckAll);                      // GROUP_IACK_ROUT 1 normal mode (d)
        CHECK(side.physAck == PhysAck::Normal);             // PHYS_IACK 1 normal mode (d)
        CHECK(side.groupLow == GroupRouting::FilterTable);  // GROUP_6FFF 3 GROUP_ROUT6FFF (d)
        CHECK(side.groupHigh == GroupRouting::Route);       // GROUP_7000 1 GROUP_UNLOCK7000 (d)
        CHECK(side.groupRepeat);                            // GROUP_REPEAT 1 (d)
    }
}

TEST_CASE("Coupler network layer: without a download 0/1/1 is blocked and 14/0/1 is routed",
          "[sbfwd][networkLayer][parameters]")
{
    // The default values (KNX 03_05_01 v01.10.01 4.5.6, p. 93-94): GROUP_ROUT6FFF asks Figure 5, which blocks while
    // the filter table is not loaded (KNX 03_03_03 v02.01.01 Figure 5, p. 18); GROUP_UNLOCK7000 routes all
    GroupFilterTable table;
    CouplerNetworkLayer layer(table);
    layer.setOwnAddress(LINE_COUPLER);
    for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
    {
        CHECK(layer.decide(groupFrame(GROUP_0_1_1, HOP_COUNT_6).data(), from).treatment == Treatment::IgnoreTotally);
        CHECK(layer.decide(groupFrame(GROUP_14_0_1, HOP_COUNT_6).data(), from).treatment ==
              Treatment::RouteDecremented);
    }
}

TEST_CASE("Coupler network layer: GROUP_6FFF and GROUP_7000 apply to their range and their side",
          "[sbfwd][networkLayer][parameters]")
{
    // KNX 03_05_01 v01.10.01 4.5.6 (p. 93-94): bits 0-1 for the group addresses up to 6FFFh, bits 2-3 for those from
    // 7000h; 1 UNLOCK routes all, 2 LOCK none, 3 ROUT by the routing table. PID_MAIN_LCGRPCONFIG for the frames from
    // the primary side, PID_SUB_LCGRPCONFIG for those from the secondary side (p. 93).
    for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
    {
        Coupler coupler(LINE_COUPLER);
        CouplerNetworkLayer::SideParameters* sideOfFrom = &coupler.parameters.fromPrimary;
        PortSide other = PortSide::Secondary;
        if (from == PortSide::Secondary)
        {
            sideOfFrom = &coupler.parameters.fromSecondary;
            other = PortSide::Primary;
        }
        CouplerNetworkLayer::SideParameters& side = *sideOfFrom;
        coupler.table.set(GROUP_LOW_LAST, true);
        coupler.table.set(GROUP_HIGH_FIRST, true);
        const Frame low = groupFrame(GROUP_LOW_LAST, HOP_COUNT_6);
        const Frame lowNotInTable = groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_6);
        const Frame high = groupFrame(GROUP_HIGH_FIRST, HOP_COUNT_6);
        const Frame highNotInTable = groupFrame(GROUP_14_0_1, HOP_COUNT_6);

        SECTION("GROUP_LOCK6FFF blocks up to 6FFFh, 7000h stays with GROUP_UNLOCK7000")
        {
            side.groupLow = GroupRouting::Block;
            coupler.apply();
            CHECK(coupler.treatment(low, from) == Treatment::IgnoreTotally);
            CHECK(coupler.treatment(high, from) == Treatment::RouteDecremented);
            CHECK(coupler.treatment(low, other) == Treatment::RouteDecremented);
        }
        SECTION("GROUP_UNLOCK6FFF routes a group address that is not in the table")
        {
            side.groupLow = GroupRouting::Route;
            coupler.apply();
            CHECK(coupler.treatment(lowNotInTable, from) == Treatment::RouteDecremented);
            CHECK(coupler.treatment(lowNotInTable, other) == Treatment::IgnoreTotally);
        }
        SECTION("GROUP_LOCK7000 blocks from 7000h, up to 6FFFh stays with the table")
        {
            side.groupHigh = GroupRouting::Block;
            coupler.apply();
            CHECK(coupler.treatment(high, from) == Treatment::IgnoreTotally);
            CHECK(coupler.treatment(low, from) == Treatment::RouteDecremented);
            CHECK(coupler.treatment(high, other) == Treatment::RouteDecremented);
        }
        SECTION("GROUP_ROUT7000 routes from 7000h by the table")
        {
            side.groupHigh = GroupRouting::FilterTable;
            coupler.apply();
            CHECK(coupler.treatment(high, from) == Treatment::RouteDecremented);
            CHECK(coupler.treatment(highNotInTable, from) == Treatment::IgnoreTotally);
            CHECK(coupler.treatment(highNotInTable, other) == Treatment::RouteDecremented);
        }
    }
}

TEST_CASE("Coupler network layer: PHYS_FRAME UNLOCK and LOCK on one side", "[sbfwd][networkLayer][parameters]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 92): 1 PHYS_UNLOCK routes all frames in point-to-point communication mode,
    // 2 PHYS_LOCK none, "independent of the Coupler Mode"; the hop count still decides (KNX 03_03_03 v02.01.01
    // 2.4.2.4.5.1, p. 14). The own address stays reachable.
    Coupler coupler(LINE_COUPLER);
    SECTION("PHYS_UNLOCK from the primary side routes a destination outside the line (Figure 6 ignores it)")
    {
        coupler.parameters.fromPrimary.physRouting = PhysRouting::Unlock;
        coupler.apply();
        CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_6), PortSide::Primary) ==
              Treatment::RouteDecremented);
        CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_0), PortSide::Primary) ==
              Treatment::IgnoreAcked);
        CHECK(coupler.treatment(individualFrame(LINE_COUPLER, HOP_COUNT_6), PortSide::Primary) ==
              Treatment::ForwardLocally);
        // the secondary side keeps PHYS_ROUT (Figure 8, p. 21)
        CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_6), PortSide::Secondary) ==
              Treatment::IgnoreTotally);
    }
    SECTION("PHYS_LOCK from the secondary side routes nothing (Figure 8 routes it)")
    {
        coupler.parameters.fromSecondary.physRouting = PhysRouting::Lock;
        coupler.apply();
        CHECK(coupler.treatment(individualFrame(OTHER_LINE, HOP_COUNT_6), PortSide::Secondary) ==
              Treatment::IgnoreTotally);
        CHECK(coupler.layer.acknowledge(individualFrame(OTHER_LINE, HOP_COUNT_6).data(), PortSide::Secondary) ==
              LinkAcknowledge::None);
        CHECK(coupler.treatment(individualFrame(LINE_COUPLER, HOP_COUNT_6), PortSide::Secondary) ==
              Treatment::ForwardLocally);
        // the primary side keeps PHYS_ROUT (Figure 6, p. 20)
        CHECK(coupler.treatment(individualFrame(IN_LINE, HOP_COUNT_6), PortSide::Primary) ==
              Treatment::RouteDecremented);
    }
}

TEST_CASE("Coupler network layer: BROADCAST_LOCK on one side", "[sbfwd][networkLayer][parameters]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 93): 1 = "frames in broadcast communication mode will be blocked". The coupler
    // still gets them (FORWARD_LOCALLY, KNX 03_03_03 v02.01.01 Figure 14, p. 26) and acknowledges them.
    Coupler coupler(LINE_COUPLER);
    coupler.parameters.fromSecondary.broadcastLock = true;
    coupler.apply();
    const Frame broadcast = groupFrame(BROADCAST, HOP_COUNT_6);
    const Decision locked = coupler.layer.decide(broadcast.data(), PortSide::Secondary);
    CHECK_FALSE(CouplerNetworkLayer::routes(locked.treatment));
    CHECK(locked.alsoForwardLocally);
    CHECK(coupler.layer.acknowledge(locked) == LinkAcknowledge::Ack);
    const Decision routed = coupler.layer.decide(broadcast.data(), PortSide::Primary);
    CHECK(routed.treatment == Treatment::RouteDecremented);
    CHECK(routed.alsoForwardLocally);
}

TEST_CASE("Coupler network layer: GROUP_IACK_ROUT = 0 acknowledges all multicast frames of its side",
          "[sbfwd][networkLayer][parameters][acknowledge]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 93): 0 = "all multicast frames will be acknowledged, independently of the
    // routing", 1 = only those that are routed (d)
    Coupler coupler(LINE_COUPLER);
    coupler.parameters.fromPrimary.groupAckAll = true;
    coupler.apply();
    const Frame notRouted = groupFrame(GROUP_NOT_IN_TABLE, HOP_COUNT_6);
    const Frame lte = extendedGroupFrame(GROUP_IN_TABLE, HOP_COUNT_6, EFF_LTE);
    CHECK(coupler.treatment(notRouted, PortSide::Primary) == Treatment::IgnoreTotally);
    CHECK(coupler.layer.acknowledge(notRouted.data(), PortSide::Primary) == LinkAcknowledge::Ack);
    CHECK(coupler.layer.acknowledge(lte.data(), PortSide::Primary) == LinkAcknowledge::Ack);
    CHECK(coupler.layer.acknowledge(notRouted.data(), PortSide::Secondary) == LinkAcknowledge::None);
    // point-to-point frames are not multicast frames: PHYS_IACK decides
    const Frame otherLine = individualFrame(OTHER_LINE, HOP_COUNT_6);
    CHECK(coupler.layer.acknowledge(otherLine.data(), PortSide::Primary) == LinkAcknowledge::None);
}

TEST_CASE("Coupler network layer: PHYS_IACK on one side", "[sbfwd][networkLayer][parameters][acknowledge]")
{
    // KNX 03_05_01 v01.10.01 4.5.5 (p. 93): 1 normal mode (d), 2 all frames acknowledged, 3 all frames in
    // point-to-point communication mode negatively acknowledged, "the Coupler shall be protected too"
    Coupler coupler(LINE_COUPLER);
    const Frame notRouted = individualFrame(OTHER_LINE, HOP_COUNT_6);
    const Frame routed = individualFrame(IN_LINE, HOP_COUNT_6);
    const Frame local = individualFrame(LINE_COUPLER, HOP_COUNT_6);
    SECTION("2: all frames are acknowledged, the routing stays")
    {
        coupler.parameters.fromPrimary.physAck = PhysAck::All;
        coupler.apply();
        CHECK(coupler.treatment(notRouted, PortSide::Primary) == Treatment::IgnoreTotally);
        CHECK(coupler.layer.acknowledge(notRouted.data(), PortSide::Primary) == LinkAcknowledge::Ack);
        CHECK(coupler.treatment(routed, PortSide::Primary) == Treatment::RouteDecremented);
        CHECK(coupler.layer.acknowledge(routed.data(), PortSide::Primary) == LinkAcknowledge::Ack);
        // the secondary side keeps the normal mode: IGNORE_TOTALLY has no acknowledge (Figure 8, p. 21)
        CHECK(coupler.layer.acknowledge(routed.data(), PortSide::Secondary) == LinkAcknowledge::None);
    }
    SECTION("3: all frames get NACK and none is routed or forwarded locally")
    {
        coupler.parameters.fromPrimary.physAck = PhysAck::Nack;
        coupler.apply();
        for (const Frame& frame: {notRouted, routed, local})
        {
            const Decision decision = coupler.layer.decide(frame.data(), PortSide::Primary);
            CHECK(decision.treatment == Treatment::IgnoreTotally);
            CHECK_FALSE(decision.alsoForwardLocally);
            CHECK(coupler.layer.acknowledge(decision) == LinkAcknowledge::Nack);
        }
        // multicast frames are not concerned
        CHECK(coupler.layer.acknowledge(groupFrame(GROUP_IN_TABLE, HOP_COUNT_6).data(), PortSide::Primary) ==
              LinkAcknowledge::Ack);
        CHECK(coupler.treatment(routed, PortSide::Secondary) == Treatment::IgnoreTotally);
        CHECK(coupler.treatment(local, PortSide::Secondary) == Treatment::ForwardLocally);
    }
}

TEST_CASE("Coupler network layer: without a coupler address only broadcast frames are routed",
          "[sbfwd][networkLayer][role]")
{
    // A router is a line coupler x.y.0 or a backbone coupler x.0.0 (KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 16).
    // With another address it routes only broadcast frames and forwards the frames to its own address locally; the
    // rule of a TP1 Repeater (KNX 03_05_01 v01.10.01 4.5.10.2, p. 100) is not taken (CouplerNetworkLayer docs).
    for (const uint16_t own: {AS_DELIVERED, DEVICE_ADDRESS})
    {
        Coupler coupler(own);
        // even the parameters that route everything route nothing
        for (CouplerNetworkLayer::SideParameters* side:
             {&coupler.parameters.fromPrimary, &coupler.parameters.fromSecondary})
        {
            side->physRouting = PhysRouting::Unlock;
            side->groupLow = GroupRouting::Route;
        }
        coupler.apply();
        for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
        {
            CHECK(coupler.treatment(individualFrame(own, HOP_COUNT_6), from) == Treatment::ForwardLocally);
            CHECK(coupler.treatment(individualFrame(OTHER_AREA, HOP_COUNT_6), from) == Treatment::IgnoreTotally);
            CHECK(coupler.treatment(individualFrame(LINE_COUPLER, HOP_COUNT_6), from) == Treatment::IgnoreTotally);
            CHECK(coupler.treatment(groupFrame(GROUP_IN_TABLE, HOP_COUNT_6), from) == Treatment::IgnoreTotally);
            CHECK(coupler.treatment(groupFrame(GROUP_14_0_1, HOP_COUNT_6), from) == Treatment::IgnoreTotally);
            const Decision broadcast = coupler.layer.decide(groupFrame(BROADCAST, HOP_COUNT_6).data(), from);
            CHECK(broadcast.treatment == Treatment::RouteDecremented);
            CHECK(broadcast.alsoForwardLocally);
        }
    }
}

TEST_CASE("Coupler network layer: repeats() takes the repetition bit of the address type and the side",
          "[sbfwd][networkLayer][parameters][repeat]")
{
    // PHYS_REPEAT (bit 2) and BROADCAST_REPEAT (bit 4) of PID 52/53, GROUP_REPEAT (bit 4) of PID 54/55, 1 by default
    // (KNX 03_05_01 v01.10.01 4.5.5, p. 93, and 4.5.6, p. 94); the bits of the side on which the frame was received
    Coupler coupler(LINE_COUPLER);
    const Frame individual = individualFrame(IN_LINE, HOP_COUNT_6);
    const Frame extendedIndividual = extendedFrame(IN_LINE, HOP_COUNT_6);
    const Frame group = groupFrame(GROUP_IN_TABLE, HOP_COUNT_6);
    const Frame lte = extendedGroupFrame(BROADCAST, HOP_COUNT_6, EFF_LTE);
    const Frame broadcast = groupFrame(BROADCAST, HOP_COUNT_6);
    for (const PortSide from: {PortSide::Primary, PortSide::Secondary})
    {
        for (const Frame& frame: {individual, extendedIndividual, group, lte, broadcast})
        {
            CHECK(coupler.layer.repeats(frame.data(), from));
        }
    }

    coupler.parameters.fromPrimary.physRepeat = false;
    coupler.parameters.fromSecondary.groupRepeat = false;
    coupler.parameters.fromSecondary.broadcastRepeat = false;
    coupler.apply();
    CHECK_FALSE(coupler.layer.repeats(individual.data(), PortSide::Primary));
    CHECK_FALSE(coupler.layer.repeats(extendedIndividual.data(), PortSide::Primary));
    CHECK(coupler.layer.repeats(group.data(), PortSide::Primary));
    CHECK(coupler.layer.repeats(broadcast.data(), PortSide::Primary));
    CHECK(coupler.layer.repeats(individual.data(), PortSide::Secondary));
    CHECK_FALSE(coupler.layer.repeats(group.data(), PortSide::Secondary));
    // an LTE address to 0000h is a multicast frame (KNX 03_03_03 v02.01.01 2.4.2.4.5.3, p. 19), not a broadcast one
    CHECK_FALSE(coupler.layer.repeats(lte.data(), PortSide::Secondary));
    CHECK_FALSE(coupler.layer.repeats(broadcast.data(), PortSide::Secondary));

    coupler.parameters.fromSecondary.groupRepeat = true;
    coupler.apply();
    CHECK(coupler.layer.repeats(lte.data(), PortSide::Secondary));
    CHECK_FALSE(coupler.layer.repeats(broadcast.data(), PortSide::Secondary));
}
