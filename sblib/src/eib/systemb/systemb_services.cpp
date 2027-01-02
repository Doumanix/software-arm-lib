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
 * @file   systemb_services.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/systemb/services.h"
#include "sblib/eib/knx_lpdu.h"
#include "sblib/eib/knx_tpdu.h"
#include "sblib/eib/userRam.h"
#include "sblib/internal/bootloader_commands.h"
#include "sblib/utils.h"
#include "systemb_services_apdu.h"
#include <algorithm>

using namespace systemBServicesApdu;

namespace
{
    // PDU sizes from the TPCI octet on, a shorter request is ignored (KNX 03_03_07 v02.01.01); the writes without
    // their data
    constexpr uint8_t MEMORY_READ_PDU_SIZE = 4;               // A_Memory_Read 3.5.3 Figure 74
    constexpr uint8_t MEMORY_WRITE_PDU_SIZE = 4;              // A_Memory_Write 3.5.4 Figure 76
    constexpr uint8_t MASTER_RESET_PDU_SIZE = 4;              // A_Restart Master Reset 3.4.2.2 Figure 40
    constexpr uint8_t PROPERTY_VALUE_READ_PDU_SIZE = 6;       // A_PropertyValue_Read 3.4.4.1 Figure 46
    constexpr uint8_t PROPERTY_VALUE_WRITE_PDU_SIZE = 6;      // A_PropertyValue_Write 3.4.4.2 Figure 48
    constexpr uint8_t PROPERTY_DESCRIPTION_READ_PDU_SIZE = 5; // A_PropertyDescription_Read 3.4.3.1 Figure 29
    constexpr uint8_t USER_MEMORY_PDU_SIZE = 5;               // A_UserMemory_Read and _Write 3.5.6 Figures 79, 81
    constexpr uint8_t AUTHORIZE_REQUEST_PDU_SIZE = 7;         // A_Authorize_Request 3.5.7 Figure 86

    // A_Memory_Read, A_Memory_Write and A_Memory_Response (3.5.3, 3.5.4): number in the APCI, address, data
    constexpr uint8_t MEMORY_ADDRESS_HIGH_INDEX = 2;
    constexpr uint8_t MEMORY_ADDRESS_LOW_INDEX = 3;
    constexpr uint8_t MEMORY_DATA_INDEX = 4;
    constexpr uint8_t MEMORY_NUMBER_MAX = APCI_ADDITIONAL_DATA_Msk; // the number has 6 bit
    /// A larger number does not fit into the response, A_Memory_Read is answered with the number 0
    constexpr uint8_t MEMORY_MAX_NUMBER =
            std::min<uint32_t>(SBLIB_MAX_APDU_LENGTH - (MEMORY_DATA_INDEX - TPCI_OCTET_COUNT), MEMORY_NUMBER_MAX);

    /// A_UserMemory (octets in apci.h): a larger number is illegal, more than Maximum APDU Length - 4 (3.5.6.2 Error
    /// handling), the number has 4 bit
    constexpr uint8_t USER_MEMORY_MAX_NUMBER = std::min<uint32_t>(
            SBLIB_MAX_APDU_LENGTH - (USER_MEMORY_DATA_INDEX - TPCI_OCTET_COUNT), USER_MEMORY_NUMBER_Msk);

    // A_DeviceDescriptor_Response of the type 0, the mask version (03_03_07 v02.01.01 3.4.2.1 Figure 38, 03_05_01
    // v01.10.01 4.1)
    constexpr uint8_t DEVICE_DESCRIPTOR_TYPE_0 = 0;
    constexpr uint8_t DEVICE_DESCRIPTOR_HIGH_INDEX = 2;
    constexpr uint8_t DEVICE_DESCRIPTOR_LOW_INDEX = 3;
    constexpr uint8_t DEVICE_DESCRIPTOR_RESPONSE_LENGTH = 3;

    // A_Restart Master Reset (03_03_07 v02.01.01 3.4.2.2 Figure 40) and A_Restart_Response (Figure 41)
    constexpr uint8_t MASTER_RESET_ERASE_CODE_INDEX = 2;
    constexpr uint8_t MASTER_RESET_CHANNEL_INDEX = 3;
    constexpr uint8_t RESTART_ERROR_CODE_INDEX = 2;
    constexpr uint8_t RESTART_PROCESS_TIME_HIGH_INDEX = 3;
    constexpr uint8_t RESTART_PROCESS_TIME_LOW_INDEX = 4;
    constexpr uint8_t RESTART_RESPONSE_LENGTH = 4;
    /// Process time of a positive confirmation in seconds; a negative one has 0000h (03_05_02 v02.01.02 3.7.1.2.2)
    constexpr uint8_t RESTART_PROCESS_TIME = 1;

