/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   forwarder.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_FORWARDER_H_
#define SBFWD_FORWARDER_H_

#include "sbfwd/coupler_network_layer.h"
#include "sbfwd/forwarding_port.h"
#include "sbfwd/frame_queue.h"

/**
 * @brief The forwarding of a coupler between its two ports: from the primary port to the secondary one and back.
 *
 * @details @ref loop takes each received frame of a port, decides on it with the network layer of the coupler and
 *          puts a routed frame, with its new hop count (@ref CouplerNetworkLayer::prepareRouted), into the queue of
 *          the port of the other side. Each queue sends its oldest frame when its port is free; a busy port leaves
 *          the frame in the queue. A full queue leaves the received frame in its port until a place is free; the
 *          port tells BUSY for further frames to route there (e.g. @ref TpPort).
 *          A frame that the port could not send at all (PortSendResult::NotSent, e.g. collisions) is sent again:
 *          after a collision the data link layer shall make another attempt (KNX 03_02_02 v01.03.03 2.3.1, p. 35).
 *          A frame that was not confirmed is not sent again: the data link layer of the port has repeated it
 *          nak_retry or busy_retry times already, as many as the specification asks for (2.4.2, p. 40).
 *          A port whose medium has failed (ForwardingPort::mediumFailure) gets no frame: its queue waits until the
 *          medium is back, KNX 03_03_03 v02.01.01 asks nothing else of a coupler (2.4.2.1.2, p. 11).
 *          FORWARD_LOCALLY is left to the ports: a port passes a frame for the own device to the own management.
 */
class Forwarder
{
public:
    /**
     * @brief The forwarding between @p primary and @p secondary.
     * @param layer       - The network layer of the coupler.
     * @param primary     - The port of the primary side.
     * @param secondary   - The port of the secondary side.
     * @param toPrimary   - The queue of the frames for the primary port.
     * @param toSecondary - The queue of the frames for the secondary port.
     * All of them must live as long as the forwarder.
     */
    Forwarder(const CouplerNetworkLayer& layer, ForwardingPort& primary, ForwardingPort& secondary,
              FrameQueue& toPrimary, FrameQueue& toSecondary);

    Forwarder(const Forwarder&) = delete;
    Forwarder& operator=(const Forwarder&) = delete;

    /**
     * @brief Route the received frames of both ports and send the queued ones. Call it in the main loop, before
     *        the loop of the BCU (see @ref TpPort).
     */
    void loop();

private:
    /** One port with the queue of its frames to send */
    struct Side
    {
        ForwardingPort& port; //!< The port
        FrameQueue& queue;    //!< The frames to send on the port
        bool sending = false; //!< The oldest frame of the queue was handed to the port
    };

    /** Take the received frames of @p from into the queue of @p to, as long as there is a place */
    void takeReceived(const Side& from, Side& to);

    /** Send the oldest frame of @p side or end its sending */
    void sendQueued(Side& side);

    const CouplerNetworkLayer& layer; //!< The network layer of the coupler
    Side primary;                     //!< The primary side
    Side secondary;                   //!< The secondary side
};

#endif /* SBFWD_FORWARDER_H_ */
/** @}*/
