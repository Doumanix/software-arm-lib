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
 * @file   systemb_services_coupler.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

// The coupler specific services of the System B core have a source file of their own, like the broadcast services;
// without the build option SBLIB_SYSTEMB_COUPLER_SERVICES it is empty.

#ifdef SBLIB_SYSTEMB_COUPLER_SERVICES

#   include "sblib/eib/systemb/services.h"
#   include "sblib/eib/apci.h"
#   include "sblib/eib/knx_tpdu.h"
#   include "sblib/eib/userRam.h"
#   include "systemb_services_apdu.h"
#   include <algorithm>
#   include <cstdint>
#   include <cstring>

using namespace systemBServicesApdu;

namespace
{
    /// A_FilterTable_Read and _Write up to the address, a shorter request is ignored (KNX 03_03_07 v02.01.01 3.6.2
    /// Figure 92, 3.6.3 Figure 94)
    constexpr uint8_t FILTER_TABLE_PDU_SIZE = FILTER_TABLE_DATA_INDEX;

    /// The number has one octet, a request names 1 to 254 octets (3.6.2, 3.6.3)
    constexpr uint8_t FILTER_TABLE_NUMBER_LIMIT = 254;
    /// A larger number does not fit into the response, more than Maximum APDU Length - 4 (3.6.2 Error handling)
    constexpr uint8_t FILTER_TABLE_MAX_NUMBER = std::min<uint32_t>(
            SBLIB_MAX_APDU_LENGTH - (FILTER_TABLE_DATA_INDEX - TPCI_OCTET_COUNT), FILTER_TABLE_NUMBER_LIMIT);

    // The Filter Table Realisation Type 2 from the address 0200h to 21FFh (KNX 03_05_01 v01.10.01 5.2.1.2): one bit
    // for each of the 65536 group addresses (5.2.1.3)
    constexpr uint32_t FILTER_TABLE_START = 0x0200;
    constexpr uint32_t FILTER_TABLE_SIZE = 0x2000;

    /// @return true if the @p count octets from @p address are in the filter table, at least one
    constexpr bool inFilterTable(const uint32_t address, const uint32_t count)
    {
        return (count != 0) && (address >= FILTER_TABLE_START) && (address < FILTER_TABLE_START + FILTER_TABLE_SIZE) &&
               (count <= FILTER_TABLE_START + FILTER_TABLE_SIZE - address);
    }

    /// @return the octet of the filter table at @p address, the one place where the address becomes an offset
    constexpr uint32_t filterTableOffset(const uint32_t address)
    {
        return address - FILTER_TABLE_START;
    }

    /// A_NetworkParameter_Read of PID_OBJECT_TYPE: the test_info is the one octet 00h (KNX 03_05_01 v01.10.01 4.5.2.2)
    constexpr uint8_t NETWORK_PARAMETER_READ_PDU_SIZE = NETWORK_PARAMETER_TEST_INFO_INDEX + 1;
    constexpr uint8_t OBJECT_TYPE_TEST_INFO = 0x00;
    /// The object type of the router object, 0006h (4.5.2.1)
    constexpr auto ROUTER_OBJECT_TYPE = static_cast<uint16_t>(InterfaceObjectType::Router);
    /// The test_result behind the test_info: the value of PID_OBJECT_TYPE, 2 octets (PDT_UNSIGNED_INT, 4.2.1)
    constexpr uint8_t NETWORK_PARAMETER_TEST_RESULT_INDEX = NETWORK_PARAMETER_READ_PDU_SIZE;
    constexpr uint8_t OBJECT_TYPE_SIZE = 2;
    constexpr uint8_t NETWORK_PARAMETER_RESPONSE_LENGTH =
            NETWORK_PARAMETER_TEST_RESULT_INDEX + OBJECT_TYPE_SIZE - TPCI_OCTET_COUNT;
    /// The object index has one octet, the list has at most this many objects (KNX 03_03_07 v02.01.01 3.4.4.1)
    constexpr uint16_t OBJECT_INDEX_COUNT = UINT8_MAX + 1;
} // namespace