    // A_Authorize_Response with the level 0. Interpretation: this implementation has no access protected areas, which
    // Vol 6 Profiles v02.01.01 4.2 note 10 allows; the spec does not require it
    constexpr uint8_t AUTHORIZE_LEVEL_INDEX = APCI_FIRST_DATA_OFFSET;
    constexpr uint8_t AUTHORIZE_LEVEL_GRANTED = 0;
    constexpr uint8_t AUTHORIZE_RESPONSE_LENGTH = 2;

    // A_Key_Write (3.5.8): level and key behind the APCI; A_Key_Response: the level
    constexpr uint8_t KEY_WRITE_LEVEL_INDEX = APCI_FIRST_DATA_OFFSET;
    constexpr uint8_t KEY_WRITE_KEY_INDEX = KEY_WRITE_LEVEL_INDEX + 1;
    constexpr uint8_t KEY_LENGTH = 4;
    constexpr uint8_t KEY_WRITE_LENGTH = KEY_WRITE_KEY_INDEX + KEY_LENGTH - TPCI_OCTET_COUNT;
    /// Level FFh of the A_Key_Response: the key is not written
    constexpr uint8_t KEY_RESPONSE_LEVEL_FAILED = 0xFF;

    // Property services, the octets are in apci.h (PROPERTY_*_OFFSET)
    constexpr uint8_t PROPERTY_VALUE_RESPONSE_LENGTH = PROPERTY_VALUE_OFFSET - TPCI_OCTET_COUNT;
    constexpr uint8_t PROPERTY_DESCRIPTION_RESPONSE_LENGTH = PROPERTY_ACCESS_OFFSET + 1 - TPCI_OCTET_COUNT;
    /// The largest value of an A_PropertyValue_Response
    constexpr uint8_t PROPERTY_VALUE_CAPACITY = SBLIB_MAX_APDU_LENGTH - PROPERTY_VALUE_RESPONSE_LENGTH;

    // A_UserManufacturerInfo_Response, the octets are in apci.h (MANUFACTURER_INFO_*_INDEX)
    constexpr uint8_t MANUFACTURER_INFO_RESPONSE_LENGTH = MANUFACTURER_INFO_SPECIFIC_LOW_INDEX + 1 - TPCI_OCTET_COUNT;
    /// PID_MANUFACTURER_ID has 2 octets, the high one first (PDT_GENERIC_02)
    constexpr uint8_t MANUFACTURER_ID_SIZE = 2;
    constexpr uint8_t MANUFACTURER_ID_HIGH_INDEX = 0;
    constexpr uint8_t MANUFACTURER_ID_LOW_INDEX = 1;

    /// Load state Unloaded (KNX 03_05_01 v01.10.01 4.23.2.3.1 Table 92)
    constexpr uint8_t LOAD_STATE_UNLOADED = 0;
} // namespace

SystemBServices::SystemBServices(SystemBStore& store, const PropertyObjectList& objects, SystemBHost& host,
                                 const uint16_t maskVersion) :
    store(store),
    objects(objects),
    host(host),
    maskVersion(maskVersion)
{}

void SystemBServices::begin()
{
    setMaxRetry();
}

