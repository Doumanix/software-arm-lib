/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   coupler_network_layer.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/coupler_network_layer.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/interrupt.h"
#include "sblib/ram_function.h"
#include <cstring>

// The parts of an individual address as the network layer of a router names them (KNX 03_03_03 v02.01.01
// 2.4.2.4.5.1, abbreviations, p. 16): ZS high octet (area and line), D low octet (device), Z high nibble of the high
// octet (area).
namespace
{
    constexpr uint8_t ZS_Pos = 8;         //!< ZS: area and line address
    constexpr uint16_t D_Msk = 0x00FF;    //!< D: device address
    constexpr uint8_t Z_Pos = 12;         //!< Z: area address
    constexpr uint16_t LINE_Msk = 0x0F00; //!< The line address: 0 for a backbone coupler, else a line coupler

    //! The highest group address of GROUP_6FFF, the higher ones are GROUP_7000 (KNX 03_05_01 v01.10.01 4.5.6, p. 93)
    constexpr uint16_t GROUP_LOW_MAX = 0x6FFF;

    //! The highest hop count, 3 bits (KNX 03_02_02 v01.03.03 2.2.4 Figure 30, p. 27)
    constexpr uint8_t HOP_COUNT_MAX = LPDU_HOP_COUNT_Msk >> LPDU_HOP_COUNT_Pos;

    /**
     * The routing by the hop count, in each flow chart with a hop count: 0 < C <= 7 ROUTE_DECREMENTED, else
     * IGNORE_ACKED (e.g. 2.4.2.4.5.6.2 Figure 14, p. 26). The hop count has 3 bits, so C <= 7 always holds.
     */
    SBLIB_RAM_FUNCTION Treatment hopCountTreatment(const uint8_t hopCount)
    {
        if (hopCount == 0)
        {
            return Treatment::IgnoreAcked;
        }
        return Treatment::RouteDecremented;
    }
} // namespace

CouplerNetworkLayer::CouplerNetworkLayer(const GroupFilterTable& filterTable) :
    filterTable(filterTable)
{}

void CouplerNetworkLayer::setOwnAddress(const uint16_t address)
{
    // decide() reads it in the bus interrupt
    noInterrupts();
    ownAddress = address;
    interrupts();
}

void CouplerNetworkLayer::setParameters(const Parameters& newParameters)
{
    // decide() reads them in the bus interrupt, so they change together
    noInterrupts();
    parameters = newParameters;
    interrupts();
}

SBLIB_RAM_FUNCTION Decision CouplerNetworkLayer::decide(const uint8_t* frame, const PortSide from) const
{
    const uint16_t destination = lpduDestinationAddress(frame);
    const uint8_t hopCount = lpduHopCount(frame);
    if (!lpduIsGroupAddress(frame))
    {
        return individualDecision(destination, hopCount, from);
    }
    Decision decision;
    // GROUP_IACK_ROUT = 0: "all multicast frames will be acknowledged, independently of the routing" (KNX 03_05_01
    // v01.10.01 4.5.5, p. 93). A broadcast frame is acknowledged anyway (FORWARD_LOCALLY).
    if (sideParameters(from).groupAckAll)
    {
        decision.parameterAcknowledge = LinkAcknowledge::Ack;
    }
    if (lpduExtendedFrameFormat(frame) != 0)
    {
        // An LTE group address (extended frame with EFF <> 0000b, KNX 03_02_02 v01.03.03 2.2.5.5, p. 30): its routing
        // condition comes from the LTE Address Routing Table and its load state, not from the filter table, and
        // Filter Table Use does not apply (2.4.2.4.5.3, p. 19). There is no LTE table here, so the routing condition is
        // FALSE: IGNORE_TOTALLY (2.4.2.4.5.2.2, p. 17).
        decision.treatment = Treatment::IgnoreTotally;
        return decision;
    }
    if (destination == PHY_ADDR_BROADCAST)
    {
        // Broadcast (2.4.2.4.5.6.2 Figure 14, p. 26) and system broadcast (2.4.2.4.5.7.2 Figure 15, p. 29-30) between
        // closed media: routing by the hop count, and the coupler passes the frame to its own management as well.
        // BROADCAST_LOCK = 1: the frames "will be blocked" (KNX 03_05_01 v01.10.01 4.5.5, p. 93), not routed; the own
        // management still gets them, so the coupler stays manageable.
        decision.alsoForwardLocally = true;
        if (sideParameters(from).broadcastLock)
        {
            decision.treatment = Treatment::IgnoreAcked;
            return decision;
        }
        decision.treatment = hopCountTreatment(hopCount);
        return decision;
    }
    decision.treatment = groupTreatment(destination, hopCount, from);
    return decision;
}

