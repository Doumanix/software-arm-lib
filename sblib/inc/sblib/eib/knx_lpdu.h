/******************************************************************************
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX LPDU Handling
 * @ingroup SBLIB_MAIN_GROUP
 * @brief
 * @details
 *
 *
 * @{
 *
 * @file   knx_lpdu.h
 * @author Darthyson <darth@maptrack.de> Copyright (c) 2022
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#ifndef SBLIB_KNX_LPDU_H_
#define SBLIB_KNX_LPDU_H_

#include <cstdint>
#include "sblib/eib/bcu_const.h"


/**
 * Default physical address 15.15.255
 */
constexpr uint16_t PHY_ADDR_DEFAULT = 0xffff;

/**
 * Broadcast address 0.0.0
 */
constexpr uint16_t PHY_ADDR_BROADCAST = 0;

/**
 *  KNX Priority
 */
enum KNXPriority : uint8_t
{
    PRIORITY_SYSTEM = 0,
    PRIORITY_HIGH = 1,
    PRIORITY_ALARM = 2,
    PRIORITY_LOW = 3
};

/**
 *  KNX Frame format
 */
enum KNXFrameType
{
    FRAME_STANDARD,
    FRAME_EXTENDED
};

/**
 * Address type flag (AT) in octet 5 of a standard frame, in octet 1 (CTRLE) of an extended frame. This is the
 * same bit as T_GROUP_ADDRESS_FLAG_Pos/_Msk in knx_tpdu.h, seen from the TPDU. The LPDU has its own names
 * because knx_tpdu.h includes this file.
 */
enum LpduAddressType
{
    LPDU_ADDRESS_TYPE_Pos = 7,                                    //!< Position of the address type flag bit
    LPDU_ADDRESS_TYPE_GROUP_Msk = (1UL << LPDU_ADDRESS_TYPE_Pos)  //!< Bitmask of the group address flag
};

/**
 * Bits of the control field (octet 0) of a frame. The LPDU has its own names, so that this header does not
 * bring the macros of bus_const.h into every file that includes it. The frame type bit is
 * SB_TEL_LONG_FRAME_FLAG (1: standard frame, 0: extended frame). For a frame to send the not repeated bit is
 * SB_TEL_REPEAT_FLAG and the data frame bit is SB_TEL_ACK_FRAME_FLAG (1: data or poll frame, 0: acknowledge
 * frame).
 */
enum LpduControlField
{
    LPDU_FRAME_TYPE_Pos = 7,                                      //!< Position of the frame type bit
    LPDU_FRAME_TYPE_STANDARD_Msk = (1UL << LPDU_FRAME_TYPE_Pos),  //!< Bitmask of the frame type bit (standard frame)
    LPDU_NOT_REPEATED_Pos = 5,                                    //!< Position of the not repeated bit
    LPDU_NOT_REPEATED_Msk = (1UL << LPDU_NOT_REPEATED_Pos),       //!< Bitmask of the not repeated bit
    LPDU_DATA_FRAME_Pos = 4,                                      //!< Position of the data frame bit
    LPDU_DATA_FRAME_Msk = (1UL << LPDU_DATA_FRAME_Pos),           //!< Bitmask of the data frame bit
    LPDU_PRIORITY_Pos = 2,                                        //!< Position of the priority
    LPDU_PRIORITY_Msk = (0x03UL << LPDU_PRIORITY_Pos)             //!< Bitmask of the priority
};

/**
 * APDU length, hop count and address type in octet 5 of a standard frame
 */
enum LpduStandardFrame
{
    LPDU_STANDARD_LENGTH_Pos = 0,                                         //!< Position of the APDU length
    LPDU_STANDARD_LENGTH_Msk = (0x0fUL << LPDU_STANDARD_LENGTH_Pos),      //!< Bitmask of the APDU length 0..15
    LPDU_HOP_COUNT_Pos = 4,                                               //!< Position of the hop count
    LPDU_HOP_COUNT_Msk = (0x07UL << LPDU_HOP_COUNT_Pos),                  //!< Bitmask of the hop count 0..7
    //! Bitmask of address type and hop count
    LPDU_ADDRESS_TYPE_HOP_COUNT_Msk = (LPDU_ADDRESS_TYPE_GROUP_Msk | LPDU_HOP_COUNT_Msk)
};