SystemBServiceResult SystemBServices::processApci(const ApciCommand apciCmd, const uint8_t* apdu,
                                                  const uint8_t apduLength, uint8_t* response, uint8_t& responseLength)
{
    switch (apciCmd)
    {
        case APCI_MEMORY_READ_PDU:
        case APCI_MEMORY_WRITE_PDU:
            return memoryService(apciCmd, apdu, apduLength, response, responseLength);

        case APCI_DEVICEDESCRIPTOR_READ_PDU:
            // only the type 0, there is no response to another type (as the BCU)
            if (apduAdditionalData(apdu) != DEVICE_DESCRIPTOR_TYPE_0)
            {
                return SystemBServiceResult::NoResponse;
            }
            apduSetApciCommand(response, APCI_DEVICEDESCRIPTOR_RESPONSE_PDU, DEVICE_DESCRIPTOR_TYPE_0);
            response[DEVICE_DESCRIPTOR_HIGH_INDEX] = static_cast<uint8_t>(maskVersion >> BITS_PER_OCTET);
            response[DEVICE_DESCRIPTOR_LOW_INDEX] = static_cast<uint8_t>(maskVersion);
            responseLength = DEVICE_DESCRIPTOR_RESPONSE_LENGTH;
            return SystemBServiceResult::Response;

        case APCI_BASIC_RESTART_PDU:
            if (WRITE_GUARD && !writeAllowed())
            {
                return SystemBServiceResult::NoResponse; // the device doesn't restart
            }
            host.requestRestart(RestartType::Basic); // the basic restart has no response (03_03_07 v02.01.01 3.4.2.2)
            return SystemBServiceResult::NoResponse;

        case APCI_MASTER_RESET_PDU:
            return masterReset(apdu, apduLength, response, responseLength);

        case APCI_AUTHORIZE_REQUEST_PDU:
            return authorizeRequest(apdu, apduLength, response, responseLength);

        case APCI_KEY_WRITE_PDU:
            return keyWrite(apdu, apduLength, response, responseLength);

        case APCI_PROPERTY_VALUE_READ_PDU:
        case APCI_PROPERTY_VALUE_WRITE_PDU:
            return propertyValue(apciCmd, apdu, apduLength, response, responseLength);

        case APCI_PROPERTY_DESCRIPTION_READ_PDU:
            return propertyDescription(apdu, apduLength, response, responseLength);

        case APCI_USER_MEMORY_READ_PDU:
        case APCI_USER_MEMORY_WRITE_PDU:
            return userMemoryService(apciCmd, apdu, apduLength, response, responseLength);

        case APCI_USER_MANUFACTURER_INFO_READ_PDU:
            return userManufacturerInfo(apdu, response, responseLength);

#ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
        case APCI_FILTER_TABLE_OPEN_PDU:
        case APCI_FILTER_TABLE_READ_PDU:
        case APCI_FILTER_TABLE_WRITE_PDU:
            return filterTableService(apciCmd, apdu, apduLength, response, responseLength);
#endif

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
        case APCI_PROPERTY_EXT_VALUE_READ_PDU:
        case APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU:
        case APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU:
        case APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU:
        case APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU:
        case APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU:
        case APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU:
        case APCI_FUNCTIONPROPERTY_COMMAND_PDU:
        case APCI_FUNCTIONPROPERTY_STATE_READ_PDU:
            return extendedService(apciCmd, apdu, apduLength, response, responseLength);

        case APCI_MEMORY_EXT_READ_PDU:
        case APCI_MEMORY_EXT_WRITE_PDU:
            return extendedMemoryService(apciCmd, apdu, apduLength, response, responseLength);
#endif

        default:
            return SystemBServiceResult::NotHandled;
    }
}

RestartPDUErrorcode SystemBServices::masterResetErase(const uint8_t eraseCode, const uint8_t channelNumber)
{
    switch (eraseCode)
    {
        case T_MASTERRESET_CONFIRMED_RESTART:
            // the fixed Channel Number 00h (03_05_02 v02.01.02 Table 4), any other value is answered with the Error
            // Code 03h (Table 5)
            if (channelNumber != 0)
            {
                return T_RESTART_INVALID_CHANNEL_NUMBER;
            }
            if (WRITE_GUARD && !writeAllowed())
            {
                return T_RESTART_ACCESS_DENIED; // refused by the host, nothing changes
            }
            pendingEraseCode = 0; // the last allowed request counts
            return T_RESTART_NO_ERROR;

        case T_MASTERRESET_FACTORY_RESET:
        case T_MASTERRESET_FACTORY_WO_IA:
            if (channelNumber != 0)
            {
                return T_RESTART_INVALID_CHANNEL_NUMBER; // no application channels
            }
            if (WRITE_GUARD && !writeAllowed())
            {
                return T_RESTART_ACCESS_DENIED; // refused by the host, nothing changes
            }
            pendingEraseCode = eraseCode;
            return T_RESTART_NO_ERROR;

        default:
            break;
    }
    return T_RESTART_UNSUPPORTED_ERASE_CODE;
}

void SystemBServices::afterResponseSent()
{
    if (pendingEraseCode != 0)
    {
        resetToDefaultState();
#ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
        host.resetToDefault(pendingEraseCode); // what the host keeps, before the default individual address
#endif
    }
    if (pendingEraseCode == T_MASTERRESET_FACTORY_RESET)
    {
        host.setOwnAddress(PHY_ADDR_DEFAULT);
    }
    pendingEraseCode = 0;
}

