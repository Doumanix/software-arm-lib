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
 * @file   systemb_services_extended.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

// The extended property services (KNX 03_03_07 v02.01.01 3.4.5, 3.4.3.2 and 3.4.8) have a source file of their own,
// built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES: they address the object by its type and instance and
// the property by a 12 bit id.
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
    // PDU size from the TPCI octet on, a shorter request is ignored (KNX 03_03_07 v02.01.01): A_PropertyExtValue_Read
    // 3.4.5.1 Figure 49; the writes (3.4.5.2 Figure 51, 3.4.5.3 Figure 53) without their data
    constexpr uint8_t PROPERTY_EXT_VALUE_PDU_SIZE = PROPERTY_EXT_START_INDEX_LOW_OFFSET + 1;

    // A_PropertyExtDescription_Read has 9 octets from the TPCI octet on (3.4.3.2 Figure 44); its response of the type 0
    // (Figure 45) has the octets up to the access octet
    constexpr uint8_t PROPERTY_EXT_DESCRIPTION_READ_PDU_SIZE = PROPERTY_EXT_DESCRIPTION_INDEX_LOW_OFFSET + 1;
    constexpr uint8_t PROPERTY_EXT_DESCRIPTION_RESPONSE_LENGTH =
            PROPERTY_EXT_DESCRIPTION_ACCESS_OFFSET + 1 - TPCI_OCTET_COUNT;
    // an APDU that is too short for it can not be answered, the CMake option stops the build for it as well
    static_assert(SBLIB_MAX_APDU_LENGTH >= PROPERTY_EXT_DESCRIPTION_RESPONSE_LENGTH,
                  "SBLIB_SYSTEMB_EXTENDED_SERVICES needs SBLIB_MAX_APDU_LENGTH of at least 16 for the description");

    /// A_PropertyExtValue_Response without data: the data are the last octets of the APDU (3.4.5.1)
    constexpr uint8_t PROPERTY_EXT_VALUE_RESPONSE_LENGTH = PROPERTY_EXT_DATA_OFFSET - TPCI_OCTET_COUNT;
    /// The largest value that the device reads back for a write: the data of the request cannot be longer
    constexpr uint8_t PROPERTY_EXT_VALUE_CAPACITY = SBLIB_MAX_APDU_LENGTH - PROPERTY_EXT_VALUE_RESPONSE_LENGTH;
    /// A negative response has one octet of data, the Return Code (3.4.5.1 Error and exception handling)
    constexpr uint8_t PROPERTY_EXT_RETURN_CODE_LENGTH = 1;
    /// A_PropertyExtValue_WriteConRes: the Return Code is the octet behind the start index (3.4.5.2 Figure 52)
    constexpr uint8_t PROPERTY_EXT_WRITE_RESPONSE_LENGTH = PROPERTY_EXT_DATA_OFFSET + 1 - TPCI_OCTET_COUNT;

    // The function property services: a request has the octets up to the property id and no input data at least
    // (3.4.8.1 Figure 62, 3.4.8.2 Figure 63), the response the Return Code in front of the output data (Figure 64)
    constexpr uint8_t FUNCTION_PROPERTY_EXT_PDU_SIZE = FUNCTION_PROPERTY_EXT_INPUT_OFFSET;

    // The same for the old services (3.4.7.1, 3.4.7.2 Figures 59 and 60, 3.4.7.3, Figure 61); a response without a hit
    // ends behind the property id
    constexpr uint8_t FUNCTION_PROPERTY_PDU_SIZE = FUNCTION_PROPERTY_INPUT_OFFSET;
    constexpr uint8_t FUNCTION_PROPERTY_NO_HIT_LENGTH = FUNCTION_PROPERTY_RETURN_CODE_OFFSET - TPCI_OCTET_COUNT;
} // namespace

SystemBServiceResult SystemBServices::extendedService(const ApciCommand apciCmd, const uint8_t* apdu,
                                                      const uint8_t apduLength, uint8_t* response,
                                                      uint8_t& responseLength)
{
    switch (apciCmd)
    {
        case APCI_PROPERTY_EXT_VALUE_READ_PDU:
            return propertyExtValueRead(apdu, apduLength, response, responseLength);

        case APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU:
        case APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU:
            return propertyExtValueWrite(apciCmd, apdu, apduLength, response, responseLength);

        case APCI_PROPERTY_EXT_VALUE_INFO_REPORT_PDU:
            // the device is no consumer of the property (3.4.5.4: "ignores the data"), there is no response
            return SystemBServiceResult::NoResponse;

        case APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU:
            return propertyExtDescription(apdu, apduLength, response, responseLength);

        case APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU:
            return functionPropertyExt(SystemBFunctionAccess::Command, apdu, apduLength, response, responseLength);

        case APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU:
            return functionPropertyExt(SystemBFunctionAccess::StateRead, apdu, apduLength, response, responseLength);

        case APCI_FUNCTIONPROPERTY_COMMAND_PDU:
            return functionProperty(SystemBFunctionAccess::Command, apdu, apduLength, response, responseLength);

        case APCI_FUNCTIONPROPERTY_STATE_READ_PDU:
            return functionProperty(SystemBFunctionAccess::StateRead, apdu, apduLength, response, responseLength);

        default:
            return SystemBServiceResult::NotHandled;
    }
}

