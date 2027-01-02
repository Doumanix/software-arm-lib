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
#include <sblib/eib/knx_npdu.h>
#include <sblib/eib/serial_number.h>

// Octets of the APCI in a standard frame only, telegramTpciIndex() works for both frame formats.
// Send buffers are always standard frames.
#define APCI_HIGH_BYTE       (6)
#define APCI_LOW_BYTE        (7)

// Additional data (e.g. 6 bit or less group value, ADC channel number, memory number) in the lower 6 bits of the
// second APCI octet, the bits 7 and 6 of that octet belong to the APCI
// (KNX 03_03_07 v02.01.01: A_GroupValue_Response 3.1.2 Figure 6 p. 14, A_GroupValue_Write 3.1.3 Figure 8 p. 17,
// A_ADC_Response 3.5.2 Figure 73 p. 107, A_Memory_Response 3.5.3 Figure 75 p. 109).
constexpr uint8_t APCI_ADDITIONAL_DATA_Pos = 0;
constexpr uint8_t APCI_ADDITIONAL_DATA_Msk = 0x3f << APCI_ADDITIONAL_DATA_Pos;

// First octet behind the 10 bit APCI, counted from the TPCI octet (telegramTpciIndex()): the APCI takes the octets 0
// and 1, the data start at the octet 2 (KNX 03_03_07 v02.01.01: A_Key_Write 3.5.8 and A_Key_Response 3.5.8, the level).
constexpr uint8_t APCI_FIRST_DATA_OFFSET = 2;

// APDU length (octets behind the TPCI octet, see telegramSetApduLength()) of A_Key_Response: the level is the only
// octet behind the APCI (KNX 03_03_07 v02.01.01: A_Key_Response 3.5.8).
constexpr uint8_t APCI_KEY_RESPONSE_APDU_LENGTH = APCI_FIRST_DATA_OFFSET;

/**
 * Get the index of the first octet behind the APCI of a received standard or extended frame or of a send buffer, see
 * telegramTpciIndex().
 */
[[nodiscard]] constexpr uint8_t apciDataIndex(const uint8_t* telegram)
{
    return static_cast<uint8_t>(telegramTpciIndex(telegram) + APCI_FIRST_DATA_OFFSET);
}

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

    // Table 1 gives no communication mode for the extended property services
    APCI_PROPERTY_EXT_VALUE_READ_PDU = 0x1CC,          //!< A_PropertyExtValue_Read-PDU
    APCI_PROPERTY_EXT_VALUE_RESPONSE_PDU = 0x1CD,      //!< A_PropertyExtValue_Response-PDU
    APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU = 0x1CE,     //!< A_PropertyExtValue_WriteCon-PDU
    APCI_PROPERTY_EXT_VALUE_WRITE_CON_RES_PDU = 0x1CF, //!< A_PropertyExtValue_WriteConRes-PDU
    APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU = 0x1D0,  //!< A_PropertyExtValue_WriteUnCon-PDU
    APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU = 0x1D1,   //!< A_PropertyExtValue_InfoReport-PDU
    APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU = 0x1D2,     //!< A_PropertyExtDescription_Read-PDU
    APCI_PROPERTY_EXT_DESCRIPTION_RESPONSE_PDU = 0x1D3, //!< A_PropertyExtDescription_Response-PDU
    APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU = 0x1D4,        //!< A_FunctionPropertyExtCommand-PDU
    APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU = 0x1D5,     //!< A_FunctionPropertyExtState_Read-PDU
    APCI_FUNCTION_PROPERTY_EXT_STATE_RESPONSE_PDU = 0x1D6, //!< A_FunctionPropertyExtState_Response-PDU

    APCI_MEMORY_EXT_WRITE_PDU = 0x1FB,          //!< A_MemoryExtended_Write-PDU
    APCI_MEMORY_EXT_WRITE_RESPONSE_PDU = 0x1FC, //!< A_MemoryExtended_WriteResponse-PDU
    APCI_MEMORY_EXT_READ_PDU = 0x1FD,           //!< A_MemoryExtended_Read-PDU
    APCI_MEMORY_EXT_READ_RESPONSE_PDU = 0x1FE,  //!< A_MemoryExtended_ReadResponse-PDU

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


    // the coupler specific services (KNX 03_03_07 v02.01.01 3.6), the APCI has 10 bits without additional data
    APCI_FILTER_TABLE_OPEN_PDU = 0x3C0,     //!< A_FilterTable_Open-PDU, connection-oriented
    APCI_FILTER_TABLE_READ_PDU = 0x3C1,     //!< A_FilterTable_Read-PDU, connection-oriented
    APCI_FILTER_TABLE_RESPONSE_PDU = 0x3C2, //!< A_FilterTable_Response-PDU, connection-oriented
    APCI_FILTER_TABLE_WRITE_PDU = 0x3C3,    //!< A_FilterTable_Write-PDU, connection-oriented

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