SystemBServiceResult SystemBServices::memoryService(ApciCommand apciCmd, const uint8_t* apdu, const uint8_t apduLength,
                                                    uint8_t* response, uint8_t& responseLength)
{
    // a request without the address octets is ignored, before they are read
    const bool write = (apciCmd == APCI_MEMORY_WRITE_PDU);
    uint8_t pduSize = MEMORY_READ_PDU_SIZE;
    if (write)
    {
        pduSize = MEMORY_WRITE_PDU_SIZE;
    }
    if (tooShort(apduLength, pduSize))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint16_t address = bigEndian16(apdu + MEMORY_ADDRESS_HIGH_INDEX);
    if (write)
    {
        return memoryWrite(address, apdu, apduLength, response, responseLength);
    }
    return memoryResponse(address, apduAdditionalData(apdu), response, responseLength);
}

SystemBServiceResult SystemBServices::memoryWrite(const uint16_t address, const uint8_t* apdu, const uint8_t apduLength,
                                                  uint8_t* response, uint8_t& responseLength)
{
    // ignored if the number doesn't match the data
    const uint8_t count = apduAdditionalData(apdu);
    const auto dataLength = static_cast<uint8_t>(apduLength + TPCI_OCTET_COUNT - MEMORY_DATA_INDEX);
    if (dataLength != count)
    {
        return SystemBServiceResult::NoResponse;
    }

    // verify mode: a successful write is answered with the data read back, a failed one with the number 0
    const bool verify = (host.ramValue(SystemBRamValue::DeviceControl) & DEVCTRL_MEM_AUTO_RESPONSE) != 0;
    // a write that the host refuses is not written and fails like any other (3.5.4)
    const bool written = (!WRITE_GUARD || writeAllowed()) && host.writeMemory(address, apdu + MEMORY_DATA_INDEX, count);
    if (!verify)
    {
        return SystemBServiceResult::NoResponse;
    }
    uint8_t responseCount = 0;
    if (written)
    {
        responseCount = count;
    }
    return memoryResponse(address, responseCount, response, responseLength);
}