SystemBServiceResult SystemBServices::propertyExtValueRead(const uint8_t* apdu, const uint8_t apduLength,
                                                           uint8_t* response, uint8_t& responseLength)
{
    if (tooShort(apduLength, PROPERTY_EXT_VALUE_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const auto count = apdu[PROPERTY_EXT_NR_OF_ELEM_OFFSET];
    const uint16_t start = bigEndian16(apdu + PROPERTY_EXT_START_INDEX_HIGH_OFFSET);

    apduSetApciCommand(response, APCI_PROPERTY_EXT_VALUE_RESPONSE_PDU, 0);
    std::copy_n(apdu + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET, PROPERTY_EXT_ADDRESS_LENGTH,
                response + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET);
    PropertyResponse value{response + PROPERTY_EXT_DATA_OFFSET, responseRoom(PROPERTY_EXT_VALUE_RESPONSE_LENGTH), 0,
                           count};

    uint8_t objectIdx = 0;
    PropertyID id = PropertyObjectList::SELECT_BY_INDEX;
    const auto objectType = static_cast<InterfaceObjectType>(apduExtObjectType(apdu));
    SystemBReturnCode code = objects.extLocate(objectType, apduExtInstance(apdu), apduExtPropertyId(apdu),
                                               SystemBPropertyAccess::Read, objectIdx, id);
    // the access level of the property is not checked, as in the old services
    if (code == SystemBReturnCode::Success)
    {
        code = objects.extValueRead(objectIdx, id, count, start, value);
    }

    // a failed service answers nr_of_elem 0 with the start index unchanged and the Return Code as data
    if (code != SystemBReturnCode::Success)
    {
        value.count = 0;
        value.length = PROPERTY_EXT_RETURN_CODE_LENGTH;
        response[PROPERTY_EXT_DATA_OFFSET] = static_cast<uint8_t>(code);
    }
    response[PROPERTY_EXT_NR_OF_ELEM_OFFSET] = value.count;
    response[PROPERTY_EXT_START_INDEX_HIGH_OFFSET] = apdu[PROPERTY_EXT_START_INDEX_HIGH_OFFSET];
    response[PROPERTY_EXT_START_INDEX_LOW_OFFSET] = apdu[PROPERTY_EXT_START_INDEX_LOW_OFFSET];
    responseLength = static_cast<uint8_t>(PROPERTY_EXT_VALUE_RESPONSE_LENGTH + value.length);
    return SystemBServiceResult::Response;
}

SystemBReturnCode SystemBServices::propertyExtWrite(const uint8_t* apdu, const uint8_t apduLength,
                                                    PropertyResponse& value)
{
    const auto objectType = static_cast<InterfaceObjectType>(apduExtObjectType(apdu));
    uint8_t objectIdx = 0;
    PropertyID id = PropertyObjectList::SELECT_BY_INDEX;
    SystemBReturnCode code = objects.extLocate(objectType, apduExtInstance(apdu), apduExtPropertyId(apdu),
                                               SystemBPropertyAccess::Write, objectIdx, id);
    // the access level of the property is not checked, as in the old services
    if (code != SystemBReturnCode::Success)
    {
        return code;
    }

    // the host is asked last, for a write that would be done: the property exists and is write enabled
    if (WRITE_GUARD && propertyWriteRefused(objectIdx, id))
    {
        return SystemBReturnCode::AccessDenied;
    }

    // the data follow the start index, the request may have none (then dataLength is 0)
    const auto dataLength = static_cast<int>(apduLength + TPCI_OCTET_COUNT - PROPERTY_EXT_DATA_OFFSET);
    code = objects.extValueWrite(objectIdx, id, value.count, bigEndian16(apdu + PROPERTY_EXT_START_INDEX_HIGH_OFFSET),
                                 apdu + PROPERTY_EXT_DATA_OFFSET, dataLength, value);
    // like A_PropertyValue_Write (propertyValue()): a written PID_MAX_RETRY_COUNT of the device object goes to the host
    if ((code == SystemBReturnCode::Success) && (objectIdx == DEVICE_OBJECT_IDX) && (id == PID_MAX_RETRY_COUNT))
    {
        setMaxRetry();
    }
    return code;
}

SystemBServiceResult SystemBServices::propertyExtValueWrite(const ApciCommand apciCmd, const uint8_t* apdu,
                                                            const uint8_t apduLength, uint8_t* response,
                                                            uint8_t& responseLength)
{
    if (tooShort(apduLength, PROPERTY_EXT_VALUE_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    // The handler reads the value back, but the response of a write holds only the Return Code. The value goes into the
    // response buffer, of the unconfirmed write too.
    PropertyResponse value{response + PROPERTY_EXT_DATA_OFFSET, PROPERTY_EXT_VALUE_CAPACITY, 0,
                           apdu[PROPERTY_EXT_NR_OF_ELEM_OFFSET]};
    const SystemBReturnCode code = propertyExtWrite(apdu, apduLength, value);
    if (apciCmd == APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU)
    {
        return SystemBServiceResult::NoResponse; // a request with a fault is ignored (3.4.5.3)
    }

    // a failed service answers nr_of_elem 0 with the start index unchanged and the Return Code (3.4.5.2)
    uint8_t answeredElements = 0;
    if (code == SystemBReturnCode::Success)
    {
        answeredElements = value.count;
    }
    apduSetApciCommand(response, APCI_PROPERTY_EXT_VALUE_WRITE_CON_RES_PDU, 0);
    std::copy_n(apdu + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET, PROPERTY_EXT_ADDRESS_LENGTH,
                response + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET);
    response[PROPERTY_EXT_NR_OF_ELEM_OFFSET] = answeredElements;
    response[PROPERTY_EXT_START_INDEX_HIGH_OFFSET] = apdu[PROPERTY_EXT_START_INDEX_HIGH_OFFSET];
    response[PROPERTY_EXT_START_INDEX_LOW_OFFSET] = apdu[PROPERTY_EXT_START_INDEX_LOW_OFFSET];
    response[PROPERTY_EXT_DATA_OFFSET] = static_cast<uint8_t>(code);
    responseLength = PROPERTY_EXT_WRITE_RESPONSE_LENGTH;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::propertyExtDescription(const uint8_t* apdu, const uint8_t apduLength,
                                                             uint8_t* response, uint8_t& responseLength)
{
    if (tooShort(apduLength, PROPERTY_EXT_DESCRIPTION_READ_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const auto objectType = static_cast<InterfaceObjectType>(apduExtObjectType(apdu));
    PropertyDescription description{};
    const bool found = objects.extDescriptionRead(objectType, apduExtInstance(apdu), apduExtPropertyId(apdu),
                                                  apduExtDescriptionIndex(apdu), description);

    // The octets that stay 0 are the description type (only the type 0 exists, a request for another type is answered
    // with it, 3.4.3.2), both DPT fields (the spec sets them to 0 if no DPT is available, the property table has
    // none) and, for a property that is not there, everything behind the property index (3.4.3.2 Error and exception
    // handling)
    std::fill_n(response, PROPERTY_EXT_DESCRIPTION_RESPONSE_LENGTH + TPCI_OCTET_COUNT, 0);
    apduSetApciCommand(response, APCI_PROPERTY_EXT_DESCRIPTION_RESPONSE_PDU, 0);
    std::copy_n(apdu + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET, PROPERTY_EXT_ADDRESS_LENGTH,
                response + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET);
    response[PROPERTY_EXT_DESCRIPTION_TYPE_INDEX_OFFSET] =
            apdu[PROPERTY_EXT_DESCRIPTION_TYPE_INDEX_OFFSET] & PROPERTY_EXT_DESCRIPTION_INDEX_HIGH_Msk;
    response[PROPERTY_EXT_DESCRIPTION_INDEX_LOW_OFFSET] = apdu[PROPERTY_EXT_DESCRIPTION_INDEX_LOW_OFFSET];
    responseLength = PROPERTY_EXT_DESCRIPTION_RESPONSE_LENGTH;
    if (!found)
    {
        return SystemBServiceResult::Response;
    }

    // the property id and the correct property index also for a request by the other one (3.4.3.2): both are below 256
    response[PROPERTY_EXT_INSTANCE_LOW_ID_HIGH_OFFSET] &= static_cast<uint8_t>(~PROPERTY_EXT_ID_HIGH_Msk);
    response[PROPERTY_EXT_ID_LOW_OFFSET] = static_cast<uint8_t>(description.id);
    response[PROPERTY_EXT_DESCRIPTION_TYPE_INDEX_OFFSET] = 0;
    response[PROPERTY_EXT_DESCRIPTION_INDEX_LOW_OFFSET] = description.index;
    response[PROPERTY_EXT_DESCRIPTION_TYPE_OFFSET] = description.type;
    response[PROPERTY_EXT_DESCRIPTION_MAX_ELEM_HIGH_OFFSET] =
            static_cast<uint8_t>(description.maxElements >> BITS_PER_OCTET);
    response[PROPERTY_EXT_DESCRIPTION_MAX_ELEM_LOW_OFFSET] = static_cast<uint8_t>(description.maxElements);
    response[PROPERTY_EXT_DESCRIPTION_ACCESS_OFFSET] = description.access;
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::functionPropertyExt(const SystemBFunctionAccess access, const uint8_t* apdu,
                                                          const uint8_t apduLength, uint8_t* response,
                                                          uint8_t& responseLength)
{
    if (tooShort(apduLength, FUNCTION_PROPERTY_EXT_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    apduSetApciCommand(response, APCI_FUNCTION_PROPERTY_EXT_STATE_RESPONSE_PDU, 0);
    std::copy_n(apdu + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET, PROPERTY_EXT_ADDRESS_LENGTH,
                response + PROPERTY_EXT_OBJECT_TYPE_HIGH_OFFSET);

    uint8_t objectIdx = 0;
    PropertyID id = PropertyObjectList::SELECT_BY_INDEX;
    const auto objectType = static_cast<InterfaceObjectType>(apduExtObjectType(apdu));
    const auto instance = apduExtInstance(apdu);
    SystemBReturnCode code = objects.extFunctionLocate(objectType, instance, apduExtPropertyId(apdu), objectIdx, id);
    // the access level of the property is not checked, as in the old services
    // the host is asked last, for a command that would call the function: found and a function
    if (WRITE_GUARD && (code == SystemBReturnCode::Success) && functionRefused(access))
    {
        code = SystemBReturnCode::AccessDenied;
    }
    const auto inputLength = static_cast<int>(apduLength + TPCI_OCTET_COUNT - FUNCTION_PROPERTY_EXT_INPUT_OFFSET);
    responseLength = functionOutput(code, access, objectIdx, id, apdu + FUNCTION_PROPERTY_EXT_INPUT_OFFSET, inputLength,
                                    response, FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET);
    return SystemBServiceResult::Response;
}

SystemBServiceResult SystemBServices::functionProperty(const SystemBFunctionAccess access, const uint8_t* apdu,
                                                       const uint8_t apduLength, uint8_t* response,
                                                       uint8_t& responseLength)
{
    if (tooShort(apduLength, FUNCTION_PROPERTY_PDU_SIZE))
    {
        return SystemBServiceResult::NoResponse;
    }

    const uint8_t objectIdx = apdu[PROPERTY_OBJECT_INDEX_OFFSET];
    const auto id = static_cast<PropertyID>(apdu[PROPERTY_ID_OFFSET]);
    apduSetApciCommand(response, APCI_FUNCTIONPROPERTY_STATE_RESPONSE_PDU, 0);
    response[PROPERTY_OBJECT_INDEX_OFFSET] = objectIdx;
    response[PROPERTY_ID_OFFSET] = apdu[PROPERTY_ID_OFFSET];

    // An object or a property that is not there, or one that is no function, has no Return Code (3.4.7.3).
    if (!objects.isFunctionProperty(objectIdx, id))
    {
        responseLength = FUNCTION_PROPERTY_NO_HIT_LENGTH;
        return SystemBServiceResult::Response;
    }

    // the host is asked last, for a command that would call the function
    SystemBReturnCode code = SystemBReturnCode::Success;
    if (WRITE_GUARD && functionRefused(access))
    {
        code = SystemBReturnCode::AccessDenied;
    }

    const auto inputLength = static_cast<int>(apduLength + TPCI_OCTET_COUNT - FUNCTION_PROPERTY_INPUT_OFFSET);
    responseLength = functionOutput(code, access, objectIdx, id, apdu + FUNCTION_PROPERTY_INPUT_OFFSET, inputLength,
                                    response, FUNCTION_PROPERTY_RETURN_CODE_OFFSET);
    return SystemBServiceResult::Response;
}

uint8_t SystemBServices::functionOutput(SystemBReturnCode located, const SystemBFunctionAccess access,
                                        const uint8_t objectIdx, const PropertyID id, const uint8_t* input,
                                        const int inputLength, uint8_t* response, const uint8_t returnCodeOffset)
{
    const auto fixedLength = static_cast<uint8_t>(returnCodeOffset + 1 - TPCI_OCTET_COUNT);
    PropertyResponse output{response + returnCodeOffset + 1, responseRoom(fixedLength), 0, 0};
    if (located == SystemBReturnCode::Success)
    {
        located = objects.extFunction(objectIdx, id, access, input, inputLength, output);
    }

    // a request that fails has no output data; the function answers its own Return Code with data (3.4.8.3)
    response[returnCodeOffset] = static_cast<uint8_t>(located);
    return static_cast<uint8_t>(fixedLength + output.length);
}

#endif /* SBLIB_SYSTEMB_EXTENDED_SERVICES */
/** @}*/
