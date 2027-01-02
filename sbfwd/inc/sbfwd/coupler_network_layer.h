/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   coupler_network_layer.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_COUPLER_NETWORK_LAYER_H_
#define SBFWD_COUPLER_NETWORK_LAYER_H_

#include "sbfwd/forwarding_port.h"
#include "sbfwd/group_filter_table.h"
#include "sblib/eib/bcu_const.h"
#include "sblib/eib/link_acknowledge.h"
#include <cstdint>

/**
 * @brief The courses of action of a router for a received frame (KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 14-15).
 */
enum class Treatment : uint8_t
{
    RouteDecremented, //!< ROUTE_DECREMENTED: routed to the other side with the hop count decremented
    RouteLast,        //!< ROUTE_LAST: routed to the other side with the hop count 0
    ForwardLocally,   //!< FORWARD_LOCALLY: given to the own management of the coupler
    IgnoreTotally,    //!< IGNORE_TOTALLY: ignored, no acknowledge
    IgnoreAcked       //!< IGNORE_ACKED: not routed, but acknowledged by the data link layer
};

/** @brief The routing of standard group addresses in one direction (KNX 03_03_03 v02.01.01 2.4.2.4.5.2.1, p. 17) */
enum class GroupRouting : uint8_t
{
    Block,      //!< generally block routing
    Route,      //!< generally route
    FilterTable //!< route according to the filter table (Figure 5)
};

/**
 * @brief The routing of frames in point-to-point communication mode from one side, PHYS_FRAME of PID_MAIN_LCCONFIG
 *        and PID_SUB_LCCONFIG (KNX 03_05_01 v01.10.01 4.5.5, p. 92).
 */
enum class PhysRouting : uint8_t
{
    Unlock, //!< PHYS_UNLOCK: all frames are routed, independent of the coupler mode
    Lock,   //!< PHYS_LOCK: no frame is routed, independent of the coupler mode
    Rout    //!< PHYS_ROUT: routed by the destination and the own address (Figure 6, 8, 10 and 12 of 03_03_03)
};

/**
 * @brief The layer-2 acknowledge of frames in point-to-point communication mode from one side, PHYS_IACK of
 *        PID_MAIN_LCCONFIG and PID_SUB_LCCONFIG (KNX 03_05_01 v01.10.01 4.5.5, p. 93).
 */
enum class PhysAck : uint8_t
{
    Normal, //!< the frames that are routed or addressed to the coupler itself are acknowledged
    All,    //!< all frames are acknowledged
    Nack    //!< all frames are negatively acknowledged, those to the coupler itself too (protection of a Subnetwork)
};

/**
 * @brief The decision of the network layer of a coupler for one received frame.
 *
 * @details One course of action of the flow charts and, for broadcast frames, FORWARD_LOCALLY in addition
 *          (KNX 03_03_03 v02.01.01 2.4.2.4.5.6.2 Figure 14, p. 26).
 */
struct Decision
{
    Treatment treatment = Treatment::IgnoreTotally; //!< The course of action of the flow chart
    bool alsoForwardLocally = false;                //!< FORWARD_LOCALLY applies in addition
    //! The acknowledge that the parameters ask for independent of the routing: GROUP_IACK_ROUT and PHYS_IACK (KNX
    //! 03_05_01 v01.10.01 4.5.5, p. 93)
    LinkAcknowledge parameterAcknowledge = LinkAcknowledge::None;
};

/** @brief What @ref CouplerNetworkLayer::route did with a frame */
struct RouteResult
{
    Decision decision; //!< The decision for the frame
    bool sent = false; //!< The frame was handed to the port of the other side
};

/**
 * @brief The network layer of a coupler between two media with a hop count: TP1/TP1 and IP/TP1.
 *
 * @details The decision core of a line coupler, a backbone coupler and a KNXnet/IP router (KNX 03_03_03 v02.01.01
 *          2.4.2.4, p. 12-30): which course of action applies to a received frame, which layer-2 acknowledge it gets
 *          and how the routed frame looks. It knows no medium; the ports (@ref ForwardingPort) do the medium specific
 *          part. The role follows from the own individual address (p. 16): x.y.0 is a line coupler, x.0.0 a backbone
 *          coupler. Without such an address (device address not 0, e.g. FFFFh as delivered) only broadcast frames
 *          are routed and the frames to the own address are forwarded locally; see @ref setOwnAddress.
 *          System broadcast services are handled as broadcast: closed media only support the broadcast communication
 *          mode (2.4.2.4.5.7.1 and 2.4.2.4.5.7.2 Figure 15, p. 29-30).
 *          LTE group addresses are ignored totally: there is no LTE Address Routing Table (2.4.2.4.5.3, p. 19).
 *          Not covered: media with a route last flag (TP1/RF, ROUTE_INITIAL), the busy handling of 2.4.2.1.2 and the
 *          queues of the ports (they are in @ref Forwarder).
 */
