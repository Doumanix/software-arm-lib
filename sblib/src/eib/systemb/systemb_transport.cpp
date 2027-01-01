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
 * @file   systemb_transport.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/systemb/transport.h"
#include "sblib/eib/knx_npdu.h"
#include "sblib/eib/knx_tpdu.h"
#include "systemb_services_apdu.h"
#include <algorithm>
#include <cstring>

using namespace systemBServicesApdu;

namespace
{
    /// A broadcast response: the TPCI octet and an APDU of up to SBLIB_MAX_APDU_LENGTH octets behind it
    constexpr uint16_t BROADCAST_RESPONSE_SIZE = TPCI_OCTET_COUNT + SBLIB_MAX_APDU_LENGTH;

#   ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
    /// The hop count 7, the largest one (KNX 03_03_03 v02.01.01 2.2: hop_count_type 7 or Network Layer parameter)
    constexpr uint8_t HOP_COUNT_7 = LPDU_HOP_COUNT_Msk >> LPDU_HOP_COUNT_Pos;

    /**
     * @return the hop count of the response to the broadcast request @p telegram: the coupler answers
     *         A_NetworkParameter_Read with the hop count 7 if the request had 7, else with the Network Layer parameter
     *         (KNX 03_05_01 v01.10.01 4.5.2.2); the responses of the other services keep the Network Layer parameter
     */
    constexpr uint8_t responseHopCount(const ApciCommand apciCmd, const uint8_t* telegram)
    {
        if ((apciCmd == APCI_NETWORKPARAMETER_READ_PDU) && (lpduHopCount(telegram) == HOP_COUNT_7))
        {
            return HOP_COUNT_7;
        }
        return LPDU_HOP_COUNT_DEFAULT;
    }
#   endif
} // namespace

SystemBTransport::SystemBTransport(SystemBServices& services) :
    TLayer4(TelegramBufferSize),
    services(services)
{}

void SystemBTransport::begin()
{
    _begin();
}

void SystemBTransport::process(ManagementLink& from, const uint8_t* lpdu, const TelegramLength length)
{
    if (!validFrame(lpdu, length))
    {
        from.discardReceived();
        return;
    }

    // a copy in a buffer of the lib size: the state machine reads the APCI octets also behind a frame without APDU
    const uint16_t frameLength = lpduLength(lpdu);
    memcpy(received, lpdu, frameLength);
    std::fill(received + frameLength, received + sizeof(received), 0);

    requestLink = &from;
    if (fromPartnerOverOtherLink(from))
    {
        processOtherPartner();
        discardReceivedTelegram();
        requestLink = nullptr;
        return;
    }

    const bool connectedBefore = directConnection();
    processTelegram(received, static_cast<TelegramLength>(frameLength));
    if (!connectedBefore && directConnection())
    {
        // the T_Connect opened the connection (event E00 in CLOSED, action A1), it stays on this way
        connectionLink = &from;
    }
    requestLink = nullptr;
}

void SystemBTransport::linkEnded(const ManagementLink& link)
{
    if (&link != connectionLink)
    {
        return;
    }

    connectionLink = nullptr;
    if (directConnection())
    {
        // action A6 without a way: send() drops its T_Disconnect
        disconnect();
    }
}

bool SystemBTransport::processApci(const ApciCommand apciCmd, unsigned char* telegram,
                                   const TelegramLength /* telLength */, uint8_t* sendBuffer)
{
    // the APDU starts with the TPCI octet, process() checked its length field; the response is written relative to
    // the TPCI octet of the send buffer and moves with it if its length needs an extended frame
    uint8_t responseLength = 0;
    const SystemBServiceResult result =
            services.processApci(apciCmd, telegram + telegramTpciIndex(telegram), lpduApduLength(telegram),
                                 sendBuffer + telegramTpciIndex(sendBuffer), responseLength);
    if (result != SystemBServiceResult::Response)
    {
        return false;
    }
    telegramSetApduLength(sendBuffer, responseLength);
    return true;
}

bool SystemBTransport::processGroupAddressTelegram(const ApciCommand /* apciCmd */, const uint16_t /* groupAddress */,
                                                   unsigned char* /* telegram */, const TelegramLength /* telLength */)
{
    return false;
}