constexpr uint8_t LPDU_HOP_COUNT_DEFAULT = 6;       //!< Hop count of telegrams to send
constexpr uint8_t LPDU_STANDARD_TPCI_INDEX = 6;     //!< Index of the TPCI octet of a standard frame
constexpr uint8_t LPDU_EXTENDED_TPCI_INDEX = 7;     //!< Index of the TPCI octet of an extended frame

static_assert(LPDU_STANDARD_HEADER_LENGTH == LPDU_STANDARD_TPCI_INDEX + 1,
              "the standard header ends with the TPCI octet");
static_assert(LPDU_EXTENDED_HEADER_LENGTH == LPDU_EXTENDED_TPCI_INDEX + 1,
              "the extended header ends with the TPCI octet");

/**
 * Initialize a KNX LPDU telegram
 * @param telegram     Pointer to the telegram buffer
 * @param newPriority  Priority level for the telegram
 * @param newRepeated  Flag indicating if this is a repeated telegram
 * @param newFrameType Frame type (standard or extended)
 */
void initLpdu(uint8_t* telegram, KNXPriority newPriority, bool newRepeated, KNXFrameType newFrameType);

/**
 * Get the control byte from a KNX telegram
 * @param telegram Pointer to the telegram buffer
 * @return The control byte value
 */
uint8_t controlByte(const uint8_t* telegram);

/**
 * Check if a telegram is repeated
 * @param telegram Pointer to the telegram buffer
 * @return true if the telegram is repeated, false otherwise
 */
bool isRepeated(const uint8_t* telegram);

/**
 * Set the repeated flag in a telegram
 * @param telegram Pointer to the telegram buffer
 * @param repeated true to mark as repeated, false otherwise
 */
void setRepeated(uint8_t* telegram, bool repeated);

/**
 * Get the priority of a telegram
 * @param telegram Pointer to the telegram buffer
 * @return The priority level of the telegram
 */
KNXPriority priority(const uint8_t* telegram);

/**
 * Set the priority of a telegram
 * @param telegram Pointer to the telegram buffer
 * @param newPriority The new priority level to set
 */
void setPriority(uint8_t* telegram, KNXPriority newPriority);

/**
 * Get the sender address from a telegram
 * @param telegram Pointer to the telegram buffer
 * @return The sender's physical address
 */
uint16_t senderAddress(const uint8_t* telegram);

/**
 * Set the sender address in a telegram
 * @param telegram Pointer to the telegram buffer
 * @param newSenderAddress The sender's physical address to set
 */
void setSenderAddress(uint8_t* telegram, uint16_t newSenderAddress);

/**
 * Get the destination address from a telegram
 * @param telegram Pointer to the telegram buffer
 * @return The destination address (physical or group)
 */
uint16_t destinationAddress(const uint8_t* telegram);

/**
 * Set the destination address in a telegram
 * @param telegram Pointer to the telegram buffer
 * @param newDestinationAddress The destination address to set
 */
void setDestinationAddress(uint8_t* telegram, uint16_t newDestinationAddress);

/**
 * Get the frame type from a telegram
 * @param telegram Pointer to the telegram buffer
 * @return The frame type (standard or extended)
 */
KNXFrameType frameType(const uint8_t* telegram);

/**
 * Set the frame type in a telegram
 * @param telegram Pointer to the telegram buffer
 * @param newFrameType The frame type to set (standard or extended)
 */
void setFrameType(uint8_t* telegram, KNXFrameType newFrameType);

/*
 * Helpers for both frame formats (KNX 3/2/2 2.2.4 standard frame, 2.2.5 L_Data_Extended frame).
 *
 * Octet  Standard frame                         Extended frame
 *   0    CTRL (frame type bit 7 = 1)            CTRL (frame type bit 7 = 0)
 *   1    source address high                    CTRLE: address type, hop count, extended frame format
 *   2    source address low                     source address high
 *   3    destination address high               source address low
 *   4    destination address low                destination address high
 *   5    address type, hop count, length 0..15  destination address low
 *   6    TPCI                                   length 0..254 (number of octets after the TPCI octet)
 *   7    APDU ...                               TPCI
 */

/**
 * @brief Check whether a telegram is an L_Data_Extended frame.
 * @param telegram Pointer to the telegram buffer
 * @return True if the frame type bit (bit 7 of the control field) is 0
 */
