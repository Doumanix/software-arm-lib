/******************************************************************************
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX NPDU Handling
 * @ingroup SBLIB_MAIN_GROUP
 * @brief   
 * @details 
 *
 *
 * @{
 *
 * @file   knx_npdu.h
 * @author Darthyson <darth@maptrack.de> Copyright (c) 2022
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#ifndef SBLIB_KNX_NPDU_H_
#define SBLIB_KNX_NPDU_H_

#include "sblib/eib/bcu_const.h"
#include "sblib/eib/knx_lpdu.h"

#define NPDU_CONTROL_BYTE   (5)

enum NPDU
{
    N_DATA_INDIVIDUAL,
    N_DATA_GROUP,
    N_DATA_BROADCAST,
    N_DATA_SYSTEM_BROADCAST
};

enum Hop_count_type {};

/**
 * Get the size of a telegram, including the protocol header but excluding
 * the checksum byte. The size is calculated by getting the length from byte 5 of the
 * telegram and adding 7 for the protocol overhead. With SBLIB_MAX_APDU_LENGTH > 15
 * also extended frames, see @ref lpduLength(). With the default 15 the result is
 * unchanged, so optimized builds generate the same code.
 *
 * @param tel - the telegram to get the size
 *
 * @return The size of the telegram, excluding the checksum byte.
 */
[[nodiscard]] constexpr int telegramSize(const uint8_t* tel)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    return lpduLength(tel);
#else
    //FIXME telegramSize accesses tel[5] without any check
    return LPDU_STANDARD_HEADER_LENGTH + (tel[NPDU_CONTROL_BYTE] & LPDU_STANDARD_LENGTH_Msk);
#endif
}

/**
 * Get the index of the TPCI octet of a telegram. The APCI starts in this octet and continues
 * in the next one. With SBLIB_MAX_APDU_LENGTH > 15 the index is 6 for a standard frame and 7 for
 * an extended frame, see @ref lpduTpciIndex(). With the default 15 only standard frames are
 * received, the index is the constant 6, so optimized builds generate the same code.
 *
 * @param tel - the telegram
 *
 * @return The index of the TPCI octet.
 */
[[nodiscard]] constexpr uint8_t telegramTpciIndex([[maybe_unused]] const uint8_t* tel)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    return lpduTpciIndex(tel);
#else
    return LPDU_STANDARD_TPCI_INDEX;
#endif
}

/**
 * Get the source address of a telegram. With SBLIB_MAX_APDU_LENGTH > 15 for both frame formats,
 * see @ref lpduSenderAddress(). With the default 15 only standard frames are received and the
 * standard frame function is used, so optimized builds generate the same code.
 *
 * @param tel - the telegram
 *
 * @return The source address.
 */
[[nodiscard]] inline uint16_t telegramSenderAddress(const uint8_t* tel)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    return lpduSenderAddress(tel);
#else
    return senderAddress(tel);
#endif
}

/**
 * Get the destination address of a telegram. With SBLIB_MAX_APDU_LENGTH > 15 for both frame formats,
 * see @ref lpduDestinationAddress(). With the default 15 the standard frame function is used.
 *
 * @param tel - the telegram
 *
 * @return The destination address.
 */
[[nodiscard]] inline uint16_t telegramDestinationAddress(const uint8_t* tel)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    return lpduDestinationAddress(tel);
#else
    return destinationAddress(tel);
#endif
}

/**
 * Get the address type of a telegram. With SBLIB_MAX_APDU_LENGTH > 15 for both frame formats,
 * see @ref lpduIsGroupAddress(). With the default 15 the address type bit of a standard frame is checked.
 *
 * @param tel - the telegram
 *
 * @return True if the destination is a group address, false for an individual address.
 */
[[nodiscard]] constexpr bool telegramIsGroupAddress(const uint8_t* tel)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    return lpduIsGroupAddress(tel);
#else
    return (tel[NPDU_CONTROL_BYTE] & LPDU_ADDRESS_TYPE_GROUP_Msk) != 0;
#endif
}