/**
 * Get the APCI of a received standard or extended frame, see telegramTpciIndex().
 */
ApciCommand apciCommand(const uint8_t* telegram);

/**
 * Write the APCI to the octets 6 and 7 of a standard frame send buffer.
 */
void setApciCommand(unsigned char* telegram, ApciCommand newApciCommand, uint8_t additionalData);

// Octets of the APCI in an APDU that starts with the TPCI octet (the octet telegramTpciIndex() of a frame): the APCI
// takes the octets 0 and 1, the data start at APCI_FIRST_DATA_OFFSET.
constexpr uint8_t APDU_APCI_HIGH_INDEX = 0;
constexpr uint8_t APDU_APCI_LOW_INDEX = 1;
constexpr uint8_t APCI_HIGH_OCTET_Pos = 8; //!< the upper octet of an ApciCommand goes into the octet 0

/**
 * Get the additional data (e.g. the number of A_Memory_Read or the descriptor type of A_DeviceDescriptor_Read) of an
 * APDU that starts with the TPCI octet, see APCI_ADDITIONAL_DATA_Msk.
 */
[[nodiscard]] constexpr uint8_t apduAdditionalData(const uint8_t* apdu)
{
    return apdu[APDU_APCI_LOW_INDEX] & APCI_ADDITIONAL_DATA_Msk;
}

/**
 * Write the APCI and the additional data into an APDU that starts with the TPCI octet, like setApciCommand() does for
 * a send buffer.
 */
constexpr void apduSetApciCommand(uint8_t* apdu, const ApciCommand newApciCommand, const uint8_t additionalData)
{
    apdu[APDU_APCI_HIGH_INDEX] = static_cast<uint8_t>(newApciCommand >> APCI_HIGH_OCTET_Pos);
    apdu[APDU_APCI_LOW_INDEX] =
            static_cast<uint8_t>(static_cast<uint8_t>(newApciCommand) | (additionalData & APCI_ADDITIONAL_DATA_Msk));
}

/**
 * Octets of the property services, counted from the TPCI octet (telegramTpciIndex()): the APCI takes the octets 0 and
 * 1, the object index octet 2. KNX 03_03_07 v02.01.01: A_PropertyValue_Read 3.4.4.1 Figure 46,
 * A_PropertyValue_Response 3.4.4.1 Figure 47, A_PropertyValue_Write 3.4.4.2 Figure 48 (the value starts at octet 12),
 * A_PropertyDescription_Read 3.4.3.1 Figure 29, A_PropertyDescription_Response 3.4.3.1 Figure 43.
 */
constexpr uint8_t PROPERTY_OBJECT_INDEX_OFFSET = 2;        //!< object_index of all property services
constexpr uint8_t PROPERTY_ID_OFFSET = 3;                  //!< property_id of all property services
constexpr uint8_t PROPERTY_INDEX_OFFSET = 4;               //!< property_index of A_PropertyDescription_Read
constexpr uint8_t PROPERTY_NR_OF_ELEM_OFFSET = 4;          //!< nr_of_elem, upper 4 bits of start_index (values)
constexpr uint8_t PROPERTY_START_INDEX_LOW_OFFSET = 5;     //!< lower 8 bits of start_index (values)
constexpr uint8_t PROPERTY_TYPE_OFFSET = 5;                //!< write_enable and type of A_PropertyDescription_Response
constexpr uint8_t PROPERTY_VALUE_OFFSET = 6;               //!< first octet of the value (value services)
constexpr uint8_t PROPERTY_VALUE_LOW_OFFSET = 7;           //!< second octet of the value, low octet of a 16 bit value
constexpr uint8_t PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET = 6; //!< upper octet of max_nr_of_elem (description)
constexpr uint8_t PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET = 7;  //!< lower octet of max_nr_of_elem (description)
constexpr uint8_t PROPERTY_ACCESS_OFFSET = 8;              //!< read_level and write_level (description)