[[nodiscard]] constexpr bool isExtendedFrame(const uint8_t* telegram)
{
    return (telegram[0] & LPDU_FRAME_TYPE_STANDARD_Msk) == 0;
}

/**
 * @brief Index of the TPCI octet.
 * @param telegram Pointer to the telegram buffer
 * @return 6 for a standard frame, 7 for an extended frame
 */
[[nodiscard]] constexpr uint8_t lpduTpciIndex(const uint8_t* telegram)
{
    if (isExtendedFrame(telegram))
    {
        return LPDU_EXTENDED_TPCI_INDEX;
    }
    return LPDU_STANDARD_TPCI_INDEX;
}

/**
 * @brief APDU length of a standard frame: number of octets after the TPCI octet (octet 5, bits 0..3).
 * @param telegram Pointer to the telegram buffer
 * @return The APDU length 0..15
 */
[[nodiscard]] constexpr uint8_t standardFrameApduLength(const uint8_t* telegram)
{
    return telegram[5] & LPDU_STANDARD_LENGTH_Msk;
}

/**
 * @brief APDU length of an extended frame: number of octets after the TPCI octet (octet 6).
 * @param telegram Pointer to the telegram buffer
 * @return The APDU length 0..255 (255 is an escape code and not a valid length)
 */
[[nodiscard]] constexpr uint8_t extendedFrameApduLength(const uint8_t* telegram)
{
    return telegram[6];
}

/**
 * @brief APDU length: number of octets after the TPCI octet.
 * @param telegram Pointer to the telegram buffer
 * @return The APDU length of a standard or an extended frame
 */
[[nodiscard]] constexpr uint8_t lpduApduLength(const uint8_t* telegram)
{
    if (isExtendedFrame(telegram))
    {
        return extendedFrameApduLength(telegram);
    }
    return standardFrameApduLength(telegram);
}

/**
 * @brief Length of a standard frame without the checksum octet.
 * @param telegram Pointer to the telegram buffer
 * @return 7 + APDU length
 */
[[nodiscard]] constexpr uint16_t standardFrameLength(const uint8_t* telegram)
{
    return LPDU_STANDARD_HEADER_LENGTH + standardFrameApduLength(telegram);
}

/**
 * @brief Length of an extended frame without the checksum octet.
 * @param telegram Pointer to the telegram buffer
 * @return 8 + APDU length
 */
[[nodiscard]] constexpr uint16_t extendedFrameLength(const uint8_t* telegram)
{
    return LPDU_EXTENDED_HEADER_LENGTH + extendedFrameApduLength(telegram);
}

/**
 * @brief Length of a telegram without the checksum octet.
 * @param telegram Pointer to the telegram buffer
 * @return The length of a standard or an extended frame
 */
[[nodiscard]] constexpr uint16_t lpduLength(const uint8_t* telegram)
{
    if (isExtendedFrame(telegram))
    {
        return extendedFrameLength(telegram);
    }
    return standardFrameLength(telegram);
}

/**
 * @brief Index of the source address high byte.
 * @param telegram Pointer to the telegram buffer
 * @return 1 for a standard frame, 2 for an extended frame
 */
[[nodiscard]] constexpr uint8_t lpduSenderIndex(const uint8_t* telegram)
{
    if (isExtendedFrame(telegram))
    {
        return 2;
    }
    return 1;
}

/**
 * @brief Source address of a telegram.
 * @param telegram Pointer to the telegram buffer
 * @return The sender's physical address of a standard or an extended frame
 */
[[nodiscard]] constexpr uint16_t lpduSenderAddress(const uint8_t* telegram)
{
    const uint8_t index = lpduSenderIndex(telegram);
    return static_cast<uint16_t>(telegram[index] << 8 | telegram[index + 1]);
}

/**
 * @brief Destination address of a telegram.
 * @param telegram Pointer to the telegram buffer
 * @return The destination address (physical or group) of a standard or an extended frame
 */
[[nodiscard]] constexpr uint16_t lpduDestinationAddress(const uint8_t* telegram)
{
    const uint8_t index = lpduSenderIndex(telegram) + 2;
    return static_cast<uint16_t>(telegram[index] << 8 | telegram[index + 1]);
}

/**
 * @brief Octet with the address type and the hop count.
 * @param telegram Pointer to the telegram buffer
 * @return 5 for a standard frame, 1 (CTRLE) for an extended frame
 */
