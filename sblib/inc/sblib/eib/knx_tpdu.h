/******************************************************************************
 * @addtogroup SBLIB_MAIN_GROUP Selfbus KNX-Library
 * @defgroup SBLIB_SUB_GROUP_KNX KNX TPDU Handling
 * @ingroup SBLIB_MAIN_GROUP
 * @brief   
 * @details 
 *
 *
 * @{
 *
 * @file   knx_tpdu.h
 * @author Darthyson <darth@maptrack.de> Copyright (c) 2022
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#ifndef SBLIB_KNX_TPDU_H_
#define SBLIB_KNX_TPDU_H_

#include <sblib/types.h>
#include "sblib/eib/knx_lpdu.h" // tpciIndex()

#define TPDU_HIGH_BYTE (5)
#define TPDU_LOW_BYTE (6)

/**
 * Transport commands (see KNX 2.1 3/3/4 p.6 Transport Control Field)
 */
enum TPDU
{
    T_CONNECT_PDU = 0x80,    //!< T_Connect-PDU
    T_DISCONNECT_PDU = 0x81, //!< T_Disconnect-PDU
    T_ACK_PDU = 0xc2,        //!< T_ACK-PDU
    T_NACK_PDU = 0xc3        //!< T_NAK-PDU
};

/**
 *  Transport command bit positions and masks
 */
enum
{
    T_CONNECTION_CTRL_COMMAND_Pos = 7,                                      //!< Position of the control command bit
    T_CONNECTION_CTRL_COMMAND_Msk = (1UL << T_CONNECTION_CTRL_COMMAND_Pos), //!< Bitmask to check for an connection control command

    T_ACKNOWLEDGE_Msk = 0xC2,         //!< Bitmask to check for an @ref T_ACK_PDU or @ref T_NACK_PDU
    T_NACK_Pos = 0,                   //!< Position of the @ref T_NACK_PDU bit
    T_NACK_Msk = (1UL << T_NACK_Pos), //!< Bitmask to check for an  @ref T_NACK_PDU bit

    T_IS_SEQUENCED_Pos = 6,                           //!< Position of the TPDU has sequence number bit
    T_IS_SEQUENCED_Msk = (1UL << T_IS_SEQUENCED_Pos), //!< Bitmask to check TPDU has a sequence number

    T_SEQUENCE_NUMBER_Msk = 0x3c,           //!< Bitmask to get the sequence number of an TPDU
    T_SEQUENCED_COMMAND = 0x40,             //!< T_SEQUENCED_COMMAND
    T_SEQUENCE_NUMBER_FIRST_BIT_Pos = 2,    //!< Position of first bit of the sequence number
    T_SEQUENCE_NUMBER_FIRST_BIT_Msk = (1UL << T_SEQUENCE_NUMBER_FIRST_BIT_Pos), //!< Bitmask to get the first bit of the sequence number

    T_GROUP_PDU = 0x00,                                          //!< T_GROUP_PDU
    T_GROUP_ADDRESS_FLAG_Pos = 7,                                //!< Position of address type flag bit
    T_GROUP_ADDRESS_FLAG_Msk = (1UL << T_GROUP_ADDRESS_FLAG_Pos) //!< Bitmask to check for an group address
};

/**
 * Control code of a T_Connect-PDU, T_Disconnect-PDU, T_ACK-PDU and T_NAK-PDU; in a data PDU these bits belong to the
 * APCI (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
 */
constexpr uint8_t T_CONTROL_CODE_Pos = 0;
constexpr uint8_t T_CONTROL_CODE_Msk = 0x03 << T_CONTROL_CODE_Pos;

/**
 * Bits of the transport command, see @ref TPDU: control flag, numbered flag and control code
 */
constexpr uint8_t T_COMMAND_Msk =
        static_cast<uint8_t>(T_CONNECTION_CTRL_COMMAND_Msk | T_IS_SEQUENCED_Msk | T_CONTROL_CODE_Msk);

/**
 * Bits of the TPCI without the APCI bits: control flag, numbered flag and sequence number
 */
constexpr uint8_t T_TPCI_Msk =
        static_cast<uint8_t>(T_CONNECTION_CTRL_COMMAND_Msk | T_IS_SEQUENCED_Msk | T_SEQUENCE_NUMBER_Msk);

/**
 * @brief Get the sequence number of a telegram
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The 4 bit sequence number
 */
inline uint8_t sequenceNumber(const uint8_t* telegram, const uint8_t tpciOctet)
{
    const uint8_t tpci = telegram[tpciOctet];
    if (tpci != 0xFF)
    {
        return ((tpci & T_SEQUENCE_NUMBER_Msk) >> T_SEQUENCE_NUMBER_FIRST_BIT_Pos);
    }
    else
    {
        return (-1);
    }
}

inline uint8_t sequenceNumber(const unsigned char* telegram)
{
    return (sequenceNumber(telegram, tpciIndex(telegram)));
}

/**
 * @brief Get the transport command of a telegram, see @ref TPDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The TPCI octet masked with @ref T_COMMAND_Msk
 */
[[nodiscard]] inline uint8_t tpciCommand(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[tpciOctet] & T_COMMAND_Msk);
}

/**
 * @brief Check for a data PDU without sequence number
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return True if all TPCI bits outside the APCI are 0
 */
[[nodiscard]] inline bool isUnnumberedDataPdu(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return ((telegram[tpciOctet] & T_TPCI_Msk) == 0);
}

/**
 * @brief Get the transport command of a telegram, see @ref TPDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The TPCI octet masked with @ref T_COMMAND_Msk
 */
[[nodiscard]] inline uint8_t tpciCommand(const uint8_t* telegram)
{
    return (telegram[tpciIndex(telegram)] & T_COMMAND_Msk);
}

/**
 * @brief Check for a T_Data_Individual-PDU, T_Data_Group-PDU or T_Data_Broadcast-PDU: a data PDU without sequence
 *        number (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return True if all TPCI bits outside the APCI are 0
 */
[[nodiscard]] inline bool isUnnumberedDataPdu(const uint8_t* telegram)
{
    return ((telegram[tpciIndex(telegram)] & T_TPCI_Msk) == 0);
}

/**
 * @brief Get a TPCI with a sequence number and the sequenced flag set
 * @param tpci              The TPCI octet, its sequence number bits are replaced
 * @param newSequenceNumber The sequence number
 * @return The TPCI octet with the sequence number
 */
[[nodiscard]] constexpr uint8_t sequencedTpci(const uint8_t tpci, const uint8_t newSequenceNumber)
{
    return static_cast<uint8_t>((tpci & ~T_SEQUENCE_NUMBER_Msk) |
                                (newSequenceNumber << T_SEQUENCE_NUMBER_FIRST_BIT_Pos) | T_SEQUENCED_COMMAND);
}

inline void setSequenceNumber(unsigned char* telegram, const uint8_t newSequenceNumber)
{
    const uint8_t index = tpciIndex(telegram);
    telegram[index] = sequencedTpci(telegram[index], newSequenceNumber);
}


#endif /* SBLIB_KNX_TPDU_H_ */
/** @}*/
