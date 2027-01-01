/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   tp_port.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sbfwd/tp_port.h"
#include "sblib/ram_function.h"
#include <cstring>

namespace
{
    //! The longest frame to send: the bus stores the check octet behind it in the buffer
    constexpr uint16_t SEND_LENGTH_MAX = TelegramBufferSize - LPDU_CHECKSUM_LENGTH;

    // The repetitions of a routed frame that is repeated: "up to 6 times for BUSY acknowledged frames and up to 3
    // times for other acknowledged or not acknowledged frames" (KNX 03_05_01 v01.10.01 4.5.5, p. 93, and 4.5.6,
    // p. 94), busy_retry and nak_retry of the data link layer (KNX 03_02_02 v01.03.03 2.4.2, p. 40)
    constexpr uint8_t ROUTED_BUSY_RETRIES = 6;
    constexpr uint8_t ROUTED_NACK_RETRIES = 3;
    constexpr uint8_t NO_RETRIES = 0; //!< A routed frame that is not repeated

    /** The side on which the frames that a port of the side @p portSide sends were received */
    PortSide otherSide(const PortSide portSide)
    {
        if (portSide == PortSide::Primary)
        {
            return PortSide::Secondary;
        }
        return PortSide::Primary;
    }
} // namespace

TpPort::TpPort(Bus& bus, const PortSide portSide, const CouplerNetworkLayer& layer, const OwnFrames ownFrames,
               const FrameQueue& routedQueue) :
    ForwardingPort(portSide),
    bus(bus),
    layer(layer),
    ownFrames(ownFrames),
    routedQueue(routedQueue)
{}

TpPort::~TpPort()
{
    end();
}

void TpPort::begin()
{
    bus.setAckFilter(acknowledgeFilter, this);
    bus.holdReceivedTelegrams(true);
}

void TpPort::end()
{
    bus.setAckFilter(nullptr, nullptr);
    bus.holdReceivedTelegrams(false);
    restoreRetries();
}

bool TpPort::send(const uint8_t* frame, const uint16_t length)
{
    if (busy() || (length > SEND_LENGTH_MAX))
    {
        return false;
    }
    memcpy(sendBuffer, frame, length);
    // The repetition bit of the side on which the frame was received decides (CouplerNetworkLayer::repeats). Nothing
    // is sent now (busy() is false), so the bus takes the numbers for this frame.
    uint8_t busyRetries = NO_RETRIES;
    uint8_t nackRetries = NO_RETRIES;
    if (layer.repeats(frame, otherSide(side())))
    {
        busyRetries = ROUTED_BUSY_RETRIES;
        nackRetries = ROUTED_NACK_RETRIES;
    }
    bus.maxSendBusyRetries(busyRetries);
    bus.maxSendRetries(nackRetries);
    // The next count of the bus is the ending of this frame
    sendCountBefore = bus.sendStatus().count;
    sending = true;
    bus.sendTelegramKeepSource(sendBuffer, length);
    return true;
}

void TpPort::restoreRetries() const
{
    bus.maxSendBusyRetries(BUSY_RETRY_DEFAULT);
    bus.maxSendRetries(NACK_RETRY_DEFAULT);
}

ReceivedFrame TpPort::received() const
{
    ReceivedFrame frame;
    if (!bus.telegramHeld())
    {
        return frame;
    }
    frame.octets = bus.telegram;
    frame.length = static_cast<uint16_t>(bus.telegramLen - LPDU_CHECKSUM_LENGTH);
    return frame;
}

void TpPort::discardReceived()
{
    if (!bus.telegramHeld())
    {
        return;
    }
    // The own device gets its frames as without the coupler; a frame taken only for the routing must not reach the
    // transport layer
    if (bus.telegramForOwnDevice() && (ownFrames == OwnFrames::ToUpperLayers))
    {
        bus.releaseReceivedTelegram();
        return;
    }
    bus.discardReceivedTelegram();
}

bool TpPort::busy() const
{
    return bus.sendingFrame() || (sendResult() == PortSendResult::Pending);
}

PortSendResult TpPort::sendResult() const
{
    if (!sending)
    {
        return endResult;
    }
    const Bus::SendStatus status = bus.sendStatus();
    const uint32_t ended = (status.count - sendCountBefore) & Bus::SEND_COUNT_Msk;
    if (ended == 0)
    {
        return PortSendResult::Pending;
    }
    // The sending has ended: its result stays as it is, later endings of the bus (e.g. frames of the own device, the
    // count running round after 2^24) don't change it. The frames of the own device get the repetitions of the bus
    // again.
    sending = false;
    endResult = resultOf(status, ended);
    restoreRetries();
    return endResult;
}

PortSendResult TpPort::resultOf(const Bus::SendStatus& status, const uint32_t ended)
{
    // More than one ending: a later frame ended as well, its result hides the one of the port (Bus::sendStatus)
    if (ended > 1)
    {
        return PortSendResult::Lost;
    }
    switch (status.result)
    {
        case Bus::SendResult::Acknowledged:
            return PortSendResult::Confirmed;
        case Bus::SendResult::NotAcknowledged:
            return PortSendResult::NotConfirmed;
        case Bus::SendResult::NotSent:
            return PortSendResult::NotSent;
        default:
            return PortSendResult::Lost;
    }
}

bool TpPort::mediumFailure() const
{
    return lineFailed;
}

void TpPort::setMediumFailure(const bool failed)
{
    lineFailed = failed;
}

SBLIB_RAM_FUNCTION LinkAcknowledge TpPort::acknowledgeFilter(void* context, const uint8_t* frame,
                                                             [[maybe_unused]] const uint16_t length)
{
    // The bus asks only for frames that it does not take itself, at least 8 octets: the header is there
    const auto* port = static_cast<const TpPort*>(context);
    const Decision decision = port->layer.decide(frame, port->side());
    LinkAcknowledge result = port->layer.acknowledge(decision);
    // No place in the queue of the other side: BUSY concerning the routing, it outweighs the ACK (KNX 03_03_03
    // v02.01.01 2.4.2.4.4 Table 1 and EXAMPLE 1, p. 14); the sender repeats the frame after 150 bit times (KNX
    // 03_02_02 v01.03.03 2.4.2, p. 40). 03_03_03 names a busload above 90 % as the reason for BUSY (2.4.2.1.2,
    // p. 11), a full queue is not named there.
    if (CouplerNetworkLayer::routes(decision.treatment) && port->routedQueue.full())
    {
        result = strongerAcknowledge(result, LinkAcknowledge::Busy);
    }
    return result;
}

/** @}*/