[[nodiscard]] constexpr uint8_t lpduAddressTypeIndex(const uint8_t* telegram)
{
    if (isExtendedFrame(telegram))
    {
        return 1;
    }
    return 5;
}

/**
 * @brief Address type flag (AT).
 * @param telegram Pointer to the telegram buffer
 * @return True if the destination is a group address, false for a physical address
 */
[[nodiscard]] constexpr bool lpduIsGroupAddress(const uint8_t* telegram)
{
    return (telegram[lpduAddressTypeIndex(telegram)] & LPDU_ADDRESS_TYPE_GROUP_Msk) != 0;
}

// The transport control bits 7..2 of the TPCI octet, 000000b in a T_Data_Broadcast-PDU (KNX 03_03_04 v01.02.03
// Figure 3, page 6); bit 1..0 belong to the APCI
constexpr uint8_t LPDU_TPCI_TRANSPORT_CONTROL_Pos = 2;
constexpr uint8_t LPDU_TPCI_TRANSPORT_CONTROL_Msk = 0x3F << LPDU_TPCI_TRANSPORT_CONTROL_Pos;

/**
 * @brief A T_Data_Broadcast-PDU, the frame of the broadcast services of the individual address (KNX 03_03_07 3.2):
 *        destination 0000h, address type group, the transport control bits of the TPCI octet 000000b
 *        (KNX 03_03_04 v01.02.03 Figure 3, page 6).
 * @details The APCI and the length of the service are not checked.
 * @param telegram Pointer to the telegram buffer, a standard or an extended frame
 * @return True if the frame is a T_Data_Broadcast-PDU
 */
[[nodiscard]] constexpr bool lpduIsIndividualAddressBroadcast(const uint8_t* telegram)
{
    return lpduIsGroupAddress(telegram) && (lpduDestinationAddress(telegram) == PHY_ADDR_BROADCAST) &&
           ((telegram[lpduTpciIndex(telegram)] & LPDU_TPCI_TRANSPORT_CONTROL_Msk) == 0);
}

/**
 * @brief Hop count.
 * @param telegram Pointer to the telegram buffer
 * @return The hop count 0..7
 */
[[nodiscard]] constexpr uint8_t lpduHopCount(const uint8_t* telegram)
{
    return telegram[lpduAddressTypeIndex(telegram)] >> 4 & 0x07;
}

/**
 * @brief Set the hop count of a standard or an extended frame.
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @param hopCount The hop count 0..7, higher bits are ignored
 */
constexpr void lpduSetHopCount(uint8_t* telegram, const uint8_t hopCount)
{
    const uint8_t index = lpduAddressTypeIndex(telegram);
    const uint8_t others = telegram[index] & static_cast<uint8_t>(~LPDU_HOP_COUNT_Msk);
    telegram[index] = static_cast<uint8_t>(others | ((hopCount << LPDU_HOP_COUNT_Pos) & LPDU_HOP_COUNT_Msk));
}

/**
 * @brief Extended frame format (EFF) of an extended frame, CTRLE bits 0..3.
 * @param telegram Pointer to the telegram buffer
 * @return The extended frame format of an extended frame, 0 for a standard frame
 */
[[nodiscard]] constexpr uint8_t lpduExtendedFrameFormat(const uint8_t* telegram)
{
    if (isExtendedFrame(telegram))
    {
        return telegram[1] & 0x0f;
    }
    return 0;
}

/**
 * @brief Set the source address of a standard or an extended frame.
 * @param telegram         Pointer to the telegram buffer, the frame type must be set
 * @param newSenderAddress The sender's physical address
 */
constexpr void lpduSetSenderAddress(uint8_t* telegram, const uint16_t newSenderAddress)
{
    const uint8_t index = lpduSenderIndex(telegram);
    telegram[index] = static_cast<uint8_t>(newSenderAddress >> 8);
    telegram[index + 1] = static_cast<uint8_t>(newSenderAddress & 0xff);
}

/**
 * @brief Set the destination address of a standard or an extended frame.
 * @param telegram              Pointer to the telegram buffer, the frame type must be set
 * @param newDestinationAddress The destination address (physical or group)
 */
constexpr void lpduSetDestinationAddress(uint8_t* telegram, const uint16_t newDestinationAddress)
{
    const uint8_t index = lpduSenderIndex(telegram) + 2;
    telegram[index] = static_cast<uint8_t>(newDestinationAddress >> 8);
    telegram[index + 1] = static_cast<uint8_t>(newDestinationAddress & 0xff);
}

