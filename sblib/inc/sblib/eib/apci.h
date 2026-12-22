/*
 *  apci.h - Telegram application types.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#ifndef SBLIB_KNX_APCI_H_
#define SBLIB_KNX_APCI_H_

#include <sblib/types.h>
#include "sblib/bits.h"
#include "sblib/eib/bcu_const.h"
#include "sblib/eib/knx_lpdu.h"

#define APCI_HIGH_BYTE       (6)
#define APCI_LOW_BYTE        (7)

// APCI bits 9 and 8 in the bits 1 and 0 of the TPCI octet (KNX 03_03_07 v02.01.01 2.1, Figure 3, p. 8)
constexpr uint8_t APCI_HIGH_BITS_Pos = 0;
constexpr uint8_t APCI_HIGH_BITS_Msk = 0x03 << APCI_HIGH_BITS_Pos;

// Additional data (e.g. 6 bit or less group value, ADC channel number, memory number) in the lower 6 bits of the
// second APCI octet, the bits 7 and 6 of that octet belong to the APCI
// (KNX 03_03_07 v02.01.01: A_GroupValue_Response 3.1.2 Figure 6 p. 14, A_GroupValue_Write 3.1.3 Figure 8 p. 17,
// A_ADC_Response 3.5.2 Figure 73 p. 107, A_Memory_Response 3.5.3 Figure 75 p. 109).
constexpr uint8_t APCI_ADDITIONAL_DATA_Pos = 0;
constexpr uint8_t APCI_ADDITIONAL_DATA_Msk = 0x3f << APCI_ADDITIONAL_DATA_Pos;

/**
 * Octet of the first data byte of an A_GroupValue_Response-PDU or A_GroupValue_Write-PDU with a value of more than
 * 6 bit (KNX 03_03_07 v02.01.01 3.1.2 Figure 6 p. 14, 3.1.3 Figure 8 p. 17)
 */
constexpr uint8_t APCI_GROUP_VALUE_DATA_OFFSET = APCI_LOW_BYTE + 1;

/**
 * A_Memory_Read-PDU, A_Memory_Response-PDU and A_Memory_Write-PDU: octets and limits,
 * the number uses @ref APCI_ADDITIONAL_DATA_Msk
 * @details <br>see KNX spec 2.1 3/3/7 3.5.3 and 3.5.4</b>
 */
constexpr uint8_t APCI_MEMORY_ADDRESS_HIGH_BYTE = APCI_LOW_BYTE + 1;                //!< Octet of the address high byte
constexpr uint8_t APCI_MEMORY_ADDRESS_LOW_BYTE = APCI_MEMORY_ADDRESS_HIGH_BYTE + 1; //!< Octet of the address low byte
constexpr uint8_t APCI_MEMORY_DATA_OFFSET = APCI_MEMORY_ADDRESS_LOW_BYTE + 1;       //!< Octet of the first data byte

/**
 * APDU octets in front of the data: number and address
 */
constexpr uint8_t APCI_MEMORY_HEADER_LENGTH = APCI_MEMORY_DATA_OFFSET - APCI_LOW_BYTE;

/**
 * Largest number that fits into a standard frame
 */
constexpr uint8_t APCI_MEMORY_MAX_NUMBER = LPDU_STANDARD_MAX_APDU_LENGTH - APCI_MEMORY_HEADER_LENGTH;

/**
 * Largest number the 6 bit field of an A_Memory-PDU holds
 * (KNX 03_03_07 v02.01.01 3.5.3, p. 109, and 3.5.4, p. 111: 1 to 63 octets)
 */
constexpr uint8_t APCI_MEMORY_MAX_FIELD_NUMBER = APCI_ADDITIONAL_DATA_Msk >> APCI_ADDITIONAL_DATA_Pos;

/**
 * @brief Largest number of an A_Memory-PDU for a longest APDU
 * @details The number shall not exceed the maximum APDU length - 3 (KNX 03_03_07 v02.01.01 3.5.3, p. 111, and 3.5.4,
 *          p. 113) and the 6 bit field.
 * @param maxApduLength Longest APDU, 15..254
 * @return The largest number, 12 for 15, 63 from 66 on
 */
[[nodiscard]] constexpr uint8_t apciMemoryMaxNumber(const uint8_t maxApduLength)
{
    if (maxApduLength - APCI_MEMORY_HEADER_LENGTH > APCI_MEMORY_MAX_FIELD_NUMBER)
    {
        return APCI_MEMORY_MAX_FIELD_NUMBER;
    }
    return static_cast<uint8_t>(maxApduLength - APCI_MEMORY_HEADER_LENGTH);
}

