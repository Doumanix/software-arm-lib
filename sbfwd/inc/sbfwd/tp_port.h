/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   tp_port.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_TP_PORT_H_
#define SBFWD_TP_PORT_H_

#include "sbfwd/coupler_network_layer.h"
#include "sbfwd/forwarding_port.h"
#include "sbfwd/frame_queue.h"
#include "sblib/eib/bcu_const.h"
#include "sblib/eib/bus.h"
#include "sblib/eib/link_acknowledge.h"
#include <cstdint>

#if !defined(SBLIB_BUS_ACK_FILTER) || !defined(SBLIB_BUS_SEND_RESULT) || !defined(SBLIB_BUS_SEND_KEEP_SOURCE)
#   error "sbfwd_tp needs the bus hooks SBLIB_BUS_ACK_FILTER, SBLIB_BUS_SEND_RESULT and SBLIB_BUS_SEND_KEEP_SOURCE"
#endif

/** @brief What a @ref TpPort does with a frame that the bus takes for the own device */
enum class OwnFrames : uint8_t
{
    ToUpperLayers, //!< Release it to the upper layers of the bus, e.g. BcuBase on the bus of the BCU
    Discard        //!< Discard it: no upper layer reads this bus
};

/**
 * @brief A TP1 line as a port of a coupler: a @ref ForwardingPort over a @ref Bus of the sblib.
 *
 * @details The bus does the medium specific part of TP1: the check octet, the repetitions and the layer-2
 *          acknowledge. For a frame that the bus does not take itself, the acknowledge filter of the bus asks the
 *          network layer of the coupler in the bus interrupt, from the side of this port
 *          (@ref CouplerNetworkLayer::acknowledge, KNX 03_03_03 v02.01.01 2.4.2.4.4, p. 14); a frame to route that
 *          finds the queue of the other side full gets BUSY (see @ref acknowledgeFilter). The frames that the bus
 *          takes come out of its receive queue (@ref received). A frame is sent with the sender address that it
 *          carries (Bus::sendTelegramKeepSource), its result comes from Bus::sendStatus.
 *
 *          The port holds every frame that the bus takes (Bus::holdReceivedTelegrams): the coupler sees it first in
 *          @ref received, the upper layers of the bus (BcuBase, TLayer4) don't. @ref discardReceived passes a frame
 *          that the bus took for the own device (own address, group of the address table, broadcast) on to them,
 *          as without the coupler, and discards a frame that the bus took only for the routing. The coupler
 *          evaluates each frame for routing (KNX 03_03_03 v02.01.01 2.4.2.4.1 c, p. 13) and the own device gets
 *          only its own frames, so in the main loop the coupler takes the frames of the port before BcuBase::loop
 *          runs. Until the upper layers discard a released frame, @ref received tells none.
 */
class TpPort : public ForwardingPort
{
public:
    /**
     * @brief The port of the line of @p bus on the side @p portSide of the coupler with the network layer @p layer.
     * @param bus      - The bus of the line; it must live as long as the port.
     * @param portSide - The side of the coupler on which the line is.
     * @param layer    - The network layer of the coupler; it must live as long as the port.
     * @param ownFrames - What to do with a frame for the own device.
     * @param routedQueue - The queue of the frames that this port routes to the other side (@ref Forwarder); it must
     *                      live as long as the port.
     */
    TpPort(Bus& bus, PortSide portSide, const CouplerNetworkLayer& layer, OwnFrames ownFrames,
           const FrameQueue& routedQueue);

    ~TpPort() override;

    TpPort(const TpPort&) = delete;
    TpPort& operator=(const TpPort&) = delete;

    /**
     * @brief Install the acknowledge filter of the port in the bus and hold the received frames. Call once the bus
     *        is created.
     */
    void begin();

    /** @brief Remove the acknowledge filter of the port from the bus and pass the received frames at once again. */
    void end();