SystemBServiceResult SystemBServices::memoryResponse(const uint16_t address, uint8_t count, uint8_t* response,
                                                     uint8_t& responseLength)
{
    if (count > MEMORY_MAX_NUMBER)
    {
        count = 0;
    }
    if (!host.readMemory(address, response + MEMORY_DATA_INDEX, count))
    {
        count = 0; // the memory is not reachable
    }
    apduSetApciCommand(response, APCI_MEMORY_RESPONSE_PDU, count);
    response[MEMORY_ADDRESS_HIGH_INDEX] = static_cast<uint8_t>(address >> BITS_PER_OCTET);
    response[MEMORY_ADDRESS_LOW_INDEX] = static_cast<uint8_t>(address);
    responseLength = static_cast<uint8_t>(count + MEMORY_DATA_INDEX - TPCI_OCTET_COUNT);
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::masterReset(const uint8_t* apdu, const uint8_t apduLength, uint8_t* response,
                                                  uint8_t& responseLength)
{
    if (tooShort(apduLength, MASTER_RESET_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t eraseCode = apdu[MASTER_RESET_ERASE_CODE_INDEX];
    const uint8_t channelNumber = apdu[MASTER_RESET_CHANNEL_INDEX];
    // the Master Reset of the Selfbus bootloader first, it has no Erase Code of the spec
    RestartPDUErrorcode errorCode = T_RESTART_NO_ERROR;
    RestartType restartType = RestartType::MasterIntoBootloader;
    if (!checkApciForMagicWord(eraseCode, channelNumber))
    {
        errorCode = masterResetErase(eraseCode, channelNumber);
        restartType = RestartType::Master;
    }
    else if (WRITE_GUARD && !writeAllowed())
    {
        // The way into the bootloader asks the host here, a Master Reset in masterResetErase(). A refused one is
        // answered with the Error Code 01h Access denied (03_05_02 v02.01.02 3.7.1.2.3.1 Table 5) and changes nothing
        errorCode = T_RESTART_ACCESS_DENIED;
    }

    // a negative confirmation does not restart the device and has the process time 0000h (03_05_02 v02.01.02 3.7.1.2.2)
    uint8_t processTime = RESTART_PROCESS_TIME;
    if (errorCode != T_RESTART_NO_ERROR)
    {
        processTime = 0;
        restartType = RestartType::None;
    }

    apduSetApciCommand(response, APCI_MASTER_RESET_RESPONSE_PDU, 0);
    response[RESTART_ERROR_CODE_INDEX] = errorCode;
    response[RESTART_PROCESS_TIME_HIGH_INDEX] = 0;
    response[RESTART_PROCESS_TIME_LOW_INDEX] = processTime;
    responseLength = RESTART_RESPONSE_LENGTH;
    if (restartType != RestartType::None)
    {
        host.requestRestart(restartType);
    }
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::authorizeRequest(const uint8_t* apdu, const uint8_t apduLength,
                                                       uint8_t* response, uint8_t& responseLength)
{
    // only T_Data_Connected (03_03_07 v02.01.01 Table 1 p. 10); a request without the whole key is ignored
    if (!apduDataConnected(apdu) || tooShort(apduLength, AUTHORIZE_REQUEST_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    // every key gets the level 0 (Vol 6 Profiles v02.01.01 4.2 note 10), the stored keys don't change that
    apduSetApciCommand(response, APCI_AUTHORIZE_RESPONSE_PDU, 0);
    response[AUTHORIZE_LEVEL_INDEX] = AUTHORIZE_LEVEL_GRANTED;
    responseLength = AUTHORIZE_RESPONSE_LENGTH;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::keyWrite(const uint8_t* apdu, const uint8_t apduLength, uint8_t* response,
                                               uint8_t& responseLength)
{
    // only T_Data_Connected (03_03_07 v02.01.01 Table 1 p. 10) and exactly the level and the key
    if (!apduDataConnected(apdu) || (apduLength != KEY_WRITE_LENGTH))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t level = apdu[KEY_WRITE_LEVEL_INDEX];
    uint32_t key = 0;
    for (uint32_t octet = 0; octet < KEY_LENGTH; octet++)
    {
        key = (key << BITS_PER_OCTET) | apdu[KEY_WRITE_KEY_INDEX + octet]; // big endian
    }

    // The level 3 is the free access without a key (03_03_07 v02.01.01 3.5.8 Figure 88), a level beyond the 4 levels of
    // System B does not exist (06 Profiles v02.01.01 4.2 row 12): there is no entry for the key (interpretation, 3.5.8
    // names FFh for a current level above the requested one only). The current level is always 0, A_Authorize grants
    // the level 0 for every key (06 Profiles v02.01.01 4.2 note 10), so it is never above the requested one. FFFFFFFFh
    // sets the entry invalid, any other key is stored (3.5.8); a write that fails stores nothing.
    uint8_t responseLevel = level;
    if (level >= store.memoryLayout().keyLevels)
    {
        responseLevel = KEY_RESPONSE_LEVEL_FAILED;
    }
    else if (WRITE_GUARD && !writeAllowed())
    {
        return SystemBServiceResult::NoResponse; // ignored like a refusal of the access rights, nothing is stored
    }
    else if (!store.setAccessKey(level, key))
    {
        failHardInDebug();
        responseLevel = KEY_RESPONSE_LEVEL_FAILED;
    }

    apduSetApciCommand(response, APCI_KEY_RESPONSE, 0);
    response[KEY_WRITE_LEVEL_INDEX] = responseLevel;
    responseLength = APCI_KEY_RESPONSE_APDU_LENGTH;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::propertyValue(const ApciCommand apciCmd, const uint8_t* apdu,
                                                    const uint8_t apduLength, uint8_t* response,
                                                    uint8_t& responseLength)
{
    // a request without the octets up to the start index is ignored, before they are read
    const bool read = (apciCmd == APCI_PROPERTY_VALUE_READ_PDU);
    uint8_t pduSize = PROPERTY_VALUE_WRITE_PDU_SIZE;
    if (read)
    {
        pduSize = PROPERTY_VALUE_READ_PDU_SIZE;
    }
    if (tooShort(apduLength, pduSize))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t objectIdx = apdu[PROPERTY_OBJECT_INDEX_OFFSET];
    const auto id = static_cast<PropertyID>(apdu[PROPERTY_ID_OFFSET]);
    const uint8_t countAndStart = apdu[PROPERTY_NR_OF_ELEM_OFFSET];
    const uint8_t count = countAndStart >> PROPERTY_NR_OF_ELEM_Pos;
    const auto start = static_cast<uint16_t>(((countAndStart & PROPERTY_START_INDEX_HIGH_Msk) << BITS_PER_OCTET) |
                                             apdu[PROPERTY_START_INDEX_LOW_OFFSET]);

    apduSetApciCommand(response, APCI_PROPERTY_VALUE_RESPONSE_PDU, 0);
    response[PROPERTY_OBJECT_INDEX_OFFSET] = objectIdx;
    response[PROPERTY_ID_OFFSET] = apdu[PROPERTY_ID_OFFSET];
    response[PROPERTY_NR_OF_ELEM_OFFSET] = countAndStart;
    response[PROPERTY_START_INDEX_LOW_OFFSET] = apdu[PROPERTY_START_INDEX_LOW_OFFSET];

    PropertyResponse value{response + PROPERTY_VALUE_OFFSET, PROPERTY_VALUE_CAPACITY, 0, count};
    bool found;
    if (isFunctionProperty(objectIdx, id))
    {
        found = false; // a function property is no data property, the request fails like any other (3.4.7.3)
    }
    else if (read)
    {
        found = objects.valueRead(objectIdx, id, count, start, value);
    }
    else if (WRITE_GUARD && propertyWriteRefused(objectIdx, id))
    {
        found = false; // nothing is written, the request fails like any other
    }
    else
    {
        // the value follows the start index, the request may have no value octets (then dataLength is 0)
        const auto dataLength = static_cast<uint8_t>(apduLength + TPCI_OCTET_COUNT - PROPERTY_VALUE_OFFSET);
        found = objects.valueWrite(objectIdx, id, count, start, apdu + PROPERTY_VALUE_OFFSET, dataLength, value);
    }

    // a failed service answers nr_of_elem 0 with the start index unchanged (03_03_07 v02.01.01 3.4.4.1, 3.4.4.2)
    if (!found)
    {
        value.count = 0;
        value.length = 0;
    }
    // a written PID_MAX_RETRY_COUNT of the device object goes to the host, it applies from the next frame on
    if (found && !read && (objectIdx == DEVICE_OBJECT_IDX) && (id == PID_MAX_RETRY_COUNT))
    {
        setMaxRetry();
    }
    response[PROPERTY_NR_OF_ELEM_OFFSET] = static_cast<uint8_t>((value.count << PROPERTY_NR_OF_ELEM_Pos) |
                                                                (countAndStart & PROPERTY_START_INDEX_HIGH_Msk));
    responseLength = static_cast<uint8_t>(PROPERTY_VALUE_RESPONSE_LENGTH + value.length);
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::propertyDescription(const uint8_t* apdu, const uint8_t apduLength,
                                                          uint8_t* response, uint8_t& responseLength)
{
    if (tooShort(apduLength, PROPERTY_DESCRIPTION_READ_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t objectIdx = apdu[PROPERTY_OBJECT_INDEX_OFFSET];
    const uint8_t propertyIndex = apdu[PROPERTY_INDEX_OFFSET];
    PropertyDescription description{};
    const bool found = objects.descriptionRead(objectIdx, static_cast<PropertyID>(apdu[PROPERTY_ID_OFFSET]),
                                               propertyIndex, description);
    if constexpr (EXTENDED_SERVICES)
    {
        PropertyObjectList::describeFunctionAsOneElement(description, false); // 3.4.7.3
    }

    apduSetApciCommand(response, APCI_PROPERTY_DESCRIPTION_RESPONSE_PDU, 0);
    response[PROPERTY_OBJECT_INDEX_OFFSET] = objectIdx;
    response[PROPERTY_INDEX_OFFSET] = propertyIndex;
    responseLength = PROPERTY_DESCRIPTION_RESPONSE_LENGTH;
    if (!found)
    {
        // a property that is not there has the type 0 and max_nr_of_elem 0 (03_03_07 v02.01.01 3.4.3.1)
        response[PROPERTY_ID_OFFSET] = apdu[PROPERTY_ID_OFFSET];
        response[PROPERTY_TYPE_OFFSET] = 0;
        response[PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] = 0;
        response[PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET] = 0;
        response[PROPERTY_ACCESS_OFFSET] = 0;
        return SystemBServiceResult::Response;
    }

    // the correct property_index also for a request by the property id (03_03_07 v02.01.01 3.4.3.1 p. 56)
    response[PROPERTY_INDEX_OFFSET] = description.index;
    response[PROPERTY_ID_OFFSET] = static_cast<uint8_t>(description.id);
    response[PROPERTY_TYPE_OFFSET] = description.type;
    response[PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] =
            static_cast<uint8_t>(description.maxElements >> BITS_PER_OCTET) & PROPERTY_MAX_NR_OF_ELEM_HIGH_Msk;
    response[PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET] = static_cast<uint8_t>(description.maxElements);
    response[PROPERTY_ACCESS_OFFSET] = description.access;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::userMemoryService(const ApciCommand apciCmd, const uint8_t* apdu,
                                                        const uint8_t apduLength, uint8_t* response,
                                                        uint8_t& responseLength)
{
    // only T_Data_Connected (03_03_07 v02.01.01 Table 1); a request without the address octets is ignored, before they
    // are read
    if (!apduDataConnected(apdu) || tooShort(apduLength, USER_MEMORY_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t extensionAndNumber = apdu[USER_MEMORY_EXTENSION_NUMBER_INDEX];
    const uint8_t count = extensionAndNumber & USER_MEMORY_NUMBER_Msk;
    const uint32_t extension = extensionAndNumber >> USER_MEMORY_ADDRESS_EXTENSION_Pos;
    const uint32_t address =
            (extension << USER_MEMORY_EXTENSION_ADDRESS_Pos) | bigEndian16(apdu + USER_MEMORY_ADDRESS_HIGH_INDEX);
    if (apciCmd == APCI_USER_MEMORY_READ_PDU)
    {
        return userMemoryResponse(address, count, response, responseLength);
    }

    // A_UserMemory_Write is ignored if the number is too large or doesn't match the data (3.5.6.3 Error handling)
    const auto dataLength = static_cast<uint8_t>(apduLength + TPCI_OCTET_COUNT - USER_MEMORY_DATA_INDEX);
    if ((count > USER_MEMORY_MAX_NUMBER) || (dataLength != count))
    {
        return SystemBServiceResult::NoResponse;
    }

    // all octets or none (3.5.6.3 Error handling); in verify mode the data are read back, a failed write is answered
    // with the number 0
    // only a write into the user memory asks the host, a refused one fails like any other
    const bool written = inUserMemory(address, count) && (!WRITE_GUARD || writeAllowed()) &&
                         store.write(address, apdu + USER_MEMORY_DATA_INDEX, count);
    const bool verify = (host.ramValue(SystemBRamValue::DeviceControl) & DEVCTRL_MEM_AUTO_RESPONSE) != 0;
    if (!verify)
    {
        return SystemBServiceResult::NoResponse;
    }
    uint8_t responseCount = 0;
    if (written)
    {
        responseCount = count;
    }
    return userMemoryResponse(address, responseCount, response, responseLength);
}

SystemBServiceResult SystemBServices::userMemoryResponse(const uint32_t address, uint8_t count, uint8_t* response,
                                                         uint8_t& responseLength)
{
    // a problem is answered with the number 0 and no data (3.5.6.2 Error handling)
    if ((count > USER_MEMORY_MAX_NUMBER) || !inUserMemory(address, count) ||
        !store.read(address, response + USER_MEMORY_DATA_INDEX, count))
    {
        count = 0;
    }
    const auto extension = static_cast<uint8_t>(address >> USER_MEMORY_EXTENSION_ADDRESS_Pos);
    const auto extensionAndNumber = static_cast<uint8_t>((extension << USER_MEMORY_ADDRESS_EXTENSION_Pos) | count);
    apduSetApciCommand(response, APCI_USER_MEMORY_RESPONSE_PDU, 0);
    response[USER_MEMORY_EXTENSION_NUMBER_INDEX] = extensionAndNumber;
    response[USER_MEMORY_ADDRESS_HIGH_INDEX] = static_cast<uint8_t>(address >> BITS_PER_OCTET);
    response[USER_MEMORY_ADDRESS_LOW_INDEX] = static_cast<uint8_t>(address);
    responseLength = static_cast<uint8_t>(count + USER_MEMORY_DATA_INDEX - TPCI_OCTET_COUNT);
    return SystemBServiceResult::Response;
}

bool SystemBServices::inUserMemory(const uint32_t address, const uint32_t count) const
{
    const SystemBLayout& layout = store.memoryLayout();
    return (count != 0) && (address >= layout.allocationStart) && (address < layout.allocationEnd) &&
           (count <= layout.allocationEnd - address);
}

SystemBServiceResult SystemBServices::userManufacturerInfo(const uint8_t* apdu, uint8_t* response,
                                                           uint8_t& responseLength)
{
    // only T_Data_Connected (03_03_07 v02.01.01 Table 1)
    if (!apduDataConnected(apdu))
    {
        return SystemBServiceResult::NoResponse;
    }

    // The manufacturer identification has one octet, a manufacturer code above 255 doesn't fit (3.5.6.5 Limitations):
    // the request is ignored instead of answered with a part of the code
    uint8_t manufacturerId[MANUFACTURER_ID_SIZE] = {};
    PropertyResponse value{manufacturerId, sizeof(manufacturerId), 0, 1};
    const bool readable = objects.valueRead(DEVICE_OBJECT_IDX, PID_MANUFACTURER_ID, 1, FIRST_ELEMENT, value) &&
                          (value.length == sizeof(manufacturerId));
    if (!readable || (manufacturerId[MANUFACTURER_ID_HIGH_INDEX] != 0))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint16_t specificInfo = host.manufacturerSpecificInfo();
    apduSetApciCommand(response, APCI_USER_MANUFACTURER_INFO_RESPONSE_PDU, 0);
    response[MANUFACTURER_INFO_ID_INDEX] = manufacturerId[MANUFACTURER_ID_LOW_INDEX];
    response[MANUFACTURER_INFO_SPECIFIC_HIGH_INDEX] = static_cast<uint8_t>(specificInfo >> BITS_PER_OCTET);
    response[MANUFACTURER_INFO_SPECIFIC_LOW_INDEX] = static_cast<uint8_t>(specificInfo);
    responseLength = MANUFACTURER_INFO_RESPONSE_LENGTH;
    return SystemBServiceResult::Response;
}

void SystemBServices::setMaxRetry()
{
    uint8_t maxRetryCount = 0;
    PropertyResponse value{&maxRetryCount, sizeof(maxRetryCount), 0, 1};
    if (!objects.valueRead(DEVICE_OBJECT_IDX, PID_MAX_RETRY_COUNT, 1, FIRST_ELEMENT, value) ||
        (value.length != sizeof(maxRetryCount)))
    {
        return; // the device keeps its repetitions
    }
    const auto busy = static_cast<uint8_t>((maxRetryCount & SystemBProperties::MAX_RETRY_BUSY_Msk) >>
                                           SystemBProperties::MAX_RETRY_BUSY_Pos);
    const auto nak = static_cast<uint8_t>((maxRetryCount & SystemBProperties::MAX_RETRY_NAK_Msk) >>
                                          SystemBProperties::MAX_RETRY_NAK_Pos);
    host.setMaxRetry(busy, nak);
}

void SystemBServices::resetToDefaultState()
{
    const SystemBLayout& layout = store.memoryLayout();

    // No memory is allocated after the reset, so all memory of the allocation is unused and set to 00h: what the
    // tables hold now, and what an Unload left (03_05_02 v02.01.02 3.7.1.2.3.2.2). A write error is not evaluated, a
    // failed non-volatile memory is found when it is saved before the restart.
    store.fill(layout.allocationStart, layout.allocationEnd - layout.allocationStart, 0);

    // the load states are indexed by the interface object index, the table index is one less
    for (uint32_t tableIdx = 0; tableIdx < SystemBLayout::TABLE_COUNT; tableIdx++)
    {
        store.setTableAddr(tableIdx, 0); // like an Unload, no memory is allocated
        store.setAllocationSize(tableIdx, 0);
        store.clearMcb(tableIdx);            // all elements, also those the ETS wrote
        store.setDefaultMcbAccess(tableIdx); // the lowest access level for the tables 0 to 2
        static_cast<void>(host.storeLoadState(static_cast<uint8_t>(tableIdx + 1), LOAD_STATE_UNLOADED));
        store.setErrorCode(tableIdx, 0);
    }

    // The Authorisation Keys of the level of the Management Client and of the higher levels get their default
    // (03_05_02 v02.01.02 3.7.1.2.3.2.3, Erase Codes 02h and 07h). The client always has the level 0 (06 Profiles
    // v02.01.01 4.2 note 10), so all keys are set to FFFFFFFFh, the ex-factory value (note 15).
    for (uint32_t level = 0; level < layout.keyLevels; level++)
    {
        store.setAccessKey(level, SystemBStore::KEY_INVALID);
    }
}

/** @}*/