/**
 * Largest number of an A_Memory_Response-PDU the telegram buffers hold (see TelegramBufferSize):
 * 12 with SBLIB_MAX_APDU_LENGTH 15, 63 with 254
 */
constexpr uint8_t APCI_MEMORY_MAX_BUFFER_NUMBER = apciMemoryMaxNumber(SBLIB_MAX_APDU_LENGTH);

/**
 * A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU and A_PropertyValue_Write-PDU: octets and fields
 * (KNX 03_03_07 v02.01.01 3.4.4.1, Figures 46 and 47, p. 63, and 3.4.4.2, Figure 48, p. 66)
 */
constexpr uint8_t APCI_PROPERTY_OBJECT_INDEX_BYTE = APCI_LOW_BYTE + 1;               //!< Octet of the object index
constexpr uint8_t APCI_PROPERTY_ID_BYTE = APCI_PROPERTY_OBJECT_INDEX_BYTE + 1;       //!< Octet of the property ID
constexpr uint8_t APCI_PROPERTY_COUNT_BYTE = APCI_PROPERTY_ID_BYTE + 1;              //!< Octet of count and start index
constexpr uint8_t APCI_PROPERTY_START_INDEX_LOW_BYTE = APCI_PROPERTY_COUNT_BYTE + 1; //!< Octet of start index 7..0
constexpr uint8_t APCI_PROPERTY_DATA_OFFSET = APCI_PROPERTY_START_INDEX_LOW_BYTE + 1; //!< Octet of the first data byte

/**
 * Octet of the property index of an A_PropertyDescription_Read-PDU, behind object index and property ID as in
 * the property value PDUs (KNX 03_03_07 v02.01.01 3.4.3.1, Figure 29, p. 56)
 */
constexpr uint8_t APCI_PROPERTY_DESCRIPTION_INDEX_BYTE = APCI_PROPERTY_ID_BYTE + 1;

/**
 * Octet of the read count of an A_ADC_Read-PDU (KNX 03_03_07 v02.01.01 3.5.2, Figure 72, p. 106)
 */
constexpr uint8_t APCI_ADC_READ_COUNT_BYTE = APCI_LOW_BYTE + 1;

/**
 * A_Restart-PDU with restart type 1: octets of erase code and channel number
 * (KNX 03_03_07 v02.01.01 3.4.2.2, Figure 40, p. 52)
 */
constexpr uint8_t APCI_RESTART_ERASE_CODE_BYTE = APCI_LOW_BYTE + 1;
constexpr uint8_t APCI_RESTART_CHANNEL_NUMBER_BYTE = APCI_RESTART_ERASE_CODE_BYTE + 1;

/**
 * A_IndividualAddressSerialNumber_Read-PDU and A_IndividualAddressSerialNumber_Write-PDU: the serial number of
 * 6 octets, in the write PDU followed by the new address (KNX 03_03_07 v02.01.01 3.2.4, Figure 12, p. 21, and 3.2.5,
 * Figure 14, p. 23)
 */
constexpr uint8_t APCI_SERIAL_NUMBER_OFFSET = APCI_LOW_BYTE + 1; //!< Octet of the first serial number octet
constexpr uint8_t APCI_SERIAL_NUMBER_LENGTH = 6;                 //!< Octets of the serial number
constexpr uint8_t APCI_SERIAL_NUMBER_NEW_ADDRESS_HIGH_BYTE = APCI_SERIAL_NUMBER_OFFSET + APCI_SERIAL_NUMBER_LENGTH;
constexpr uint8_t APCI_SERIAL_NUMBER_NEW_ADDRESS_LOW_BYTE = APCI_SERIAL_NUMBER_NEW_ADDRESS_HIGH_BYTE + 1;

/**
 * Number of elements in the upper 4 bits and start index bits 11..8 in the lower 4 bits of
 * @ref APCI_PROPERTY_COUNT_BYTE
 */
constexpr uint8_t APCI_PROPERTY_COUNT_Pos = 4;
constexpr uint8_t APCI_PROPERTY_COUNT_Msk = 0x0f << APCI_PROPERTY_COUNT_Pos;
constexpr uint8_t APCI_PROPERTY_START_INDEX_HIGH_Pos = 0;
constexpr uint8_t APCI_PROPERTY_START_INDEX_HIGH_Msk = 0x0f << APCI_PROPERTY_START_INDEX_HIGH_Pos;