/**
 * @brief Set the address type flag (AT) of a standard or an extended frame.
 * @param telegram     Pointer to the telegram buffer, the frame type must be set
 * @param groupAddress True for a group address, false for a physical address
 */
constexpr void lpduSetGroupAddress(uint8_t* telegram, const bool groupAddress)
{
    const uint8_t index = lpduAddressTypeIndex(telegram);
    if (groupAddress)
    {
        telegram[index] |= LPDU_ADDRESS_TYPE_GROUP_Msk;
    }
    else
    {
        telegram[index] &= static_cast<uint8_t>(~LPDU_ADDRESS_TYPE_GROUP_Msk);
    }
}

/**
 * @brief Set the APDU length (number of octets after the TPCI octet) of a standard or an extended frame.
 * @param telegram   Pointer to the telegram buffer, the frame type must be set
 * @param apduLength 0..15 for a standard frame (octet 5, bits 0..3), 0..254 for an extended frame (octet 6)
 */
constexpr void lpduSetApduLength(uint8_t* telegram, const uint8_t apduLength)
{
    if (isExtendedFrame(telegram))
    {
        telegram[6] = apduLength;
    }
    else
    {
        telegram[5] = static_cast<uint8_t>((telegram[5] & LPDU_ADDRESS_TYPE_HOP_COUNT_Msk) |
                                           (apduLength & LPDU_STANDARD_LENGTH_Msk));
    }
}

/**
 * @brief Write the header of a standard frame (KNX 3/2/2 2.2.4) up to the TPCI octet.
 * @details CTRL: frame type 1, not repeated, priority. Octet 5: address type, hop count, APDU length.
 * @param telegram     Pointer to the telegram buffer
 * @param newPriority  Priority of the frame
 * @param sender       Source address (the bus sets the own address when sending)
 * @param destination  Destination address (physical or group)
 * @param groupAddress True if destination is a group address
 * @param hopCount     Hop count 0..7
 * @param apduLength   Number of octets after the TPCI octet, 0..15
 * @return The index of the TPCI octet (6)
 */
constexpr uint8_t lpduInitStandardFrame(uint8_t* telegram, const KNXPriority newPriority, const uint16_t sender,
                                        const uint16_t destination, const bool groupAddress, const uint8_t hopCount,
                                        const uint8_t apduLength)
{
    telegram[0] = static_cast<uint8_t>(LPDU_FRAME_TYPE_STANDARD_Msk | LPDU_NOT_REPEATED_Msk | LPDU_DATA_FRAME_Msk |
                                       ((newPriority << LPDU_PRIORITY_Pos) & LPDU_PRIORITY_Msk));
    telegram[5] = static_cast<uint8_t>((hopCount << LPDU_HOP_COUNT_Pos) & LPDU_HOP_COUNT_Msk);
    lpduSetSenderAddress(telegram, sender);
    lpduSetDestinationAddress(telegram, destination);
    lpduSetGroupAddress(telegram, groupAddress);
    lpduSetApduLength(telegram, apduLength);
    return lpduTpciIndex(telegram);
}

/**
 * @brief Write the header of an L_Data_Extended frame (KNX 3/2/2 2.2.5) up to the TPCI octet.
 * @details CTRL: frame type 0, not repeated, priority. CTRLE: address type, hop count, extended frame format 0000b.
 * @param telegram     Pointer to the telegram buffer
 * @param newPriority  Priority of the frame
 * @param sender       Source address (the bus sets the own address when sending)
 * @param destination  Destination address (physical or group)
 * @param groupAddress True if destination is a group address
 * @param hopCount     Hop count 0..7
 * @param apduLength   Number of octets after the TPCI octet, 0..254
 * @return The index of the TPCI octet (7)
 */