SystemBServiceResult SystemBServices::filterTableService(const ApciCommand apciCmd, const uint8_t* apdu,
                                                         const uint8_t apduLength, uint8_t* response,
                                                         uint8_t& responseLength)
{
    // only T_Data_Connected (03_03_07 v02.01.01 Table 1 p. 10), a connectionless request has no reaction
    if (!apduDataConnected(apdu))
    {
        return SystemBServiceResult::NoResponse;
    }
    // A_FilterTable_Open has no response in either mode (3.6.1) and no effect, it doesn't ask the host
    if (apciCmd == APCI_FILTER_TABLE_OPEN_PDU)
    {
        return SystemBServiceResult::NoResponse;
    }
    // a request without the address octets is ignored, before they are read
    if (tooShort(apduLength, FILTER_TABLE_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t count = apdu[FILTER_TABLE_NUMBER_INDEX];
    const uint16_t address = bigEndian16(apdu + FILTER_TABLE_ADDRESS_HIGH_INDEX);
    if (apciCmd == APCI_FILTER_TABLE_READ_PDU)
    {
        return filterTableResponse(address, count, response, responseLength);
    }
    return filterTableWrite(address, count, apdu, apduLength, response, responseLength);
}

SystemBServiceResult SystemBServices::filterTableWrite(const uint16_t address, const uint8_t count,
                                                       const uint8_t* apdu, const uint8_t apduLength,
                                                       uint8_t* response, uint8_t& responseLength)
{
    // ignored if the number doesn't match the data
    const auto dataLength = static_cast<uint8_t>(apduLength + TPCI_OCTET_COUNT - FILTER_TABLE_DATA_INDEX);
    if (dataLength != count)
    {
        return SystemBServiceResult::NoResponse;
    }

    // all octets in the table and a response that fits, else nothing is written (3.6.3); only then the host is asked
    // and a refused write fails like any other
    const bool acceptable = inFilterTable(address, count) && (count <= FILTER_TABLE_MAX_NUMBER);
    const bool written = acceptable && (!WRITE_GUARD || writeAllowed()) &&
                         host.writeFilterTable(filterTableOffset(address), apdu + FILTER_TABLE_DATA_INDEX, count);
    const bool verify = (host.ramValue(SystemBRamValue::DeviceControl) & DEVCTRL_MEM_AUTO_RESPONSE) != 0;
    if (!verify)
    {
        return SystemBServiceResult::NoResponse;
    }
    // the octets written are read back (3.6.3), a failed write is answered with the number 0
    uint8_t responseCount = 0;
    if (written)
    {
        responseCount = count;
    }
    return filterTableResponse(address, responseCount, response, responseLength);
}

SystemBServiceResult SystemBServices::filterTableResponse(const uint16_t address, uint8_t count, uint8_t* response,
                                                          uint8_t& responseLength)
{
    // a problem is answered with the number 0 and no data (3.6.2 Error handling)
    if ((count > FILTER_TABLE_MAX_NUMBER) || !inFilterTable(address, count) ||
        !host.readFilterTable(filterTableOffset(address), response + FILTER_TABLE_DATA_INDEX, count))
    {
        count = 0;
    }
    apduSetApciCommand(response, APCI_FILTER_TABLE_RESPONSE_PDU, 0);
    response[FILTER_TABLE_NUMBER_INDEX] = count;
    response[FILTER_TABLE_ADDRESS_HIGH_INDEX] = static_cast<uint8_t>(address >> BITS_PER_OCTET);
    response[FILTER_TABLE_ADDRESS_LOW_INDEX] = static_cast<uint8_t>(address);
    responseLength = static_cast<uint8_t>(count + FILTER_TABLE_DATA_INDEX - TPCI_OCTET_COUNT);
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::networkParameterRead(const uint8_t* apdu, const uint8_t apduLength,
                                                           uint8_t* response, uint8_t& responseLength)
{
    // only the object type of the router object with the test_info 00h, anything else has no reaction (03_05_01
    // v01.10.01 4.5.2.2, 03_03_07 v02.01.01 3.2.6 Table 2); the length is checked before the octets are read
    const bool objectTypeRead = (apduLength + TPCI_OCTET_COUNT == NETWORK_PARAMETER_READ_PDU_SIZE) &&
                                (bigEndian16(apdu + NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX) == ROUTER_OBJECT_TYPE) &&
                                (apdu[NETWORK_PARAMETER_PID_INDEX] == PID_OBJECT_TYPE) &&
                                (apdu[NETWORK_PARAMETER_TEST_INFO_INDEX] == OBJECT_TYPE_TEST_INFO);
    if (!objectTypeRead || !readRouterObjectType(response + NETWORK_PARAMETER_TEST_RESULT_INDEX))
    {
        return SystemBServiceResult::NoResponse;
    }

    // the same service parameter values, the test_result is the property value (4.5.2.2)
    apduSetApciCommand(response, APCI_NETWORKPARAMETER_RESPONSE_PDU, 0);
    memcpy(response + NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX, apdu + NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX,
           NETWORK_PARAMETER_READ_PDU_SIZE - NETWORK_PARAMETER_OBJECT_TYPE_HIGH_INDEX);
    responseLength = NETWORK_PARAMETER_RESPONSE_LENGTH;
    return SystemBServiceResult::Response;
}

bool SystemBServices::readRouterObjectType(uint8_t* value) const
{
    // any object index, an object without a handler or without the property is skipped
    for (uint16_t objectIdx = 0; objectIdx < OBJECT_INDEX_COUNT; objectIdx++)
    {
        PropertyResponse objectType{value, OBJECT_TYPE_SIZE, 0, 1};
        const bool readable =
                objects.valueRead(static_cast<uint8_t>(objectIdx), PID_OBJECT_TYPE, 1, FIRST_ELEMENT, objectType) &&
                (objectType.length == OBJECT_TYPE_SIZE);
        if (readable && (bigEndian16(value) == ROUTER_OBJECT_TYPE))
        {
            return true;
        }
    }
    return false;
}

#endif /* SBLIB_SYSTEMB_COUPLER_SERVICES */

/** @}*/
