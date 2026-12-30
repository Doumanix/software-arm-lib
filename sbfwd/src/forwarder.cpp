/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   forwarder.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/forwarder.h"

Forwarder::Forwarder(const CouplerNetworkLayer& layer, ForwardingPort& primary, ForwardingPort& secondary,
                     FrameQueue& toPrimary, FrameQueue& toSecondary) :
    layer(layer),
    primary{primary, toPrimary},
    secondary{secondary, toSecondary}
{}

void Forwarder::loop()
{
    takeReceived(primary, secondary);
    takeReceived(secondary, primary);
    sendQueued(primary);
    sendQueued(secondary);
}

void Forwarder::takeReceived(const Side& from, Side& to)
{
    // Each pass discards the frame of received(), so the loop ends with the receive queue of the port
    for (ReceivedFrame frame = from.port.received(); frame.octets != nullptr; frame = from.port.received())
    {
        const Decision decision = layer.decide(frame.octets, from.port.side());
        if (CouplerNetworkLayer::routes(decision.treatment))
        {
            // No place: the frame waits in the port, which tells BUSY for the next ones
            uint8_t* routed = to.queue.push(frame.octets, frame.length);
            if (routed == nullptr)
            {
                return;
            }
            static_cast<void>(layer.prepareRouted(routed, decision.treatment));
        }
        from.port.discardReceived();
    }
}

void Forwarder::sendQueued(Side& side)
{
    if (side.sending)
    {
        const PortSendResult result = side.port.sendResult();
        if (result == PortSendResult::Pending)
        {
            return;
        }
        side.sending = false;
        // Not sent at all: another attempt (KNX 03_02_02 v01.03.03 2.3.1, p. 35). Any other end is final, the port
        // has made the repetitions of its data link layer (2.4.2, p. 40).
        if (result != PortSendResult::NotSent)
        {
            side.queue.pop();
        }
    }
    if (side.queue.empty() || side.port.busy())
    {
        return;
    }
    const QueuedFrame& frame = side.queue.front();
    side.sending = side.port.send(frame.octets, frame.length);
    // A free port that refuses the frame never takes it (too long for the medium)
    if (!side.sending)
    {
        side.queue.pop();
    }
}

/** @}*/