constexpr uint8_t lpduInitExtendedFrame(uint8_t* telegram, const KNXPriority newPriority, const uint16_t sender,
                                        const uint16_t destination, const bool groupAddress, const uint8_t hopCount,
                                        const uint8_t apduLength)
{
    telegram[0] = static_cast<uint8_t>(LPDU_NOT_REPEATED_Msk | LPDU_DATA_FRAME_Msk |
                                       ((newPriority << LPDU_PRIORITY_Pos) & LPDU_PRIORITY_Msk));
    telegram[1] = static_cast<uint8_t>((hopCount << LPDU_HOP_COUNT_Pos) & LPDU_HOP_COUNT_Msk);
    lpduSetSenderAddress(telegram, sender);
    lpduSetDestinationAddress(telegram, destination);
    lpduSetGroupAddress(telegram, groupAddress);
    lpduSetApduLength(telegram, apduLength);
    return lpduTpciIndex(telegram);
}

/**
 * @brief Set the APDU length of a frame to send and choose the frame format by it.
 * @details A standard frame for an APDU length up to 15 octets, an L_Data_Extended frame for a longer APDU
 *          (KNX 3/2/2 2.2.5.1). If the format changes, the TPCI octet and the APDU octets move with it, so the
 *          APDU can be written before. The priority, the repeat flag and the destination address are kept.
 * @param telegram       Pointer to the telegram buffer, the control field and the destination address must be set
 * @param addressTypeHop Address type (bit 7) and hop count (bits 4..6) as in octet 5 of a standard frame
 * @param apduLength     Number of octets after the TPCI octet, 0..254
 */
constexpr void lpduSetFrameApduLength(uint8_t* telegram, const uint8_t addressTypeHop, const uint8_t apduLength)
{
    const uint16_t destination = lpduDestinationAddress(telegram);
    const bool extended = apduLength > SBLIB_STANDARD_APDU_MAX_LENGTH;
    if (extended && !isExtendedFrame(telegram))
    {
        for (uint16_t i = LPDU_STANDARD_HEADER_LENGTH + apduLength; i > LPDU_STANDARD_TPCI_INDEX; --i)
        {
            telegram[i] = telegram[i - 1];
        }
        telegram[0] &= static_cast<uint8_t>(~LPDU_FRAME_TYPE_STANDARD_Msk);
    }
    else if (!extended && isExtendedFrame(telegram))
    {
        for (uint16_t i = LPDU_STANDARD_TPCI_INDEX; i <= LPDU_STANDARD_TPCI_INDEX + apduLength; ++i)
        {
            telegram[i] = telegram[i + 1];
        }
        telegram[0] |= LPDU_FRAME_TYPE_STANDARD_Msk;
    }

    if (extended)
    {
        telegram[1] = addressTypeHop & LPDU_ADDRESS_TYPE_HOP_COUNT_Msk;
        telegram[6] = apduLength;
    }
    else
    {
        telegram[5] = static_cast<uint8_t>((addressTypeHop & LPDU_ADDRESS_TYPE_HOP_COUNT_Msk) | apduLength);
    }
    lpduSetDestinationAddress(telegram, destination);
}

/**
 * @brief Add octets to the APDU length of a frame to send, see @ref lpduSetFrameApduLength().
 * @param telegram Pointer to the telegram buffer
 * @param octets   Number of octets to add, the sum must not exceed 254
 */
constexpr void lpduAddFrameApduLength(uint8_t* telegram, const uint8_t octets)
{
    lpduSetFrameApduLength(telegram, telegram[lpduAddressTypeIndex(telegram)],
                           static_cast<uint8_t>(lpduApduLength(telegram) + octets));
}

/**
 * Return the area number of a given physical KNX address
 * @param address Individual KNX address
 * @return The area number of the individual address
 */
uint8_t physAddressToArea(uint16_t address);

/**
 * Return the line number of a given physical KNX address
 * @param address Individual KNX address
 * @return The line number of the individual address
 */
uint8_t physAddressToLine(uint16_t address);

/**
 * Return the device number of a given physical KNX address
 * @param address Individual KNX address
 * @return The device number of the individual address
 */
uint8_t physAddressToDevice(uint16_t address);

/**
 * Return the main group of a given KNX group address
 * @param address Group KNX address
 * @return The main group of the group address
 */ 
uint8_t mainGroupAddress(uint16_t address);

/**
 * Return the middle group of a given KNX group address
 * @param address Group KNX address
 * @return The middle group of the group address
 */
uint8_t middleGroupAddress(uint16_t address);

/**
 * Return the low group of a given KNX group address
 * @param address Group KNX address
 * @return The low group of the group address
 */
uint8_t lowGroupAddress(uint16_t address);

#endif /* SBLIB_KNX_LPDU_H_ */
/** @}*/
