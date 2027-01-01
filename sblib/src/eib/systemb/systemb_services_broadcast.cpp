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
 * @file   systemb_services_broadcast.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

// The broadcast services have a source file of their own: a device with a BCU serves them in the BCU and doesn't link
// this one.

#include "sblib/eib/systemb/services.h"
#include "sblib/eib/apci.h"
#include "sblib/eib/serial_number.h"
#include "systemb_services_apdu.h"
#include <cstring>

using namespace systemBServicesApdu;

namespace
{
    // PDU sizes from the TPCI octet on (KNX 03_03_07 v02.01.01), a shorter request is ignored: the serial number of
    // A_IndividualAddressSerialNumber_Read (3.2.4 Figure 12), the serial number and the new address of
    // A_IndividualAddressSerialNumber_Write (3.2.5 Figure 14); the 4 reserved octets behind it are not read
    constexpr uint8_t SERIAL_NUMBER_READ_PDU_SIZE = SERIAL_NUMBER_INDEX + KNX_SERIAL_NUMBER_LENGTH;
    constexpr uint8_t SERIAL_NUMBER_WRITE_PDU_SIZE = SERIAL_NUMBER_NEW_ADDRESS_LOW_INDEX + 1;

    // A_IndividualAddressSerialNumber_Response (3.2.4 Figure 13): the serial number, the domain address and 2
    // reserved octets; TP has no domain address, the octets are 0000h as in the BCU 2
    constexpr uint8_t SERIAL_NUMBER_RESPONSE_LENGTH =
            SERIAL_NUMBER_RESERVED_INDEX + SERIAL_NUMBER_RESERVED_SIZE - TPCI_OCTET_COUNT;
} // namespace

SystemBServiceResult SystemBServices::processBroadcast(const ApciCommand apciCmd, const uint8_t* apdu,
                                                       const uint8_t apduLength, uint8_t* response,
                                                       uint8_t& responseLength)
{
    switch (apciCmd)
    {
        case APCI_INDIVIDUAL_ADDRESS_READ_PDU:
            return individualAddressRead(apduLength, response, responseLength);

        case APCI_INDIVIDUAL_ADDRESS_WRITE_PDU:
            return individualAddressWrite(apdu, apduLength);

        case APCI_INDIVIDUALADDRESS_SERIALNUMBER_READ_PDU:
            return serialNumberRead(apdu, apduLength, response, responseLength);

        case APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU:
            return serialNumberWrite(apdu, apduLength);

#   ifdef SBLIB_SYSTEMB_COUPLER_SERVICES
        case APCI_NETWORKPARAMETER_READ_PDU:
            return networkParameterRead(apdu, apduLength, response, responseLength);
#   endif

        default:
            return SystemBServiceResult::NotHandled;
    }
}

SystemBServiceResult SystemBServices::individualAddressRead(const uint8_t apduLength, uint8_t* response,
                                                            uint8_t& responseLength)
{
    // a response only in programming mode (3.2.3)
    if ((apduLength < APCI_INDIVIDUAL_ADDRESS_READ_APDU_LENGTH) || !host.programmingMode())
    {
        return SystemBServiceResult::NoResponse;
    }

    // the response has no octet behind the APCI either (Figure 11), the address is its source address
    apduSetApciCommand(response, APCI_INDIVIDUAL_ADDRESS_RESPONSE_PDU, 0);
    responseLength = APCI_INDIVIDUAL_ADDRESS_READ_APDU_LENGTH;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::individualAddressWrite(const uint8_t* apdu, const uint8_t apduLength)
{
    // ignored if the device is not in programming mode (3.2.2), there is no response
    if ((apduLength < APCI_INDIVIDUAL_ADDRESS_WRITE_APDU_LENGTH) || !host.programmingMode())
    {
        return SystemBServiceResult::NoResponse;
    }
    if (WRITE_GUARD && !writeAllowed())
    {
        return SystemBServiceResult::NoResponse; // refused by the host, the address stays
    }

    host.setOwnAddress(bigEndian16(apdu + INDIVIDUAL_ADDRESS_NEW_ADDRESS_HIGH_INDEX));
    return SystemBServiceResult::NoResponse;
}

SystemBServiceResult SystemBServices::serialNumberRead(const uint8_t* apdu, const uint8_t apduLength,
                                                       uint8_t* response, uint8_t& responseLength)
{
    // a response only to the own serial number (3.2.4)
    if (tooShort(apduLength, SERIAL_NUMBER_READ_PDU_SIZE) || !ownSerialNumber(apdu + SERIAL_NUMBER_INDEX) ||
        !host.linkIdle())
    {
        return SystemBServiceResult::NoResponse;
    }

    apduSetApciCommand(response, APCI_INDIVIDUALADDRESS_SERIALNUMBER_RESPONSE_PDU, 0);
    memcpy(response + SERIAL_NUMBER_INDEX, apdu + SERIAL_NUMBER_INDEX, KNX_SERIAL_NUMBER_LENGTH);
    response[SERIAL_NUMBER_DOMAIN_ADDRESS_HIGH_INDEX] = 0;
    response[SERIAL_NUMBER_DOMAIN_ADDRESS_LOW_INDEX] = 0;
    memset(response + SERIAL_NUMBER_RESERVED_INDEX, 0, SERIAL_NUMBER_RESERVED_SIZE);
    responseLength = SERIAL_NUMBER_RESPONSE_LENGTH;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::serialNumberWrite(const uint8_t* apdu, const uint8_t apduLength)
{
    // only the device with the serial number takes the new address (3.2.5), there is no response
    if (tooShort(apduLength, SERIAL_NUMBER_WRITE_PDU_SIZE) || !ownSerialNumber(apdu + SERIAL_NUMBER_INDEX) ||
        !host.linkIdle())
    {
        return SystemBServiceResult::NoResponse;
    }
    // asked after the link, a request that the core doesn't serve doesn't ask
    if (WRITE_GUARD && !writeAllowed())
    {
        return SystemBServiceResult::NoResponse; // refused by the host, the address stays
    }

    host.setOwnAddress(bigEndian16(apdu + SERIAL_NUMBER_NEW_ADDRESS_HIGH_INDEX));
    return SystemBServiceResult::NoResponse;
}

bool SystemBServices::ownSerialNumber(const uint8_t* serialNumber) const
{
    uint8_t own[KNX_SERIAL_NUMBER_LENGTH] = {};
    PropertyResponse value{own, sizeof(own), 0, 1};
    const bool readable = objects.valueRead(DEVICE_OBJECT_IDX, PID_SERIAL_NUMBER, 1, FIRST_ELEMENT, value) &&
                          (value.length == sizeof(own));
    return readable && (memcmp(serialNumber, own, sizeof(own)) == 0);
}

/** @}*/