/**
 * Application Layer commands (APCI)
 * @details <br>see KNX spec 2.1 3/3/7 page 8 ff.</b>
 */
enum ApciCommand
{
    APCI_GROUP_MASK = 0x3c0, /**< APCI_GROUP_MASK */

    APCI_GROUP_VALUE_READ_PDU = 0x000,     //!< A_GroupValue_Read-PDU, multicast
    APCI_GROUP_VALUE_RESPONSE_PDU = 0x040, //!< A_GroupValue_Response-PDU, multicast
    APCI_GROUP_VALUE_WRITE_PDU = 0x080,    //!< A_GroupValue_Write-PDU, multicast

    APCI_INDIVIDUAL_ADDRESS_WRITE_PDU = 0x0c0,    //!< A_IndividualAddress_Write-PDU, broadcast
    APCI_INDIVIDUAL_ADDRESS_READ_PDU = 0x100,     //!< A_IndividualAddress_Read-PDU, broadcast
    APCI_INDIVIDUAL_ADDRESS_RESPONSE_PDU = 0x140, //!< A_IndividualAddress_Response-PDU, broadcast

    APCI_ADC_READ_PDU = 0x180,     //!< A_ADC_Read-PDU, connection-oriented
    APCI_ADC_RESPONSE_PDU = 0x1C0, //!< A_ADC_Response-PDU, connection-oriented

    APCI_SYSTEM_NETWORK_PARAMETER_READ_PDU = 0x1C8,     //!< A_SystemNetworkParameter_Read-PDU, system broadcast
    APCI_SYSTEM_NETWORK_PARAMETER_RESPONSE_PDU = 0x1C9, //!< A_SystemNetworkParameter_Response-PDU, system broadcast
    APCI_SYSTEM_NETWORK_PARAMETER_WRITE_PDU = 0x1CA,    //!< A_SystemNetworkParameter_Write-PDU, system broadcast
    APCI_SYSTEM_NETWORK_PARAMETER_RESERVED_PDU = 0x1CB, //!< planned for future system broadcast service, system broadcast

    APCI_MEMORY_READ_PDU = 0x200,     //!< A_Memory_Read-PDU, connection-oriented
    APCI_MEMORY_RESPONSE_PDU = 0x240, //!< A_Memory_Response-PDU, connection-oriented
    APCI_MEMORY_WRITE_PDU = 0x280,    //!< A_Memory_Write-PDU, connection-oriented

    APCI_USER_MEMORY_READ_PDU = 0x2C0,     //!< A_UserMemory_Read-PDU, connection-oriented
    APCI_USER_MEMORY_RESPONSE_PDU = 0x2C1, //!< A_UserMemory_Response-PDU, connection-oriented
    APCI_USER_MEMORY_WRITE_PDU = 0x2C2,    //!< A_UserMemory_Write-PDU, connection-oriented

    APCI_USER_MEMORY_BIT_WRITE_PDU = 0x2C4, //!< deprecated, A_UserMemoryBit_Write-PDU, connection-oriented

    APCI_USER_MANUFACTURER_INFO_READ_PDU = 0x2C5,     //!< A_UserManufacturerInfo_Read-PDU, connection-oriented
    APCI_USER_MANUFACTURER_INFO_RESPONSE_PDU = 0x2C6, //!< A_UserManufacturerInfo_Response-PDU, connection-oriented

    APCI_FUNCTIONPROPERTY_COMMAND_PDU = 0x2C7,        //!< A_FunctionPropertyCommand-PDU, connectionless and connection-oriented
    APCI_FUNCTIONPROPERTY_STATE_READ_PDU = 0x2C8,     //!< A_FunctionPropertyState_Read-PDU, connectionless and connection-oriented
    APCI_FUNCTIONPROPERTY_STATE_RESPONSE_PDU = 0x2C9, //!< A_FunctionPropertyState_Response-PDU, connectionless and connection-oriented

    APCI_USERMSG_RESERVED_0 = 0x2CA, /**< APCI_USERMSG_RESERVED_0 */
    // ... 0x2CA -> 0x2F7 reserved usermsg
    APCI_USERMSG_RESERVED_45 = 0x2F7, /**< APCI_USERMSG_RESERVED_45 */