class CouplerNetworkLayer
{
public:
    /**
     * @brief The parameters for the frames received on one side of the coupler.
     *
     * @details The Router Object has the properties PID_MAIN_* for the Subnetwork on the primary side and PID_SUB_*
     *          for the one on the secondary side (KNX 03_05_01 v01.10.01 4.5.5, p. 92, and 4.5.6, p. 93). They apply to
     *          the frames received on that side, the repetition bits as well: they tell whether such a frame is
     *          repeated when it is sent on the other side (@ref repeats). The defaults are the default values (d) of
     *          p. 92-94.
     */
    struct SideParameters
    {
        PhysRouting physRouting = PhysRouting::Rout; //!< PHYS_FRAME, bits 0-1 of PID 52/53
        bool physRepeat = true;                      //!< PHYS_REPEAT, bit 2 of PID 52/53
        bool broadcastLock = false;                  //!< BROADCAST_LOCK, bit 3 of PID 52/53
        bool broadcastRepeat = true;                 //!< BROADCAST_REPEAT, bit 4 of PID 52/53
        //! GROUP_IACK_ROUT = 0, bit 5 of PID 52/53: all multicast frames are acknowledged, independently of the routing
        bool groupAckAll = false;
        PhysAck physAck = PhysAck::Normal;                 //!< PHYS_IACK, bits 6-7 of PID 52/53
        GroupRouting groupLow = GroupRouting::FilterTable; //!< GROUP_6FFF, bits 0-1 of PID 54/55: up to 6FFFh
        GroupRouting groupHigh = GroupRouting::Route;      //!< GROUP_7000, bits 2-3 of PID 54/55: from 7000h
        bool groupRepeat = true;                           //!< GROUP_REPEAT, bit 4 of PID 54/55
    };

    /**
     * @brief The parameters of the coupler.
     *
     * @details The defaults route nothing by the filter table until the application tells that the device object and
     *          the filter table are loaded. The parameter "always acknowledge" of KNX 03_03_03 v02.01.01 (p. 15) is
     *          groupAckAll with PhysAck::All (KNX 03_05_01 v01.10.01 4.5.5, p. 93).
     */
    struct Parameters
    {
        SideParameters fromPrimary;      //!< Frames received on the primary side (PID_MAIN_*)
        SideParameters fromSecondary;    //!< Frames received on the secondary side (PID_SUB_*)
        bool deviceObjectLoaded = false; //!< Load state of the device object is "loaded" (Figure 5)
        bool filterTableLoaded = false;  //!< Load state of the filter table is "loaded" (Figure 5)
        bool filterTableUse = true;      //!< Parameter "Filter Table Use" (Figure 5)
        //! A routed frame with hop count 7 keeps it (KNX 03_08_05 v01.05.02 3.9, p. 13), instead of the decrement of
        //! the network layer (KNX 03_03_03 v02.01.01 2.4.2.4.5.2.2, p. 17)
        bool keepHopCount7 = false;
    };

    /**
     * @brief The network layer with the filter table @p filterTable.
     * @param filterTable - The filter table of the group addresses; it must live as long as the network layer.
     */
    explicit CouplerNetworkLayer(const GroupFilterTable& filterTable);

    /**
     * @brief Set the own individual address of the coupler, x.y.0 for a line coupler, x.0.0 for a backbone coupler.
     * @details Callable while the bus runs: interrupts are disabled for the store.
     *          An address with a device address other than 0 is no coupler address. Then only broadcast frames are
     *          routed, the frames to the own address are forwarded locally (the coupler stays manageable), all
     *          other frames in point-to-point and multicast communication mode are ignored totally. This is a
     *          product decision between two rules of the specification: "A Router shall be a Line Coupler or a
     *          Backbone Coupler" (KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 16), but "If the Device Address differs
     *          from 0 and Property L2 Coupler Type is not implemented, then the Coupler shall be a TP1 Repeater"
     *          (KNX 03_05_01 v01.10.01 4.5.10.2, p. 100). The first one is taken: a router that repeats every frame
     *          would carry uncontrolled traffic into the IP network.
     * @param address - The individual address.
     */
    void setOwnAddress(uint16_t address);

    /**
     * @brief Set the parameters.
     * @details Callable while the bus runs: interrupts are disabled for the copy, so the bus interrupt sees the old or
     *          the new parameters, never a mix.
     * @param newParameters - The parameters.
     */
    void setParameters(const Parameters& newParameters);

    /**
     * @brief The decision for a frame received on the side @p from. Only reads, callable in the bus interrupt.
     * @param frame - The LPDU, standard or extended frame (at least the header).
     * @param from  - The side on which the frame was received.
     * @return The decision.
     */
    [[nodiscard]] Decision decide(const uint8_t* frame, PortSide from) const;

