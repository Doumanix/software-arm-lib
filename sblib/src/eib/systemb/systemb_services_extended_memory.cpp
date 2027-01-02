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
 * @file   systemb_services_extended_memory.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

// The extended memory services (KNX 03_03_07 v02.01.01 3.4.9) have a source file of their own, built with the CMake
// option SBLIB_SYSTEMB_EXTENDED_SERVICES: they address the memory of the device with 24 bit. The memory is the one of
// SystemBHost, which tells with memoryAccess() why a range is not served.
//
// The file is in the source list of every build, the IDE projects compile every file of the folder; without the
// option it is empty.

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES

#include "sblib/eib/systemb/services.h"
#include "sblib/eib/apci.h"
#include "systemb_services_apdu.h"
#include <algorithm>

using namespace systemBServicesApdu;

namespace
{
    /// PDU size from the TPCI octet on, a shorter request is ignored: A_MemoryExtended_Read 3.4.9.1 Figure 66
    constexpr uint8_t MEMORY_EXT_READ_PDU_SIZE = MEMORY_EXT_DATA_OFFSET;

    /// A_MemoryExtended_Write without its data, the data follow the address (3.4.9.2 Figure 69)
    constexpr uint8_t MEMORY_EXT_WRITE_PDU_SIZE = MEMORY_EXT_DATA_OFFSET;

    /// A_MemoryExtended_Read_Response without data and A_MemoryExtended_Write_Response: the Return Code and the address
    /// (3.4.9.1 Figure 68, 3.4.9.2 Figure 71)
    constexpr uint8_t MEMORY_EXT_RESPONSE_LENGTH = MEMORY_EXT_DATA_OFFSET - TPCI_OCTET_COUNT;
} // namespace

SystemBServiceResult SystemBServices::extendedMemoryService(const ApciCommand apciCmd, const uint8_t* apdu,
                                                            const uint8_t apduLength, uint8_t* response,
                                                            uint8_t& responseLength)
{
    switch (apciCmd)
    {
        case APCI_MEMORY_EXT_READ_PDU:
            return memoryExtRead(apdu, apduLength, response, responseLength);

        case APCI_MEMORY_EXT_WRITE_PDU:
            return memoryExtWrite(apdu, apduLength, response, responseLength);

        default:
            return SystemBServiceResult::NotHandled;
    }
}

SystemBReturnCode SystemBServices::memoryExtRange(const uint32_t address, const uint8_t count,
                                                  const SystemBMemoryAccess access)
{
    if (count == 0)
    {
        return SystemBReturnCode::Error;
    }

    // the address has 24 bit, so the sum can't overflow; a range behind the address space is not there, it is never cut
    if (address + count - 1 > MEMORY_EXT_ADDRESS_MAX)
    {
        return SystemBReturnCode::AddressVoid;
    }

    // the access level of the memory is not checked, as in the old memory services
    return host.memoryAccess(address, count, access);
}

SystemBServiceResult SystemBServices::memoryExtRead(const uint8_t* apdu, const uint8_t apduLength, uint8_t* response,
                                                    uint8_t& responseLength)
{
    if (tooShort(apduLength, MEMORY_EXT_READ_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t count = apdu[MEMORY_EXT_COUNT_OFFSET];
    const uint32_t address = apduMemoryExtAddress(apdu);

    // More data than the response holds is answered before the memory is asked (3.4.9.1 Table 3): more than the
    // maximum APDU length leaves behind its octets without data is E_LENGTH_EXCEEDS_MAX_APDU_LENGTH
    SystemBReturnCode code = SystemBReturnCode::LengthExceedsMaxApduLength;
    if (count <= responseRoom(MEMORY_EXT_RESPONSE_LENGTH))
    {
        code = memoryExtRange(address, count, SystemBMemoryAccess::Read);
    }

    uint8_t dataLength = 0;
    if (code == SystemBReturnCode::Success)
    {
        // the host allowed the range, so a read that fails has a fault of the memory itself
        code = SystemBReturnCode::MemoryError;
        if (host.readMemory(address, response + MEMORY_EXT_DATA_OFFSET, count))
        {
            code = SystemBReturnCode::Success;
            dataLength = count;
        }
    }

    // a failed service answers the Return Code and the address of the request without data (Figure 68)
    apduSetApciCommand(response, APCI_MEMORY_EXT_READ_RESPONSE_PDU, 0);
    response[MEMORY_EXT_RETURN_CODE_OFFSET] = static_cast<uint8_t>(code);
    std::copy_n(apdu + MEMORY_EXT_ADDRESS_OFFSET, MEMORY_EXT_ADDRESS_LENGTH, response + MEMORY_EXT_ADDRESS_OFFSET);
    responseLength = static_cast<uint8_t>(MEMORY_EXT_RESPONSE_LENGTH + dataLength);
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::memoryExtWrite(const uint8_t* apdu, const uint8_t apduLength, uint8_t* response,
                                                     uint8_t& responseLength)
{
    if (tooShort(apduLength, MEMORY_EXT_WRITE_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t count = apdu[MEMORY_EXT_COUNT_OFFSET];
    const uint32_t address = apduMemoryExtAddress(apdu);
    const auto dataLength = static_cast<uint8_t>(apduLength + TPCI_OCTET_COUNT - MEMORY_EXT_DATA_OFFSET);

    // a number that is not the number of the data octets is E_ERROR; nothing is asked of the host then
    SystemBReturnCode code = SystemBReturnCode::Error;
    if (count == dataLength)
    {
        code = memoryExtRange(address, count, SystemBMemoryAccess::Write);
    }

    // the host is asked last, for a write of a range that it allowed
    if (WRITE_GUARD && (code == SystemBReturnCode::Success) && !writeAllowed())
    {
        code = SystemBReturnCode::AccessDenied; // nothing is written
    }

    // the host allowed the whole range, so a write that fails has a fault of the memory itself; the verify mode has no
    // influence on the service (3.4.9.2)
    if ((code == SystemBReturnCode::Success) && !host.writeMemory(address, apdu + MEMORY_EXT_DATA_OFFSET, count))
    {
        code = SystemBReturnCode::MemoryError;
    }

    // the response has the Return Code and the address of the request, E_SUCCESS without the CRC (Figure 71)
    apduSetApciCommand(response, APCI_MEMORY_EXT_WRITE_RESPONSE_PDU, 0);
    response[MEMORY_EXT_RETURN_CODE_OFFSET] = static_cast<uint8_t>(code);
    std::copy_n(apdu + MEMORY_EXT_ADDRESS_OFFSET, MEMORY_EXT_ADDRESS_LENGTH, response + MEMORY_EXT_ADDRESS_OFFSET);
    responseLength = MEMORY_EXT_RESPONSE_LENGTH;
    return SystemBServiceResult::Response;
}

#endif /* SBLIB_SYSTEMB_EXTENDED_SERVICES */
/** @}*/