    // 0x2F8 -> 0x2FE manufacturer specific area for usermsg
    APCI_USERMSG_MANUFACTURER_0 = 0x2F8, /**< APCI_USERMSG_MANUFACTURER_0 */
    APCI_USERMSG_MANUFACTURER_1 = 0x2F9, /**< APCI_USERMSG_MANUFACTURER_1 */
    APCI_USERMSG_MANUFACTURER_2 = 0x2FA, /**< APCI_USERMSG_MANUFACTURER_2 */
    APCI_USERMSG_MANUFACTURER_3 = 0x2FB, /**< APCI_USERMSG_MANUFACTURER_3 */
    APCI_USERMSG_MANUFACTURER_4 = 0x2FC, /**< APCI_USERMSG_MANUFACTURER_4 */
    APCI_USERMSG_MANUFACTURER_5 = 0x2FD, /**< APCI_USERMSG_MANUFACTURER_5 */
    APCI_USERMSG_MANUFACTURER_6 = 0x2FE, /**< APCI_USERMSG_MANUFACTURER_6 */

    APCI_DEVICEDESCRIPTOR_READ_PDU = 0x300,     //!< A_DeviceDescriptor_Read-PDU, connection-oriented
    APCI_DEVICEDESCRIPTOR_RESPONSE_PDU = 0x340, //!< A_DeviceDescriptor_Response-PDU, connection-oriented

    APCI_BASIC_RESTART_PDU = 0x380, //!< A_Restart-PDU, Basic Restart, connection-oriented

    APCI_MASTER_RESET_PDU = 0x381, //!< A_Restart-PDU, Master Reset, connection-oriented
                                   //!< used by Selfbus bootloader to reset into flash mode
                                   //!< special meaning of eraseCode=T_RESTART_PDU_MASTERRESET_FACTORY_WO_IA and
                                   //!< channelNumber=255 for bootloader mode
    APCI_MASTER_RESET_RESPONSE_PDU = 0x3A1, //!< A_Restart_Response-PDU , connection-oriented


    // 0x3C0 -> 0x3D0 coupler specific?

    APCI_AUTHORIZE_REQUEST_PDU = 0x3d1,  //!< A_Authorize_Request-PDU, connection-oriented
    APCI_AUTHORIZE_RESPONSE_PDU = 0x3d2, //!< A_Authorize_Response-PDU, connection-oriented

    APCI_KEY_WRITE_PDU = 0x3D3, //!< A_Key_Write-PDU, connection-oriented
    APCI_KEY_RESPONSE = 0x3D4,  //!< A_Key_Response-PDU, connection-oriented

    APCI_PROPERTY_VALUE_READ_PDU = 0x3d5,     //!< A_PropertyValue_Read-PDU, connectionless and connection-oriented
    APCI_PROPERTY_VALUE_RESPONSE_PDU = 0x3d6, //!< A_PropertyValue_Response-PDU, connectionless and connection-oriented
    APCI_PROPERTY_VALUE_WRITE_PDU = 0x3d7,    //!< A_PropertyValue_Write-PDU, connectionless and connection-oriented

    APCI_PROPERTY_DESCRIPTION_READ_PDU = 0x3d8,     //!< A_PropertyDescription_Read-PDU, connectionless and connection-oriented
    APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU = 0x3d9, //!< A_PropertyDescription_Response-PDU, connectionless and connection-oriented

    APCI_NETWORKPARAMETER_READ_PDU = 0x3DA,     //!< A_NetworkParameter_Read-PDU, broadcast
    APCI_NETWORKPARAMETER_RESPONSE_PDU = 0x3DB, //!< A_NetworkParameter_Response-PDU, broadcast and connectionless

    APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU = 0x3DC,     //!< A_IndividualAddressSerialNumber_Read-PDU, broadcast
    APCI_INDIVIDUALADDRESS_SERIALNUMBER_RESPONSE_PDU = 0x3DD, //!< A_IndividualAddressSerialNumber_Response-PDU, broadcast
    APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU = 0x3DE,    //!< A_IndividualAddressSerialNumber_Write-PDU, broadcast
};

/**
 * A_Restart-PDU Master Reset Erase Code
 * @details <br>see KNX spec 2.1 3/5/2 3.7.1.2.3.1 page 67</b>
 */