// nr_of_elem in bit 7..4 and the upper 4 bits of the 12 bit start_index in bit 3..0 of the octet
// PROPERTY_NR_OF_ELEM_OFFSET; max_nr_of_elem has 12 bits, its upper octet holds the upper 4 bits
// (KNX 03_03_07 v02.01.01: 3.4.4.1 Figure 46, 3.4.3.1 Figure 43)
constexpr uint8_t PROPERTY_NR_OF_ELEM_Pos = 4;
constexpr uint8_t PROPERTY_START_INDEX_HIGH_Msk = 0x0F;
constexpr uint8_t PROPERTY_MAX_NR_OF_ELEM_HIGH_Msk = 0x0F;
constexpr uint8_t PROPERTY_START_INDEX_HIGH_Pos = 8; //!< PROPERTY_START_INDEX_HIGH_Msk holds bit 11..8 of start_index

/**
 * Get the 12 bit start_index of A_PropertyValue_Read, A_PropertyValue_Write or A_PropertyValue_Response from an APDU
 * that starts with the TPCI octet (KNX 03_03_07 v02.01.01 3.4.4.1 Figure 46, 3.4.4.2 Figure 48).
 */
[[nodiscard]] constexpr uint16_t apduPropertyStartIndex(const uint8_t* apdu)
{
    return static_cast<uint16_t>(
            ((apdu[PROPERTY_NR_OF_ELEM_OFFSET] & PROPERTY_START_INDEX_HIGH_Msk) << PROPERTY_START_INDEX_HIGH_Pos) |
            apdu[PROPERTY_START_INDEX_LOW_OFFSET]);
}

/**
 * Octets of the extended property services, counted from the TPCI octet (telegramTpciIndex()): the APCI takes the
 * octets 0 and 1, the interface object type the octets 2 and 3. The object instance and the property id have 12 bit
 * each and share the octets 4 to 6, nr_of_elem and the 16 bit start_index follow. KNX 03_03_07 v02.01.01:
 * A_PropertyExtValue_Read 3.4.5.1 Figure 49, A_PropertyExtValue_Response Figure 50.
 */
constexpr uint8_t PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET = 2;         //!< interface_object_type, high octet
constexpr uint8_t PROPERTY_EXT_OBJECT_TYPE_LOW_OFFSET = 3;          //!< interface_object_type, low octet
constexpr uint8_t PROPERTY_EXT_INSTANCE_HIGH_OFFSET = 4;            //!< object_instance bit 11..4
constexpr uint8_t PROPERTY_EXT_INSTANCE_LOW_ID_HIGH_OFFSET = 5;     //!< object_instance bit 3..0, property_id bit 11..8
constexpr uint8_t PROPERTY_EXT_ID_LOW_OFFSET = 6;                   //!< property_id bit 7..0
constexpr uint8_t PROPERTY_EXT_NR_OF_ELEM_OFFSET = 7;               //!< nr_of_elem, 8 bit
constexpr uint8_t PROPERTY_EXT_START_INDEX_HIGH_OFFSET = 8;         //!< start_index, high octet
constexpr uint8_t PROPERTY_EXT_START_INDEX_LOW_OFFSET = 9;          //!< start_index, low octet
constexpr uint8_t PROPERTY_EXT_DATA_OFFSET = 10;                    //!< first octet of the data, of the Return Code
constexpr uint8_t PROPERTY_EXT_ADDRESS_LENGTH =
        PROPERTY_EXT_NR_OF_ELEM_OFFSET - PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET; //!< type, instance and id

// the object instance in bit 7..4 of the octet PROPERTY_EXT_INSTANCE_LOW_ID_HIGH_OFFSET, the property id in bit 3..0
constexpr uint8_t PROPERTY_EXT_INSTANCE_LOW_Pos = 4;
constexpr uint8_t PROPERTY_EXT_ID_HIGH_Msk = 0x0F;
constexpr uint8_t PROPERTY_EXT_ID_HIGH_Pos = 8;          //!< the high octet of the property id is bit 11..8
constexpr uint8_t PROPERTY_EXT_OBJECT_TYPE_HIGH_Pos = 8; //!< the high octet of the object type is bit 15..8

/// @return the interface object type of an extended property request, an APDU that starts with the TPCI octet
[[nodiscard]] constexpr uint16_t apduExtObjectType(const uint8_t* apdu)
{
    return static_cast<uint16_t>((apdu[PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET] << PROPERTY_EXT_OBJECT_TYPE_HIGH_Pos) |
                                 apdu[PROPERTY_EXT_OBJECT_TYPE_LOW_OFFSET]);
}

