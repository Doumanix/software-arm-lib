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
// octet (area), SD the rest (line and device).
namespace
{
    constexpr uint8_t ZS_Pos = 8;         //!< ZS: area and line address
    constexpr uint16_t D_Msk = 0x00FF;    //!< D: device address
    constexpr uint8_t Z_Pos = 12;         //!< Z: area address
    constexpr uint16_t SD_Msk = 0x0FFF;   //!< SD: line and device address
    constexpr uint16_t LINE_Msk = 0x0F00; //!< The line address: 0 for a backbone coupler, else a line coupler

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
    Decision decision;
    if (!lpduIsGroupAddress(frame))
    {
        decision.treatment = individualTreatment(destination, hopCount, from);
        return decision;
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
        // closed media: routing by the hop count, and the coupler passes the frame to its own management as well
        decision.treatment = hopCountTreatment(hopCount);
        decision.alsoForwardLocally = true;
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
    // The parameter "always acknowledge" (p. 15)
    if (parameters.acknowledgeAlways)
    {
        result = strongerAcknowledge(result, LinkAcknowledge::Ack);
    }
    return result;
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
    // else IGNORE_TOTALLY; the same for a backbone and a line coupler
    if (!routingCondition(destination, from))
    {
        return Treatment::IgnoreTotally;
    }
    return hopCountTreatment(hopCount);
}

SBLIB_RAM_FUNCTION bool CouplerNetworkLayer::routingCondition(const uint16_t destination, const PortSide from) const
{
    // The parameters of 2.4.2.4.5.2.1 (p. 17) decide first, "route according to the Filter Table" leaves it to
    // Figure 5 (p. 18)
    GroupRouting routing = parameters.groupFromPrimary;
    if (from == PortSide::Secondary)
    {
        routing = parameters.groupFromSecondary;
    }
    if (routing != GroupRouting::FilterTable)
    {
        return routing == GroupRouting::Route;
    }
    // Figure 5: device object loaded, filter table loaded, Filter Table Use, evaluation of the filter table
    return parameters.deviceObjectLoaded && parameters.filterTableLoaded && parameters.filterTableUse &&
           filterTable.positive(destination);
}

SBLIB_RAM_FUNCTION Treatment CouplerNetworkLayer::individualTreatment(const uint16_t destination,
                                                                      const uint8_t hopCount, const PortSide from) const
{
    // inside: the destination lies below the coupler; self: it is the address of the coupler itself
    //  - line coupler (Figure 6 and 8, p. 20-21): ZS = own Subnetwork Address, D = 00h
    //  - backbone coupler (Figure 10 and 12, p. 23-25): Z = own Area Address, SD = 00h
    const bool lineCoupler = (ownAddress & LINE_Msk) != 0;
    bool inside = (destination >> Z_Pos) == (ownAddress >> Z_Pos);
    bool self = (destination & SD_Msk) == 0;
    if (lineCoupler)
    {
        inside = (destination >> ZS_Pos) == (ownAddress >> ZS_Pos);
        self = (destination & D_Msk) == 0;
    }

    if (from == PortSide::Primary)
    {
        // Main Line to Line (Figure 6), Backbone Line to Main Line (Figure 10)
        if (!inside)
        {
            return Treatment::IgnoreTotally;
        }
        if (self)
        {
            return Treatment::ForwardLocally;
        }
        return hopCountTreatment(hopCount);
    }

    // Line to Main Line (Figure 8), Main Line to Backbone Line (Figure 12)
    if (!inside)
    {
        return hopCountTreatment(hopCount);
    }
    if (self)
    {
        return Treatment::ForwardLocally;
    }
    return Treatment::IgnoreTotally;
}

/** @}*/