enum RestartPDUMasterReset : uint8_t
{
    T_MASTERRESET_CONFIRMED_RESTART = 0x01, //!< Confirmed restart
    T_MASTERRESET_FACTORY_RESET = 0x02,     //!< Factory reset, channel=0 all resources, channel!=0 only specified resources
    T_MASTERRESET_RESET_IA = 0x03,          //!< Reset physical address to its default (15.15.255)
    T_MASTERRESET_RESET_AP = 0x04,          //!< Reset to default application program
    T_MASTERRESET_RESET_PARAM = 0x05,       //!< Reset application parameter memory, channel=0 all channel, channel!=0 only specified channel
    T_MASTERRESET_RESET_LINKS = 0x06,       //!< Reset link information for group objects (address table, association table), channel=0 all channel, channel!=0 only specified channel
    T_MASTERRESET_FACTORY_WO_IA = 0x07      //!< Factory Reset without physical address erase, channel=0 all channel, channel!=0 only specified channel
};

/**
 * A_Restart_Response-PDU Code
 * @details <br>see KNX spec 2.1 3/5/2 3.7.1.2.3.1 page 68</b>
 */
enum RestartPDUErrorcode
{
    T_RESTART_NO_ERROR = 0x00,
    T_RESTART_ACCESS_DENIED = 0x01,
    T_RESTART_UNSUPPORTED_ERASE_CODE = 0x02,
    T_RESTART_INVALID_CHANNEL_NUMBER = 0x03
};

/**
 * Types of restart for Restart Type 1 PDU
 */
enum class RestartType : uint8_t
{
    None,
    Basic,
    Master,
    MasterIntoBootloader
};

ApciCommand apciCommand(unsigned char* telegram);
void setApciCommand(unsigned char* telegram, ApciCommand newApciCommand, uint8_t additionalData);

/**
 * @brief Get the index of an APDU octet in a telegram of either frame format
 * @details The octets of the APDU follow the TPCI octet, which is octet 6 of a standard frame and octet 7 of an
 *          extended frame (see tpciIndex()).
 * @param tpciOctet     Index of the TPCI octet of the telegram, see tpciIndex()
 * @param standardIndex The index of the octet in a standard frame, e.g. @ref APCI_LOW_BYTE
 * @return The index of the octet in the telegram, 32 bit wide so that it indexes the buffer without narrowing
 */
[[nodiscard]] ALWAYS_INLINE uint32_t apduOctetIndex(const uint8_t tpciOctet, const uint8_t standardIndex)
{
    return (tpciOctet + standardIndex - APCI_HIGH_BYTE);
}

/**
 * @brief Get the index of an APDU octet in a telegram of either frame format
 * @details Use the variant with the index of the TPCI octet to access several octets of one telegram.
 * @param telegram      Pointer to the telegram buffer, the frame type must be set
 * @param standardIndex The index of the octet in a standard frame, e.g. @ref APCI_LOW_BYTE
 * @return The index of the octet in the telegram, 32 bit wide so that it indexes the buffer without narrowing
 */
[[nodiscard]] ALWAYS_INLINE uint32_t apduOctetIndex(const uint8_t* telegram, const uint8_t standardIndex)
{
    return (apduOctetIndex(tpciIndex(telegram), standardIndex));
}

/**
 * @brief Get the 10 bit APCI of a telegram, with the additional data in its lower 6 bits
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The APCI bits 9..0
 */
[[nodiscard]] ALWAYS_INLINE uint16_t apciValue(const uint8_t* telegram, const uint8_t tpciOctet)
{
    const uint8_t highBits =
            (telegram[apduOctetIndex(tpciOctet, APCI_HIGH_BYTE)] & APCI_HIGH_BITS_Msk) >> APCI_HIGH_BITS_Pos;
    return (makeWord(highBits, telegram[apduOctetIndex(tpciOctet, APCI_LOW_BYTE)]));
}

/**
 * @brief Get the 10 bit APCI of a telegram, with the additional data in its lower 6 bits
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The APCI bits 9..0
 */
[[nodiscard]] ALWAYS_INLINE uint16_t apciValue(const uint8_t* telegram)
{
    return (apciValue(telegram, tpciIndex(telegram)));
}