SBLIB_RAM_FUNCTION LinkAcknowledge CouplerNetworkLayer::acknowledge(const uint8_t* frame, const PortSide from) const
{
    return acknowledge(decide(frame, from));
}

SBLIB_RAM_FUNCTION LinkAcknowledge CouplerNetworkLayer::acknowledge(const Decision& decision) const
{
    // The acknowledges of the courses of action build an OR, the highest priority wins (2.4.2.4.4 Table 1, p. 14)
    LinkAcknowledge result = acknowledgeOf(decision.treatment);
    if (decision.alsoForwardLocally)
    {
        result = strongerAcknowledge(result, acknowledgeOf(Treatment::ForwardLocally));
    }
    // The acknowledge of the parameters GROUP_IACK_ROUT and PHYS_IACK (KNX 03_05_01 v01.10.01 4.5.5, p. 93)
    return strongerAcknowledge(result, decision.parameterAcknowledge);
}

SBLIB_RAM_FUNCTION LinkAcknowledge CouplerNetworkLayer::acknowledgeOf(const Treatment treatment)
{
    // 2.4.2.4.5.1, p. 14-15: ROUTE_DECREMENTED routes only after the positive acknowledge on the first Subnetwork,
    // ROUTE_LAST acknowledges according to the data link layer of the first Subnetwork, FORWARD_LOCALLY passes the
    // frame on after the positive acknowledge, IGNORE_ACKED acknowledges a frame that addresses the coupler, BUSY is
    // not recommended there. IGNORE_TOTALLY sends no acknowledge.
    if (treatment == Treatment::IgnoreTotally)
    {
        return LinkAcknowledge::None;
    }
    return LinkAcknowledge::Ack;
}

bool CouplerNetworkLayer::repeats(const uint8_t* frame, const PortSide from) const
{
    const SideParameters& side = sideParameters(from);
    if (!lpduIsGroupAddress(frame))
    {
        return side.physRepeat;
    }
    // A broadcast frame is a standard frame to 0000h with the group address type (KNX 03_03_03 v02.01.01 2.2.3,
    // p. 8); an LTE group address with EFF <> 0000b is a multicast frame (2.4.2.4.5.3, p. 19)
    if ((lpduDestinationAddress(frame) == PHY_ADDR_BROADCAST) && (lpduExtendedFrameFormat(frame) == 0))
    {
        return side.broadcastRepeat;
    }
    return side.groupRepeat;
}

SBLIB_RAM_FUNCTION bool CouplerNetworkLayer::routes(const Treatment treatment)
{
    return (treatment == Treatment::RouteDecremented) || (treatment == Treatment::RouteLast);
}

bool CouplerNetworkLayer::prepareRouted(uint8_t* frame, const Treatment treatment) const
{
    if (treatment == Treatment::RouteLast)
    {
        // ROUTE_LAST: the hop count of the second Subnetwork is set to zero (2.4.2.4.5.1, p. 15)
        lpduSetHopCount(frame, 0);
        return true;
    }
    if (treatment != Treatment::RouteDecremented)
    {
        return false;
    }
    // ROUTE_DECREMENTED: the hop count is decremented (p. 14). Hop count 7 is decremented as 1 to 6 by the network
    // layer (2.4.2.4.5.2.2, p. 17); KNXnet/IP routing keeps it (03_08_05 v01.05.02 3.9, p. 13), as a parameter.
    const uint8_t hopCount = lpduHopCount(frame);
    if (parameters.keepHopCount7 && (hopCount == HOP_COUNT_MAX))
    {
        return true;
    }
    lpduSetHopCount(frame, static_cast<uint8_t>(hopCount - 1));
    return true;
}

RouteResult CouplerNetworkLayer::route(const ReceivedFrame& frame, const PortSide from, ForwardingPort& to)
{
    RouteResult result;
    result.decision = decide(frame.octets, from);
    if (frame.length > sizeof(routed))
    {
        return result;
    }
    // The received frame stays as it is, the port of the other side gets a copy with the changed hop count
    memcpy(routed, frame.octets, frame.length);
    if (!prepareRouted(routed, result.decision.treatment))
    {
        return result;
    }
    result.sent = to.send(routed, frame.length);
    return result;
}

SBLIB_RAM_FUNCTION Treatment CouplerNetworkLayer::groupTreatment(const uint16_t destination, const uint8_t hopCount,
                                                                 const PortSide from) const
{
    // 2.4.2.4.5.2.2, p. 17: routing condition TRUE and 0 < C <= 7 ROUTE_DECREMENTED, TRUE and C = 0 IGNORE_ACKED,
    // else IGNORE_TOTALLY; the same for a backbone and a line coupler. Without a coupler address nothing is routed
    // (see setOwnAddress).
    if (!couplerAddress() || !routingCondition(destination, from))
    {
        return Treatment::IgnoreTotally;
    }
    return hopCountTreatment(hopCount);
}

