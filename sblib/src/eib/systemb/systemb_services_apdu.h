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
 * @file   systemb_services_apdu.h
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#ifndef SBLIB_EIB_SYSTEMB_SYSTEMB_SERVICES_APDU_H_
#define SBLIB_EIB_SYSTEMB_SYSTEMB_SERVICES_APDU_H_

#include <cstdint>

/**
 * @brief What the source files of @ref SystemBServices share: the services of a point-to-point connection
 *        (systemb_services.cpp) and the broadcast services (systemb_services_broadcast.cpp), which only a device
 *        without a BCU links.
 */
namespace systemBServicesApdu
{
    // The lengths count the octets behind the TPCI octet, the spec counts the PDU from the TPCI octet on
    constexpr uint8_t TPCI_OCTET_COUNT = 1;
    constexpr uint32_t BITS_PER_OCTET = 8;

    // the device object holds PID_MANUFACTURER_ID, PID_SERIAL_NUMBER and PID_MAX_RETRY_COUNT (KNX 03_05_01 v01.10.01
    // 4.3), element 1 is the first one
    constexpr uint8_t DEVICE_OBJECT_IDX = 0;
    constexpr uint16_t FIRST_ELEMENT = 1;

    /// @return true if a request of @p apduLength octets behind the TPCI octet is shorter than @p pduSize
    constexpr bool tooShort(const uint8_t apduLength, const uint8_t pduSize)
    {
        return apduLength + TPCI_OCTET_COUNT < pduSize;
    }

    /// @return the big endian 16 bit value at @p high and @p high + 1
    constexpr uint16_t bigEndian16(const uint8_t* high)
    {
        return static_cast<uint16_t>((high[0] << BITS_PER_OCTET) | high[1]);
    }
} // namespace systemBServicesApdu

#endif /* SBLIB_EIB_SYSTEMB_SYSTEMB_SERVICES_APDU_H_ */
/** @}*/