/**
 * @brief Get the additional data in the lower 6 bits of the APCI, e.g. the channel of an A_ADC_Read-PDU or the
 *        descriptor type of an A_DeviceDescriptor_Read-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The 6 bit additional data
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciAdditionalData(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return ((telegram[apduOctetIndex(tpciOctet, APCI_LOW_BYTE)] & APCI_ADDITIONAL_DATA_Msk) >>
            APCI_ADDITIONAL_DATA_Pos);
}

/**
 * @brief Get the additional data in the lower 6 bits of the APCI, e.g. the channel of an A_ADC_Read-PDU or the
 *        descriptor type of an A_DeviceDescriptor_Read-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The 6 bit additional data
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciAdditionalData(const uint8_t* telegram)
{
    return (apciAdditionalData(telegram, tpciIndex(telegram)));
}

/**
 * @brief Get the value of an A_GroupValue_Response-PDU or A_GroupValue_Write-PDU with a value of more than 6 bit
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return Pointer to the first data byte
 */
[[nodiscard]] ALWAYS_INLINE const uint8_t* apciGroupValueData(const uint8_t* telegram)
{
    return (&telegram[apduOctetIndex(telegram, APCI_GROUP_VALUE_DATA_OFFSET)]);
}

/**
 * @brief Get the object index of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The object index
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyObjectIndex(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_OBJECT_INDEX_BYTE)]);
}

/**
 * @brief Get the object index of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The object index
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyObjectIndex(const uint8_t* telegram)
{
    return (apciPropertyObjectIndex(telegram, tpciIndex(telegram)));
}

/**
 * @brief Get the property ID of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The property ID
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyId(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_ID_BYTE)]);
}

/**
 * @brief Get the property ID of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The property ID
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyId(const uint8_t* telegram)
{
    return (apciPropertyId(telegram, tpciIndex(telegram)));
}

/**
 * @brief Get the number of elements of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The 4 bit number of elements
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyCount(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return ((telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_COUNT_BYTE)] & APCI_PROPERTY_COUNT_Msk) >>
            APCI_PROPERTY_COUNT_Pos);
}

/**
 * @brief Get the number of elements of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The 4 bit number of elements
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyCount(const uint8_t* telegram)
{
    return (apciPropertyCount(telegram, tpciIndex(telegram)));
}

/**
 * @brief Get the start index of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The 12 bit start index
 */
[[nodiscard]] ALWAYS_INLINE uint16_t apciPropertyStartIndex(const uint8_t* telegram, const uint8_t tpciOctet)
{
    const uint8_t highBits =
            (telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_COUNT_BYTE)] & APCI_PROPERTY_START_INDEX_HIGH_Msk) >>
            APCI_PROPERTY_START_INDEX_HIGH_Pos;
    return (makeWord(highBits, telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_START_INDEX_LOW_BYTE)]));
}

/**
 * @brief Get the start index of an A_PropertyValue_Read-PDU, A_PropertyValue_Response-PDU or
 *        A_PropertyValue_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The 12 bit start index
 */
[[nodiscard]] ALWAYS_INLINE uint16_t apciPropertyStartIndex(const uint8_t* telegram)
{
    return (apciPropertyStartIndex(telegram, tpciIndex(telegram)));
}

/**
 * @brief Set the object index of an A_PropertyValue_Response-PDU
 * @param telegram       Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet      Index of the TPCI octet of the telegram, see tpciIndex()
 * @param newObjectIndex The object index
 */
ALWAYS_INLINE void setApciPropertyObjectIndex(uint8_t* telegram, const uint8_t tpciOctet, const uint8_t newObjectIndex)
{
    telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_OBJECT_INDEX_BYTE)] = newObjectIndex;
}

/**
 * @brief Set the object index of an A_PropertyValue_Response-PDU
 * @param telegram       Pointer to the telegram buffer, the frame type must be set
 * @param newObjectIndex The object index
 */
ALWAYS_INLINE void setApciPropertyObjectIndex(uint8_t* telegram, const uint8_t newObjectIndex)
{
    setApciPropertyObjectIndex(telegram, tpciIndex(telegram), newObjectIndex);
}

/**
 * @brief Set the property ID of an A_PropertyValue_Response-PDU
 * @param telegram      Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet     Index of the TPCI octet of the telegram, see tpciIndex()
 * @param newPropertyId The property ID
 */
ALWAYS_INLINE void setApciPropertyId(uint8_t* telegram, const uint8_t tpciOctet, const uint8_t newPropertyId)
{
    telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_ID_BYTE)] = newPropertyId;
}

/**
 * @brief Set the property ID of an A_PropertyValue_Response-PDU
 * @param telegram      Pointer to the telegram buffer, the frame type must be set
 * @param newPropertyId The property ID
 */