    /**
     * @brief Take a frame to send on the line, with its sender address.
     * @details The network layer tells whether the frame is repeated in case of transmission errors
     *          (@ref CouplerNetworkLayer::repeats, asked with the other side, on which the frame was received): the
     *          bus gets up to 6 repetitions after BUSY and 3 after other acknowledges (KNX 03_05_01 v01.10.01 4.5.5,
     *          p. 93) or none for this frame (Bus::maxSendBusyRetries, Bus::maxSendRetries). Once the sending has
     *          ended (@ref sendResult) and in @ref end the bus gets its defaults again (BUSY_RETRY_DEFAULT and
     *          NACK_RETRY_DEFAULT of bus_const.h) for the frames of the own device: the port owns these numbers.
     * @param frame  - The LPDU without the check octet.
     * @param length - Number of octets in frame.
     * @return True if the port took the frame, false if it is busy or the frame does not fit the bus.
     */
    [[nodiscard]] bool send(const uint8_t* frame, uint16_t length) override;

    /**
     * @brief The oldest frame of the receive queue of the bus that the port holds.
     * @return The frame without the check octet, octets nullptr if there is none.
     */
    [[nodiscard]] ReceivedFrame received() const override;

    /**
     * @brief The frame of @ref received is done: one for the own device goes on to the upper layers (with
     *        OwnFrames::ToUpperLayers), any other one is discarded (Bus::discardReceivedTelegram).
     */
    void discardReceived() override;

    /**
     * @brief Whether the port can't take a frame to send now.
     * @return True while the frame taken last is sent or the bus sends a frame of its own.
     */
    [[nodiscard]] bool busy() const override;

    /**
     * @brief How the sending of the frame taken last ended, from Bus::sendStatus.
     * @details The first call after the end of the sending takes the result and keeps it until the next
     *          @ref send. Lost if by then the bus has ended another frame as well, e.g. one of the own device: then
     *          the result of the frame of the port is not known.
     * @return The result.
     */
    [[nodiscard]] PortSendResult sendResult() const override;

    /**
     * @brief Whether the line has failed, as the application set it last (@ref setMediumFailure).
     * @details The bus does not know the bus voltage of its line; false until the application sets a failure.
     * @return True while the line has failed.
     */
    [[nodiscard]] bool mediumFailure() const override;

    /**
     * @brief Tell the port whether its line has failed, e.g. from a bus voltage input of the line.
     * @details May be called from an interrupt, e.g. the GPIO interrupt of that input: the flag is volatile and read
     *          once per call of @ref mediumFailure in the main loop.
     * @param failed - True while the line has failed, false once it is back.
     */
    void setMediumFailure(bool failed);

private:
    /**
     * The acknowledge filter of the bus (Bus::AckFilter), @p context is the port. Runs in the bus interrupt: the
     * acknowledge of the network layer, BUSY instead for a frame to route when the queue of the other side is full.
     */
    static LinkAcknowledge acknowledgeFilter(void* context, const uint8_t* frame, uint16_t length);

    /** The result of a sending of which @p ended sendings of the bus have ended since, with the status @p status */
    [[nodiscard]] static PortSendResult resultOf(const Bus::SendStatus& status, uint32_t ended);

    /** Give the bus its default repetitions again, after a routed frame */
    void restoreRetries() const;

    Bus& bus;                                    //!< The bus of the line
    const CouplerNetworkLayer& layer;            //!< The network layer of the coupler
    OwnFrames ownFrames;                         //!< What to do with a frame for the own device
    const FrameQueue& routedQueue;               //!< The queue of the frames routed to the other side
    uint8_t sendBuffer[TelegramBufferSize] = {}; //!< The frame being sent, the bus adds the check octet
    uint32_t sendCountBefore = 0;                //!< Bus::sendStatus count before the frame taken last
    //! The frame taken last is being sent. Mutable with @ref endResult: @ref sendResult keeps the result once the
    //! sending has ended.
    mutable bool sending = false;
    mutable PortSendResult endResult = PortSendResult::None; //!< The result of the frame taken last once it ended
    volatile bool lineFailed = false; //!< The line has failed (@ref setMediumFailure, also from an interrupt)
};

#endif /* SBFWD_TP_PORT_H_ */
/** @}*/