/**
 * @brief APDU length: number of octets after the TPCI octet, see @ref lpduApduLength(). With SBLIB_MAX_APDU_LENGTH > 15
 *        for both frame formats; with the default 15 the length field of a standard frame.
 * @param tel Pointer to the telegram buffer
 * @return The APDU length from the length field
 */
[[nodiscard]] constexpr uint8_t telegramApduLength(const uint8_t* tel)
{
    if constexpr (SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH)
    {
        return lpduApduLength(tel);
    }
    return standardFrameApduLength(tel);
}

/**
 * @brief A T_Data_Broadcast-PDU, see @ref lpduIsIndividualAddressBroadcast(). With SBLIB_MAX_APDU_LENGTH > 15 for
 *        both frame formats; with the default 15 only standard frames are received and the octets of a standard
 *        frame are checked.
 * @param tel Pointer to the telegram buffer
 * @return True if the frame is a T_Data_Broadcast-PDU
 */
[[nodiscard]] inline bool telegramIsIndividualAddressBroadcast(const uint8_t* tel)
{
    if constexpr (SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH)
    {
        return lpduIsIndividualAddressBroadcast(tel);
    }
    return telegramIsGroupAddress(tel) && (telegramDestinationAddress(tel) == PHY_ADDR_BROADCAST) &&
           ((tel[LPDU_STANDARD_TPCI_INDEX] & LPDU_TPCI_TRANSPORT_CONTROL_Msk) == 0);
}

/**
 * Set the APDU length (number of octets after the TPCI octet) of a telegram to send for an individual
 * destination address, hop count 6. With SBLIB_MAX_APDU_LENGTH > 15 the frame format follows the length:
 * a standard frame up to 15 octets, an extended frame above (KNX 3/2/2 2.2.5.1), see
 * @ref lpduSetFrameApduLength(). Octets of the APDU written before move with the TPCI octet, so the APDU
 * is addressed relative to @ref telegramTpciIndex() of the send buffer. With the default 15 only standard
 * frames are sent and the stored octet is unchanged, so optimized builds generate the same code.
 *
 * @param tel - the telegram to send, with its control field and destination address
 * @param n - the APDU length
 */
constexpr void telegramSetApduLength(uint8_t* tel, const int n)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    lpduSetFrameApduLength(tel, LPDU_HOP_COUNT_DEFAULT << LPDU_HOP_COUNT_Pos, static_cast<uint8_t>(n));
#else
    tel[NPDU_CONTROL_BYTE] = (LPDU_HOP_COUNT_DEFAULT << LPDU_HOP_COUNT_Pos) + n;
#endif
}

/**
 * Set the APDU length (number of octets after the TPCI octet) of a telegram to send for a group or the
 * broadcast address, hop count 6. Otherwise like @ref telegramSetApduLength().
 *
 * @param tel - the telegram to send, with its control field and destination address
 * @param n - the APDU length
 */
constexpr void telegramSetGroupApduLength(uint8_t* tel, const int n)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    lpduSetFrameApduLength(tel, (LPDU_HOP_COUNT_DEFAULT << LPDU_HOP_COUNT_Pos) | LPDU_ADDRESS_TYPE_GROUP_Msk,
                           static_cast<uint8_t>(n));
#else
    tel[NPDU_CONTROL_BYTE] = (LPDU_HOP_COUNT_DEFAULT << LPDU_HOP_COUNT_Pos) | LPDU_ADDRESS_TYPE_GROUP_Msk | n;
#endif
}

/**
 * Add octets to the APDU length of a telegram to send and keep the address type, see
 * @ref telegramSetApduLength().
 *
 * @param tel - the telegram to send
 * @param n - the number of octets to add
 */
constexpr void telegramAddApduLength(uint8_t* tel, const int n)
{
#if SBLIB_MAX_APDU_LENGTH > SBLIB_STANDARD_APDU_MAX_LENGTH
    lpduAddFrameApduLength(tel, static_cast<uint8_t>(n));
#else
    tel[NPDU_CONTROL_BYTE] += n;
#endif
}


#endif /* SBLIB_KNX_NPDU_H_ */
/** @}*/