ALWAYS_INLINE void setApciPropertyId(uint8_t* telegram, const uint8_t newPropertyId)
{
    setApciPropertyId(telegram, tpciIndex(telegram), newPropertyId);
}

/**
 * @brief Set the number of elements of an A_PropertyValue_Response-PDU, the start index bits in the same octet are
 *        kept
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @param newCount  The number of elements, only the lower 4 bits are used
 */
ALWAYS_INLINE void setApciPropertyCount(uint8_t* telegram, const uint8_t tpciOctet, const uint8_t newCount)
{
    const uint32_t countOctet = apduOctetIndex(tpciOctet, APCI_PROPERTY_COUNT_BYTE);
    telegram[countOctet] &= static_cast<uint8_t>(~APCI_PROPERTY_COUNT_Msk);
    telegram[countOctet] |= static_cast<uint8_t>((newCount << APCI_PROPERTY_COUNT_Pos) & APCI_PROPERTY_COUNT_Msk);
}

/**
 * @brief Set the number of elements of an A_PropertyValue_Response-PDU, the start index bits in the same octet are
 *        kept
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @param newCount The number of elements, only the lower 4 bits are used
 */
ALWAYS_INLINE void setApciPropertyCount(uint8_t* telegram, const uint8_t newCount)
{
    setApciPropertyCount(telegram, tpciIndex(telegram), newCount);
}

/**
 * @brief Set the start index of an A_PropertyValue_Response-PDU, the number of elements in the same octet is kept
 * @param telegram      Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet     Index of the TPCI octet of the telegram, see tpciIndex()
 * @param newStartIndex The start index, only the lower 12 bits are used
 */
ALWAYS_INLINE void setApciPropertyStartIndex(uint8_t* telegram, const uint8_t tpciOctet, const uint16_t newStartIndex)
{
    const uint32_t countOctet = apduOctetIndex(tpciOctet, APCI_PROPERTY_COUNT_BYTE);
    telegram[countOctet] &= static_cast<uint8_t>(~APCI_PROPERTY_START_INDEX_HIGH_Msk);
    telegram[countOctet] |= static_cast<uint8_t>((highByte(newStartIndex) << APCI_PROPERTY_START_INDEX_HIGH_Pos) &
                                                 APCI_PROPERTY_START_INDEX_HIGH_Msk);
    telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_START_INDEX_LOW_BYTE)] = lowByte(newStartIndex);
}

/**
 * @brief Set the start index of an A_PropertyValue_Response-PDU, the number of elements in the same octet is kept
 * @param telegram      Pointer to the telegram buffer, the frame type must be set
 * @param newStartIndex The start index, only the lower 12 bits are used
 */
ALWAYS_INLINE void setApciPropertyStartIndex(uint8_t* telegram, const uint16_t newStartIndex)
{
    setApciPropertyStartIndex(telegram, tpciIndex(telegram), newStartIndex);
}

/**
 * @brief Get the data of an A_PropertyValue_Response-PDU or A_PropertyValue_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return Pointer to the first data byte
 */
[[nodiscard]] ALWAYS_INLINE uint8_t* apciPropertyData(uint8_t* telegram)
{
    return (&telegram[apduOctetIndex(telegram, APCI_PROPERTY_DATA_OFFSET)]);
}

/**
 * @brief Get the data of an A_PropertyValue_Response-PDU or A_PropertyValue_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return Pointer to the first data byte
 */
[[nodiscard]] ALWAYS_INLINE const uint8_t* apciPropertyData(const uint8_t* telegram)
{
    return (&telegram[apduOctetIndex(telegram, APCI_PROPERTY_DATA_OFFSET)]);
}

/**
 * @brief Get the number of an A_Memory_Read-PDU, A_Memory_Response-PDU or A_Memory_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The 6 bit number of data bytes
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciMemoryNumber(const uint8_t* telegram)
{
    return ((telegram[apduOctetIndex(telegram, APCI_LOW_BYTE)] & APCI_ADDITIONAL_DATA_Msk) >> APCI_ADDITIONAL_DATA_Pos);
}

/**
 * @brief Set the number of an A_Memory_Read-PDU, A_Memory_Response-PDU or A_Memory_Write-PDU,
 *        the APCI bits in the same octet are kept
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param newNumber The number of data bytes, only the lower 6 bits are used
 */