/// @return the 12 bit object instance of an extended property request
[[nodiscard]] constexpr uint16_t apduExtInstance(const uint8_t* apdu)
{
    return static_cast<uint16_t>((apdu[PROPERTY_EXT_INSTANCE_HIGH_OFFSET] << PROPERTY_EXT_INSTANCE_LOW_Pos) |
                                 (apdu[PROPERTY_EXT_INSTANCE_LOW_ID_HIGH_OFFSET] >> PROPERTY_EXT_INSTANCE_LOW_Pos));
}

/// @return the 12 bit property id of an extended property request
[[nodiscard]] constexpr uint16_t apduExtPropertyId(const uint8_t* apdu)
{
    return static_cast<uint16_t>(((apdu[PROPERTY_EXT_INSTANCE_LOW_ID_HIGH_OFFSET] & PROPERTY_EXT_ID_HIGH_Msk)
                                  << PROPERTY_EXT_ID_HIGH_Pos) |
                                 apdu[PROPERTY_EXT_ID_LOW_OFFSET]);
}

/**
 * Octets of A_PropertyExtDescription_Read and A_PropertyExtDescription_Response (type 0), counted from the TPCI octet;
 * the object type, the instance and the property id are at the octets above. KNX 03_03_07 v02.01.01 3.4.3.2:
 * Figure 44 (the request), Figure 45 (the response). The octets 9 to 12 hold the DPT main and sub
 * number, 16 bit each.
 */
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_TYPE_INDEX_OFFSET = 7;     //!< description type in bit 7..4, index bit 11..8
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_INDEX_LOW_OFFSET = 8;      //!< property_index bit 7..0
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_TYPE_OFFSET = 13;          //!< write enable flag in bit 7, PDT in bit 5..0
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_MAX_ELEM_HIGH_OFFSET = 14; //!< max_nr_of_elem, high octet
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_MAX_ELEM_LOW_OFFSET = 15;  //!< max_nr_of_elem, low octet
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_ACCESS_OFFSET = 16;        //!< read level in bit 7..4, write level 3..0
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_INDEX_HIGH_Msk = 0x0F;
constexpr uint8_t PROPERTY_EXT_DESCRIPTION_INDEX_HIGH_Pos = 8; //!< the high octet of the property index is bit 11..8

/// @return the 12 bit property index of an A_PropertyExtDescription_Read
[[nodiscard]] constexpr uint16_t apduExtDescriptionIndex(const uint8_t* apdu)
{
    return static_cast<uint16_t>(
            ((apdu[PROPERTY_EXT_DESCRIPTION_TYPE_INDEX_OFFSET] & PROPERTY_EXT_DESCRIPTION_INDEX_HIGH_Msk)
             << PROPERTY_EXT_DESCRIPTION_INDEX_HIGH_Pos) |
            apdu[PROPERTY_EXT_DESCRIPTION_INDEX_LOW_OFFSET]);
}

/**
 * Octets of the extended memory services, counted from the TPCI octet: a request holds the number of data octets, the
 * response the Return Code in the same place; both have the 24 bit address behind it, the high octet first, and the
 * data behind the address. KNX 03_03_07 v02.01.01 3.4.9: A_MemoryExtended_Read Figure 66,
 * A_MemoryExtended_Read_Response Figures 67 and 68, A_MemoryExtended_Write Figure 69, A_MemoryExtended_Write_Response
 * Figures 70 and 71.
 */
constexpr uint8_t MEMORY_EXT_COUNT_OFFSET = APCI_FIRST_DATA_OFFSET;       //!< number of data octets, 8 bit
constexpr uint8_t MEMORY_EXT_RETURN_CODE_OFFSET = APCI_FIRST_DATA_OFFSET; //!< Return Code of a response
constexpr uint8_t MEMORY_EXT_ADDRESS_OFFSET = APCI_FIRST_DATA_OFFSET + 1; //!< address, bit 23..16
constexpr uint8_t MEMORY_EXT_ADDRESS_MIDDLE_OFFSET = MEMORY_EXT_ADDRESS_OFFSET + 1; //!< address, bit 15..8
constexpr uint8_t MEMORY_EXT_ADDRESS_LOW_OFFSET = MEMORY_EXT_ADDRESS_OFFSET + 2;    //!< address, bit 7..0
constexpr uint8_t MEMORY_EXT_ADDRESS_LENGTH = 3;
constexpr uint8_t MEMORY_EXT_DATA_OFFSET = MEMORY_EXT_ADDRESS_OFFSET + MEMORY_EXT_ADDRESS_LENGTH; //!< first data octet
constexpr uint32_t MEMORY_EXT_ADDRESS_MAX = 0xFFFFFF; //!< the largest 24 bit address
constexpr uint8_t MEMORY_EXT_ADDRESS_HIGH_Pos = 16;
constexpr uint8_t MEMORY_EXT_ADDRESS_MIDDLE_Pos = 8;