SBLIB_RAM_FUNCTION bool CouplerNetworkLayer::routingCondition(const uint16_t destination, const PortSide from) const
{
    // The parameters of 2.4.2.4.5.2.1 (p. 17) decide first, "route according to the Filter Table" leaves it to
    // Figure 5 (p. 18). They are GROUP_6FFF for the group addresses up to 6FFFh and GROUP_7000 for the higher ones
    // (KNX 03_05_01 v01.10.01 4.5.6, p. 93-94): UNLOCK generally routes, LOCK generally blocks, ROUT is the filter
    // table.
    const SideParameters& side = sideParameters(from);
    GroupRouting routing = side.groupHigh;
    if (destination <= GROUP_LOW_MAX)
    {
        routing = side.groupLow;
    }
    if (routing != GroupRouting::FilterTable)
    {
        return routing == GroupRouting::Route;
    }
    // Figure 5: device object loaded, filter table loaded, Filter Table Use, evaluation of the filter table
    return parameters.deviceObjectLoaded && parameters.filterTableLoaded && parameters.filterTableUse &&
           filterTable.positive(destination);
}

SBLIB_RAM_FUNCTION Decision CouplerNetworkLayer::individualDecision(const uint16_t destination, const uint8_t hopCount,
                                                                    const PortSide from) const
{
    // PHYS_IACK (KNX 03_05_01 v01.10.01 4.5.5, p. 93): 3 negatively acknowledges all frames, "the Coupler shall be
    // protected too", so none is routed or forwarded locally; 2 acknowledges all frames; 1 is the normal acknowledge
    // of the course of action
    Decision decision;
    const PhysAck physAck = sideParameters(from).physAck;
    if (physAck == PhysAck::Nack)
    {
        decision.parameterAcknowledge = LinkAcknowledge::Nack;
        return decision;
    }
    if (physAck == PhysAck::All)
    {
        decision.parameterAcknowledge = LinkAcknowledge::Ack;
    }
    decision.treatment = individualTreatment(destination, hopCount, from);
    return decision;
}

SBLIB_RAM_FUNCTION Treatment CouplerNetworkLayer::individualTreatment(const uint16_t destination,
                                                                      const uint8_t hopCount, const PortSide from) const
{
    // The frames to the own address are forwarded locally in every case, with PHYS_UNLOCK and PHYS_LOCK too: the
    // coupler stays manageable. Without a coupler address nothing else is routed (see setOwnAddress).
    if (destination == ownAddress)
    {
        return Treatment::ForwardLocally;
    }
    if (!couplerAddress())
    {
        return Treatment::IgnoreTotally;
    }
    // PHYS_FRAME (KNX 03_05_01 v01.10.01 4.5.5, p. 92): UNLOCK routes all frames, LOCK none, "independent of the
    // Coupler Mode", so UNLOCK routes by the hop count alone; ROUT decides by the flow charts below
    const PhysRouting physRouting = sideParameters(from).physRouting;
    if (physRouting == PhysRouting::Unlock)
    {
        return hopCountTreatment(hopCount);
    }
    if (physRouting == PhysRouting::Lock)
    {
        return Treatment::IgnoreTotally;
    }

    // inside: the destination lies below the coupler. Its own address, the branch "D = 00h" (line coupler) or
    // "SD = 00h" (backbone coupler) of the flow charts, is forwarded locally above.
    //  - line coupler (Figure 6 and 8, p. 20-21): ZS = own Subnetwork Address
    //  - backbone coupler (Figure 10 and 12, p. 23-25): Z = own Area Address
    const bool lineCoupler = (ownAddress & LINE_Msk) != 0;
    bool inside = (destination >> Z_Pos) == (ownAddress >> Z_Pos);
    if (lineCoupler)
    {
        inside = (destination >> ZS_Pos) == (ownAddress >> ZS_Pos);
    }
    // Main Line to Line (Figure 6), Backbone Line to Main Line (Figure 10): a destination inside is routed. Line to
    // Main Line (Figure 8), Main Line to Backbone Line (Figure 12): a destination outside is routed.
    const bool toRoute = inside == (from == PortSide::Primary);
    if (!toRoute)
    {
        return Treatment::IgnoreTotally;
    }
    return hopCountTreatment(hopCount);
}

SBLIB_RAM_FUNCTION const CouplerNetworkLayer::SideParameters& CouplerNetworkLayer::sideParameters(
        const PortSide from) const
{
    if (from == PortSide::Secondary)
    {
        return parameters.fromSecondary;
    }
    return parameters.fromPrimary;
}

SBLIB_RAM_FUNCTION bool CouplerNetworkLayer::couplerAddress() const
{
    // x.y.0 line coupler, x.0.0 backbone coupler (KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 16)
    return (ownAddress & D_Msk) == 0;
}

/** @}*/