ALWAYS_INLINE void setApciMemoryNumber(uint8_t* telegram, const uint8_t newNumber)
{
    const uint32_t numberOctet = apduOctetIndex(telegram, APCI_LOW_BYTE);
    telegram[numberOctet] &= static_cast<uint8_t>(~APCI_ADDITIONAL_DATA_Msk);
    telegram[numberOctet] |= static_cast<uint8_t>((newNumber << APCI_ADDITIONAL_DATA_Pos) & APCI_ADDITIONAL_DATA_Msk);
}

/**
 * @brief Get the address of an A_Memory_Read-PDU, A_Memory_Response-PDU or A_Memory_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return The memory address
 */
[[nodiscard]] ALWAYS_INLINE uint16_t apciMemoryAddress(const uint8_t* telegram)
{
    return (makeWord(telegram[apduOctetIndex(telegram, APCI_MEMORY_ADDRESS_HIGH_BYTE)],
                     telegram[apduOctetIndex(telegram, APCI_MEMORY_ADDRESS_LOW_BYTE)]));
}

/**
 * @brief Set the address of an A_Memory_Read-PDU, A_Memory_Response-PDU or A_Memory_Write-PDU
 * @param telegram   Pointer to the telegram buffer, the frame type must be set
 * @param newAddress The memory address
 */
ALWAYS_INLINE void setApciMemoryAddress(uint8_t* telegram, const uint16_t newAddress)
{
    telegram[apduOctetIndex(telegram, APCI_MEMORY_ADDRESS_HIGH_BYTE)] = highByte(newAddress);
    telegram[apduOctetIndex(telegram, APCI_MEMORY_ADDRESS_LOW_BYTE)] = lowByte(newAddress);
}

/**
 * @brief Get the data of an A_Memory_Response-PDU or A_Memory_Write-PDU
 * @param telegram Pointer to the telegram buffer, the frame type must be set
 * @return Pointer to the first data byte
 */
[[nodiscard]] ALWAYS_INLINE uint8_t* apciMemoryData(uint8_t* telegram)
{
    return (&telegram[apduOctetIndex(telegram, APCI_MEMORY_DATA_OFFSET)]);
}


/**
 * @brief Get the property index of an A_PropertyDescription_Read-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The property index
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciPropertyDescriptionIndex(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[apduOctetIndex(tpciOctet, APCI_PROPERTY_DESCRIPTION_INDEX_BYTE)]);
}

/**
 * @brief Get the read count of an A_ADC_Read-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The number of consecutive reads of the AD converter
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciAdcReadCount(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[apduOctetIndex(tpciOctet, APCI_ADC_READ_COUNT_BYTE)]);
}

/**
 * @brief Get the erase code of an A_Restart-PDU with restart type 1
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The erase code
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciRestartEraseCode(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[apduOctetIndex(tpciOctet, APCI_RESTART_ERASE_CODE_BYTE)]);
}

/**
 * @brief Get the channel number of an A_Restart-PDU with restart type 1
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The channel number
 */
[[nodiscard]] ALWAYS_INLINE uint8_t apciRestartChannelNumber(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (telegram[apduOctetIndex(tpciOctet, APCI_RESTART_CHANNEL_NUMBER_BYTE)]);
}

/**
 * @brief Get the serial number of an A_IndividualAddressSerialNumber_Read-PDU or
 *        A_IndividualAddressSerialNumber_Write-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return Pointer to the first of the @ref APCI_SERIAL_NUMBER_LENGTH octets
 */
[[nodiscard]] ALWAYS_INLINE const uint8_t* apciSerialNumber(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (&telegram[apduOctetIndex(tpciOctet, APCI_SERIAL_NUMBER_OFFSET)]);
}

/**
 * @brief Get the new address of an A_IndividualAddressSerialNumber_Write-PDU
 * @param telegram  Pointer to the telegram buffer, the frame type must be set
 * @param tpciOctet Index of the TPCI octet of the telegram, see tpciIndex()
 * @return The new individual address
 */
[[nodiscard]] ALWAYS_INLINE uint16_t apciSerialNumberNewAddress(const uint8_t* telegram, const uint8_t tpciOctet)
{
    return (makeWord(telegram[apduOctetIndex(tpciOctet, APCI_SERIAL_NUMBER_NEW_ADDRESS_HIGH_BYTE)],
                     telegram[apduOctetIndex(tpciOctet, APCI_SERIAL_NUMBER_NEW_ADDRESS_LOW_BYTE)]));
}

#endif /* SBLIB_KNX_APCI_H_ */