    /**
     * @brief The layer-2 acknowledge of a frame received on the side @p from (KNX 03_03_03 v02.01.01 2.4.2.4.4,
     *        p. 14). Only reads, callable in the bus interrupt, e.g. from the acknowledge filter of the bus.
     * @param frame - The LPDU, standard or extended frame (at least the header).
     * @param from  - The side on which the frame was received.
     * @return The acknowledge of all courses of action of the frame.
     */
    [[nodiscard]] LinkAcknowledge acknowledge(const uint8_t* frame, PortSide from) const;

    /**
     * @brief The layer-2 acknowledge of a frame with the decision @p decision (KNX 03_03_03 v02.01.01 2.4.2.4.4,
     *        p. 14), for a caller that needs the decision as well. Only reads, callable in the bus interrupt.
     * @param decision - The decision for the frame, from @ref decide.
     * @return The acknowledge of all courses of action of the decision.
     */
    [[nodiscard]] LinkAcknowledge acknowledge(const Decision& decision) const;

    /**
     * @brief Whether a routed frame is repeated in case of transmission errors when it is sent on the other side.
     * @details The bit of the side @p from on which the frame was received decides, by the address type:
     *          PHYS_REPEAT, BROADCAST_REPEAT (PID 52/53) or GROUP_REPEAT (PID 54/55) (KNX 03_05_01 v01.10.01 4.5.5,
     *          p. 93, and 4.5.6, p. 94). The port that sends the frame asks for it, e.g. @ref TpPort.
     * @param frame - The LPDU, standard or extended frame (at least the header).
     * @param from  - The side on which the frame was received, the other side of the port that sends it.
     * @return True if the frame is repeated, false for no repetitions.
     */
    [[nodiscard]] bool repeats(const uint8_t* frame, PortSide from) const;

    /**
     * @brief Whether a course of action routes the frame to the other side. Callable in the bus interrupt.
     * @param treatment - The course of action.
     * @return True for ROUTE_DECREMENTED and ROUTE_LAST (2.4.2.4.5.1, p. 14-15).
     */
    [[nodiscard]] static bool routes(Treatment treatment);

    /**
     * @brief The layer-2 acknowledge that a course of action asks for (KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 14-15).
     * @param treatment - The course of action.
     * @return ACK for all of them but IGNORE_TOTALLY, which has no acknowledge.
     */
    [[nodiscard]] static LinkAcknowledge acknowledgeOf(Treatment treatment);

    /**
     * @brief Change a frame for the other side as its course of action asks: the hop count.
     * @param frame     - The LPDU to change.
     * @param treatment - The course of action.
     * @return True if the course of action routes the frame (ROUTE_DECREMENTED, ROUTE_LAST), false if it is not
     *         routed (frame unchanged).
     */
    [[nodiscard]] bool prepareRouted(uint8_t* frame, Treatment treatment) const;

    /**
     * @brief Decide on a frame of a port and hand it to the port of the other side if it is routed.
     *
     * @details FORWARD_LOCALLY is left to the caller: it passes the frame to the own management if the decision asks
     *          for it.
     * @param frame - The frame that the port of the side @p from received.
     * @param from  - The side of the port that received it.
     * @param to    - The port of the other side.
     * @return The decision and whether the port of the other side took the frame.
     */
    RouteResult route(const ReceivedFrame& frame, PortSide from, ForwardingPort& to);

private:
    /** The parameters for the frames received on the side @p from */
    [[nodiscard]] const SideParameters& sideParameters(PortSide from) const;

    /** Whether the own address is a coupler address, x.y.0 or x.0.0 (p. 16) */
    [[nodiscard]] bool couplerAddress() const;

    /** The treatment for a group destination address (2.4.2.4.5.2.2 and Figure 5) */
    [[nodiscard]] Treatment groupTreatment(uint16_t destination, uint8_t hopCount, PortSide from) const;

    /** The routing condition of a group destination address (Figure 5) */
    [[nodiscard]] bool routingCondition(uint16_t destination, PortSide from) const;

    /** The decision for an individual destination address: PHYS_IACK and the treatment */
    [[nodiscard]] Decision individualDecision(uint16_t destination, uint8_t hopCount, PortSide from) const;

    /** The treatment for an individual destination address (PHYS_FRAME, Figure 6, 8, 10 and 12) */
    [[nodiscard]] Treatment individualTreatment(uint16_t destination, uint8_t hopCount, PortSide from) const;

    const GroupFilterTable& filterTable;     //!< The filter table of the group addresses
    Parameters parameters;                   //!< The parameters
    uint16_t ownAddress = 0;                 //!< The own individual address
    uint8_t routed[TelegramBufferSize] = {}; //!< The copy of a frame for the other side, see @ref route
};

#endif /* SBFWD_COUPLER_NETWORK_LAYER_H_ */
/** @}*/