bool SystemBTransport::processBroadCastTelegram(const ApciCommand apciCmd, unsigned char* telegram,
                                                const TelegramLength /* telLength */)
{
    // only a T_Data_Broadcast-PDU (KNX 03_03_04 v01.02.03 Figure 3): a frame to 0000h with other transport control bits
    // or the address type individual is dropped, also for the serial number services
    if (!lpduIsIndividualAddressBroadcast(telegram))
    {
        return false;
    }

    // the services fill the response before the send buffer is taken, without a response it stays free
    uint8_t response[BROADCAST_RESPONSE_SIZE];
    uint8_t responseLength = 0;
    const SystemBServiceResult result = services.processBroadcast(
            apciCmd, telegram + telegramTpciIndex(telegram), lpduApduLength(telegram), response, responseLength);
    if (result != SystemBServiceResult::Response)
    {
        return false;
    }

    // T_Data_Broadcast with the priority system (KNX 03_03_07 v02.01.01 3.2.4) back over the way of the request
    uint8_t* const sendBuffer = acquireSendBuffer();
    lpduInitStandardFrame(sendBuffer, PRIORITY_SYSTEM, ownAddress(), PHY_ADDR_BROADCAST, true,
                          LPDU_HOP_COUNT_DEFAULT, 0);
    telegramSetGroupApduLength(sendBuffer, responseLength);
#   ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
    // the priority system holds for A_NetworkParameter_Response as well (03_03_07 v02.01.01 3.2.6)
    lpduSetHopCount(sendBuffer, responseHopCount(apciCmd, telegram));
#   endif
    memcpy(sendBuffer + telegramTpciIndex(sendBuffer), response, TPCI_OCTET_COUNT + responseLength);
    sendPreparedTelegram();
    return true;
}

void SystemBTransport::discardReceivedTelegram()
{
    if (requestLink != nullptr)
    {
        requestLink->discardReceived();
    }
}

void SystemBTransport::send(unsigned char* telegram, const unsigned short length)
{
    ManagementLink* const link = sendLink();
    if (link == nullptr)
    {
        // the way of the connection is gone (linkEnded()): the frame is dropped and not repeated
        finishedSendingTelegram(true);
        return;
    }

    lpduSetSenderAddress(telegram, ownAddress());
    ManagementLink* const outerLink = sendingLink;
    sendingLink = link;
    // a connection control frame that the way didn't take is repeated at once, over the same way
    finishedSendingTelegram(link->send(telegram, static_cast<TelegramLength>(length)));
    sendingLink = outerLink;
}

bool SystemBTransport::validFrame(const uint8_t* lpdu, const TelegramLength length)
{
    if (length < LPDU_STANDARD_HEADER_LENGTH)
    {
        return false;
    }

    const bool formatRead = (telegramTpciIndex(lpdu) == lpduTpciIndex(lpdu));
    return formatRead && (lpduApduLength(lpdu) <= SBLIB_MAX_APDU_LENGTH) && (lpduLength(lpdu) <= length);
}

bool SystemBTransport::fromPartnerOverOtherLink(const ManagementLink& from) const
{
    if (!directConnection() || (&from == connectionLink))
    {
        return false;
    }

    const bool toOwnAddress =
            !telegramIsGroupAddress(received) && (telegramDestinationAddress(received) == ownAddress());
    const bool fromPartner = (telegramSenderAddress(received) == connectedTo());
    return toOwnAddress && fromPartner && apduConnectionOriented(received + telegramTpciIndex(received));
}

void SystemBTransport::processOtherPartner()
{
    if (apduControlCommand(received + telegramTpciIndex(received)) == T_CONNECT_PDU)
    {
        // event E01: action A10
        sendDisconnect(telegramSenderAddress(received));
    }
    // events E03, E07, E10, E14: action A0
}

void SystemBTransport::sendDisconnect(const uint16_t address)
{
    // A10: T_Disconnect with the priority system and the sequence number 0 back to the sender
    uint8_t* const sendBuffer = acquireSendBuffer();
    const uint8_t tpciIndex =
            lpduInitStandardFrame(sendBuffer, PRIORITY_SYSTEM, ownAddress(), address, false, LPDU_HOP_COUNT_DEFAULT, 0);
    sendBuffer[tpciIndex] = T_DISCONNECT_PDU;
    sendPreparedTelegram();
}

ManagementLink* SystemBTransport::sendLink() const
{
    if (sendingLink != nullptr)
    {
        return sendingLink;
    }
    if (requestLink != nullptr)
    {
        return requestLink;
    }
    return connectionLink;
}

/** @}*/
