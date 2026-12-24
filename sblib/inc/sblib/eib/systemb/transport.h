/**************************************************************************//**
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX
 * @ingroup SBLIB_MAIN_GROUP
 * @brief
 * @details
 *
 *
 * @{
 *
 * @file   transport.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_TRANSPORT_H_
#define SBLIB_EIB_SYSTEMB_TRANSPORT_H_

#include "sblib/eib/apci.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/eib/knx_tlayer4.h"
#include "sblib/eib/systemb/management_link.h"
#include "sblib/eib/systemb/services.h"
#include <cstdint>

/**
 * @brief The transport layer of a System B device that has no BCU: the state machine of @ref TLayer4 (Style 3, one
 *        connection, its time limits and repetitions) over the ways of the device (@ref ManagementLink), with the
 *        application layer services of @ref SystemBServices.
 * @details
 *          - A connectionless response goes back over the way of its request.
 *          - A T_Connect binds the connection to its way: the responses, T_ACK, T_NAK, repetitions and the
 *            T_Disconnect of the connection go only over this way.
 *          - The partner of the connection on another way is another partner. Its T_Connect is answered with a
 *            T_Disconnect over its way (event E01, action A10), its T_Disconnect, T_Data_Connected, T_ACK and T_NAK
 *            are ignored (E03, E07, E10, E14, action A0); KNX 03_03_04 v01.02.03 5.2 (page 18), 5.3 (page 20),
 *            5.4.3 Style 3 (page 24). A partner with another address is told apart by @ref TLayer4 itself.
 *          - When a way ends (linkEnded()), a connection over it ends.
 *
 *          The frames are TP frames without the checksum, sent with ownAddress() as the source address; the device
 *          sets the own address with setOwnAddress(), also when its host gets a new one. The lengths come from the
 *          lib: the frame buffers have TelegramBufferSize octets, an APDU up to SBLIB_MAX_APDU_LENGTH octets.
 *          A way sends a frame at once (ManagementLink::send()), the transport calls nothing of a way from its
 *          own calls of process() or loop() other than send() and discardReceived().
 */
class SystemBTransport final : public TLayer4
{
public:
    /// @param services  the services of the device, must outlive the transport
    explicit SystemBTransport(SystemBServices& services);
    SystemBTransport(const SystemBTransport&) = delete;
    SystemBTransport& operator=(const SystemBTransport&) = delete;

    /// Starts the transport layer without a connection; call it before process() and loop()
    void begin();

    /**
     * @brief Processes the frame @p lpdu that came over the way @p from; the way gets discardReceived() when it is
     *        processed.
     * @details A frame that is shorter than its length field says, that has an APDU longer than
     *          SBLIB_MAX_APDU_LENGTH or that has a frame format that the lib doesn't read (an extended frame with
     *          SBLIB_MAX_APDU_LENGTH 15) is dropped.
     * @param from    the way of the frame, must outlive its connection
     * @param lpdu    the frame from the control field on; a checksum behind it is not read
     * @param length  octets of @p lpdu
     */
    void process(ManagementLink& from, const uint8_t* lpdu, TelegramLength length);

    /**
     * @brief The way @p link is gone (e.g. its tunnel ended): a connection over it ends without a frame, its waiting
     *        response is dropped. A connection over another way stays.
     */
    void linkEnded(const ManagementLink& link);

protected:
    /// Hands a request of the connection or a connectionless one to the services, the response goes back
    bool processApci(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength,
                     uint8_t* sendBuffer) override;

    /**
     * @brief Ignores a group telegram: the core serves the management of the device, its interface objects have
     *        no group objects; the group communication of a device belongs to the device.
     * @return false
     */
    bool processGroupAddressTelegram(ApciCommand apciCmd, uint16_t groupAddress, unsigned char* telegram,
                                     TelegramLength telLength) override;

    /**
     * @brief Hands a broadcast request to @ref SystemBServices::processBroadcast; its response goes back over the way
     *        of the request as a T_Data_Broadcast.
     * @details Only a T_Data_Broadcast-PDU (lpduIsIndividualAddressBroadcast(), KNX 03_03_04 v01.02.03 Figure 3) is
     *          handed over; a frame to 0000h with other transport control bits or the address type individual is
     *          dropped.
     * @return true if there is a response
     */
    bool processBroadCastTelegram(ApciCommand apciCmd, unsigned char* telegram, TelegramLength telLength) override;

    /// The frame of process() is processed, its way gets discardReceived()
    void discardReceivedTelegram() override;

    /// Sends the frame over its way (sendLink()) and reports at once whether the way took it
    void send(unsigned char* telegram, unsigned short length) override;

private:
    /// @return true if the frame of @p length octets can be processed, see process()
    [[nodiscard]] static bool validFrame(const uint8_t* lpdu, TelegramLength length);

    /// @return true if the received frame is a frame of the connection from its partner over another way than its own
    [[nodiscard]] bool fromPartnerOverOtherLink(const ManagementLink& from) const;

    /// The partner of the connection on another way is another partner (E01: A10, E03, E07, E10, E14: A0)
    void processOtherPartner();

    /// Sends a T_Disconnect to @p address over the way of the request (A10)
    void sendDisconnect(uint16_t address);

    /**
     * @return the way of a frame to send: the way of a frame that is repeated at once, else the way of the request
     *         that process() handles, else the way of the connection; nullptr if that way is gone
     */
    [[nodiscard]] ManagementLink* sendLink() const;

    SystemBServices& services;
    ManagementLink* requestLink = nullptr;    //!< the way of the frame that process() handles
    ManagementLink* connectionLink = nullptr; //!< the way of the T_Connect of the connection
    ManagementLink* sendingLink = nullptr;    //!< the way of the frame in send(), its repetitions take the same way
    uint8_t received[TelegramBufferSize] = {};
};

#endif /* SBLIB_EIB_SYSTEMB_TRANSPORT_H_ */
/** @}*/