/// @return the 24 bit address of an extended memory request or response
[[nodiscard]] constexpr uint32_t apduMemoryExtAddress(const uint8_t* apdu)
{
    return (static_cast<uint32_t>(apdu[MEMORY_EXT_ADDRESS_OFFSET]) << MEMORY_EXT_ADDRESS_HIGH_Pos) |
           (static_cast<uint32_t>(apdu[MEMORY_EXT_ADDRESS_MIDDLE_OFFSET]) << MEMORY_EXT_ADDRESS_MIDDLE_Pos) |
           apdu[MEMORY_EXT_ADDRESS_LOW_OFFSET];
}

/**
 * Octets of A_FunctionPropertyExtCommand, A_FunctionPropertyExtState_Read and A_FunctionPropertyExtState_Response,
 * counted from the TPCI octet; the object type, the instance and the property id are at the octets of the other
 * extended property services above. KNX 03_03_07 v02.01.01 3.4.8.1 and 3.4.8.2: the request up to the input data
 * (Figure 63), the response with the return_code and the output data (Figure 64).
 */
constexpr uint8_t FUNCTION_PROPERTY_EXT_INPUT_OFFSET = 7;       //!< first octet of the input data of a request
constexpr uint8_t FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET = 7; //!< return_code of the response
constexpr uint8_t FUNCTION_PROPERTY_EXT_OUTPUT_OFFSET = 8;      //!< first octet of the output data of the response

/**
 * Octets of A_FunctionPropertyCommand, A_FunctionPropertyState_Read and A_FunctionPropertyState_Response, counted from
 * the TPCI octet; the object index and the property id are at the octets of the property services above. KNX 03_03_07
 * v02.01.01 3.4.7.1 and 3.4.7.2: the request up to the input data (Figures 59 and 60), the response with the
 * return_code and the output data (Figure 61).
 */
constexpr uint8_t FUNCTION_PROPERTY_INPUT_OFFSET = 4;       //!< first octet of the input data of a request
constexpr uint8_t FUNCTION_PROPERTY_RETURN_CODE_OFFSET = 4; //!< return_code of the response
constexpr uint8_t FUNCTION_PROPERTY_OUTPUT_OFFSET = 5;      //!< first octet of the output data of the response

// A_UserMemory_Read, A_UserMemory_Write and A_UserMemory_Response, counted from the TPCI octet: the address extension
// in bit 7..4 and the number in bit 3..0 of the octet behind the APCI, the 16 bit address, the data
// (KNX 03_03_07 v02.01.01: 3.5.6.2, 3.5.6.3, Figures 79 to 81)
constexpr uint8_t USER_MEMORY_EXTENSION_NUMBER_INDEX = APCI_FIRST_DATA_OFFSET;
constexpr uint8_t USER_MEMORY_ADDRESS_HIGH_INDEX = USER_MEMORY_EXTENSION_NUMBER_INDEX + 1;
constexpr uint8_t USER_MEMORY_ADDRESS_LOW_INDEX = USER_MEMORY_EXTENSION_NUMBER_INDEX + 2;
constexpr uint8_t USER_MEMORY_DATA_INDEX = USER_MEMORY_EXTENSION_NUMBER_INDEX + 3;
constexpr uint8_t USER_MEMORY_ADDRESS_EXTENSION_Pos = 4;
constexpr uint8_t USER_MEMORY_NUMBER_Msk = 0x0F;
constexpr uint32_t USER_MEMORY_EXTENSION_ADDRESS_Pos = 16; //!< the extension is bit 19..16 of the 20 bit address

// A_FilterTable_Read, A_FilterTable_Write and A_FilterTable_Response, counted from the TPCI octet: the number in the
// octet behind the APCI, the 16 bit filter_table_address, the data (KNX 03_03_07 v02.01.01: 3.6.2 Figures 92 and 93,
// 3.6.3 Figure 94)
constexpr uint8_t FILTER_TABLE_NUMBER_INDEX = APCI_FIRST_DATA_OFFSET;
constexpr uint8_t FILTER_TABLE_ADDRESS_HIGH_INDEX = FILTER_TABLE_NUMBER_INDEX + 1;
constexpr uint8_t FILTER_TABLE_ADDRESS_LOW_INDEX = FILTER_TABLE_NUMBER_INDEX + 2;
constexpr uint8_t FILTER_TABLE_DATA_INDEX = FILTER_TABLE_NUMBER_INDEX + 3;

