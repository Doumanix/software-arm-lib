/**************************************************************************//**
 * @addtogroup SBFWD_MAIN_GROUP Selfbus forwarding core
 * @brief Forwarding core of couplers and routers, next to the sblib
 * @details
 *
 *
 * @{
 *
 * @file   forwarding_port.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBFWD_FORWARDING_PORT_H_
#define SBFWD_FORWARDING_PORT_H_

#include <cstdint>

/**
 * @brief The side of a coupler on which a port is (KNX 03_03_03 v02.01.01 2.4.2.4.5.1, p. 14).
 *
 * @details The primary side is the higher line: the main line of a line coupler, the backbone line of a backbone
 *          coupler (p. 16).
 */
enum class PortSide : uint8_t
{
    Primary,  //!< The main line of a line coupler, the backbone line of a backbone coupler
    Secondary //!< The line of a line coupler, the main line of a backbone coupler
};

/** A frame that a port received: the octets of the LPDU without the check octet */
struct ReceivedFrame
{
    const uint8_t* octets = nullptr; //!< The frame, nullptr if there is none
    uint16_t length = 0;             //!< Number of octets, 0 if there is none
};

/**
 * @brief How the sending of the frame that a port took last ended, as the port of the medium tells it.
 *
 * @details The confirmation of the data link layer (L_Data.con, KNX 03_02_02 v01.03.03 2.4.2, p. 40) and the cases in
 *          which the medium could not send the frame at all.
 */
enum class PortSendResult : uint8_t
{
    None,         //!< The port took no frame yet
    Pending,      //!< The frame is being sent
    Confirmed,    //!< Sent and acknowledged: L_Data.con with l_status = OK
    NotConfirmed, //!< Sent with all repetitions of the data link layer, not acknowledged: l_status = not_ok
    NotSent,      //!< Never sent completely, the medium was not free (e.g. collisions); another attempt may follow
    Lost          //!< Discarded by the medium (stopped, too long) or the result is not known
};

/**
 * @brief One medium interface of a coupler or router: a TP line, the IP routing multicast group or a tunnel.
 *
 * @details A port takes frames to send, hands out the frames that it received in their order, tells whether it can
 *          take a frame now and whether its medium has failed. Each port belongs to one side of a coupler; the
 *          coupler evaluates each frame of a port for routing and filtering (KNX 03_03_03 v02.01.01 2.4.2.4.1 c,
 *          p. 13). Frames are LPDUs as on TP1, without the check octet (KNX 03_02_02 v01.03.03 2.2.4 Figure 30,
 *          p. 27). The port does the medium specific part, e.g. the check octet, the repetitions and the acknowledge
 *          on TP1.
 */
class ForwardingPort
{
public:
    /**
     * @brief A port on the side @p portSide.
     * @param portSide - The side of the coupler.
     */
    explicit ForwardingPort(PortSide portSide);

    virtual ~ForwardingPort() = default;

    ForwardingPort(const ForwardingPort&) = delete;
    ForwardingPort& operator=(const ForwardingPort&) = delete;

    /**
     * @brief The side of the coupler on which the port is.
     * @return The side given to the constructor.
     */
    [[nodiscard]] PortSide side() const;

    /**
     * @brief Take a frame to send on the medium of the port.
     *
     * @details The port copies the octets, the buffer of the caller is free again on return. The sender address
     *          stays as it is in the frame.
     * @param frame  - The LPDU without the check octet.
     * @param length - Number of octets in frame.
     * @return True if the port took the frame, false if it can't take it now (see @ref busy) or it is too long.
     */
    [[nodiscard]] virtual bool send(const uint8_t* frame, uint16_t length) = 0;

    /**
     * @brief The oldest frame that the port received and that is not discarded yet.
     * @return The frame, octets nullptr if there is none.
     */
    [[nodiscard]] virtual ReceivedFrame received() const = 0;

    /** @brief The frame of @ref received is done, the next one comes. */
    virtual void discardReceived() = 0;

    /**
     * @brief Whether the port can't take a frame to send now.
     * @return True if @ref send would refuse a frame.
     */
    [[nodiscard]] virtual bool busy() const = 0;

    /**
     * @brief How the sending of the frame that @ref send took last ended.
     * @return The result, Pending while it is sent, None before the first frame.
     */
    [[nodiscard]] virtual PortSendResult sendResult() const = 0;

    /**
     * @brief Whether the medium of the port has failed, e.g. no bus voltage on TP1.
     * @return True if the medium is not usable.
     */
    [[nodiscard]] virtual bool mediumFailure() const = 0;

private:
    PortSide portSide; //!< The side of the coupler
};

#endif /* SBFWD_FORWARDING_PORT_H_ */
/** @}*/