// A_NetworkParameter_Read and A_NetworkParameter_Response, counted from the TPCI octet: the parameter_type behind the
// APCI, that is the 16 bit object_type and the PID, then the test_info and in the response the test_result behind it
// (KNX 03_03_07 v02.01.01: 3.2.6 Figures 15 and 16)
constexpr uint8_t NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX = APCI_FIRST_DATA_OFFSET;
constexpr uint8_t NETWORK_PARAMETER_OBJECT_TYPE_LOW_INDEX = NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX + 1;
constexpr uint8_t NETWORK_PARAMETER_PID_INDEX = NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX + 2;
constexpr uint8_t NETWORK_PARAMETER_TEST_INFO_INDEX = NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX + 3;

// A_UserManufacturerInfo_Response, counted from the TPCI octet: the manufacturer identification in one octet and two
// manufacturer specific octets behind the APCI (KNX 03_03_07 v02.01.01: 3.5.6.5 Figure 85)
constexpr uint8_t MANUFACTURER_INFO_ID_INDEX = APCI_FIRST_DATA_OFFSET;
constexpr uint8_t MANUFACTURER_INFO_SPECIFIC_HIGH_INDEX = MANUFACTURER_INFO_ID_INDEX + 1;
constexpr uint8_t MANUFACTURER_INFO_SPECIFIC_LOW_INDEX = MANUFACTURER_INFO_ID_INDEX + 2;

// A_IndividualAddressSerialNumber_Read, _Response and _Write, counted from the TPCI octet: the serial number behind the
// APCI, then the new address (Write) or the domain address and 2 reserved octets (Response)
// (KNX 03_03_07 v02.01.01: 3.2.4 Figures 12 and 13, 3.2.5 Figure 14)
constexpr uint8_t SERIAL_NUMBER_INDEX = APCI_FIRST_DATA_OFFSET;
constexpr uint8_t SERIAL_NUMBER_NEW_ADDRESS_HIGH_INDEX = SERIAL_NUMBER_INDEX + KNX_SERIAL_NUMBER_LENGTH;
constexpr uint8_t SERIAL_NUMBER_NEW_ADDRESS_LOW_INDEX = SERIAL_NUMBER_NEW_ADDRESS_HIGH_INDEX + 1;
constexpr uint8_t SERIAL_NUMBER_DOMAIN_ADDRESS_HIGH_INDEX = SERIAL_NUMBER_INDEX + KNX_SERIAL_NUMBER_LENGTH;
constexpr uint8_t SERIAL_NUMBER_DOMAIN_ADDRESS_LOW_INDEX = SERIAL_NUMBER_DOMAIN_ADDRESS_HIGH_INDEX + 1;
constexpr uint8_t SERIAL_NUMBER_RESERVED_INDEX = SERIAL_NUMBER_DOMAIN_ADDRESS_LOW_INDEX + 1;
constexpr uint8_t SERIAL_NUMBER_RESERVED_SIZE = 2;

// A_IndividualAddress_Write, counted from the TPCI octet: the new address behind the APCI; A_IndividualAddress_Read
// and _Response have no octet behind the APCI (KNX 03_03_07 v02.01.01: 3.2.2 Figure 9, 3.2.3 Figures 10 and 11). The
// APDU lengths count the octets behind the TPCI octet, see telegramSetApduLength().
constexpr uint8_t INDIVIDUAL_ADDRESS_NEW_ADDRESS_HIGH_INDEX = APCI_FIRST_DATA_OFFSET;
constexpr uint8_t INDIVIDUAL_ADDRESS_NEW_ADDRESS_LOW_INDEX = INDIVIDUAL_ADDRESS_NEW_ADDRESS_HIGH_INDEX + 1;
constexpr uint8_t APCI_INDIVIDUAL_ADDRESS_WRITE_APDU_LENGTH = INDIVIDUAL_ADDRESS_NEW_ADDRESS_LOW_INDEX;
constexpr uint8_t APCI_INDIVIDUAL_ADDRESS_READ_APDU_LENGTH = APDU_APCI_LOW_INDEX;


#endif /* SBLIB_KNX_APCI_H_ */
