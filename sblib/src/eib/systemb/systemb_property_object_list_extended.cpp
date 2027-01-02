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
 * @file   systemb_property_object_list_extended.cpp
 * @author Selfbus
 * @bug No known bugs.
 ******************************************************************************/

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

// The part of the PropertyObjectList that the extended property services need (CMake option
// SBLIB_SYSTEMB_EXTENDED_SERVICES): the object by its type and instance and the Return Code of a request (KNX
// 03_03_07 v02.01.01 3.4.5.5, Figure 55); reading, writing and the description are left to the functions of
// property_object_list.cpp. It lives in a file of its own, and not in property_object_list.cpp, so that the library
// without the option stays as it was.
//
// The file is in the source list of every build, the IDE projects compile every file of the folder; without the
// option it is empty.

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES

#include "sblib/eib/systemb/property_object_list.h"

namespace
{
    /// PID_OBJECT_TYPE has one element (the list answers it, see property_object_list.cpp)
    constexpr uint16_t OBJECT_TYPE_ELEMENTS = 1;
    /// The elements are numbered from 1, the element 0 holds the current number of elements (3.4.4.1)
    constexpr uint16_t COUNT_ELEMENT = 0;
    /// The first element of a property, the one that a PDT_CONTROL property has
    constexpr uint16_t FIRST_ELEMENT = 1;
    /// The number of elements that the element 0 is addressed with
    constexpr uint8_t SINGLE_ELEMENT = 1;
    /// The element 0 has 2 octets (3.4.5.1: "2 octet value")
    constexpr uint8_t COUNT_ELEMENT_SIZE = 2;
    /// Largest property id that PropertyID holds, the 12 bit id of a request can be larger (3.4.5)
    constexpr uint16_t PID_MAX = 0xFF;
    /// Largest property index that descriptionRead() takes, the 12 bit index of a request can be larger (3.4.3.2)
    constexpr uint16_t INDEX_MAX = 0xFF;
    /// A write to a PDT_CONTROL property holds the 10 octets of a load event (KNX 03_05_01 v01.10.01 4.2.5)
    constexpr uint8_t CONTROL_WRITE_SIZE = 10;
} // namespace

bool PropertyObjectList::objectIndex(const InterfaceObjectType objectType, const uint16_t instance,
                                     uint8_t& objectIdx) const
{
    uint16_t seen = 0;
    for (uint8_t idx = 0; idx < count; idx++)
    {
        const PropertyObject* const candidate = object(idx);
        if ((candidate == nullptr) || (candidate->objectType != objectType))
        {
            continue;
        }

        seen++;
        if (seen == instance)
        {
            objectIdx = idx;
            return true;
        }
    }
    return false;
}

uint16_t PropertyObjectList::currentElementsOf(const uint8_t objectIdx, const PropertyEntry& entry) const
{
    if (entry.id == PID_OBJECT_TYPE)
    {
        return OBJECT_TYPE_ELEMENTS; // answered by the list, not by the handler
    }
    return objects[objectIdx].handler->currentElements(objectIdx, entry);
}

const PropertyEntry* PropertyObjectList::extProperty(const InterfaceObjectType objectType, const uint16_t instance,
                                                     const uint16_t propertyId, uint8_t& objectIdx) const
{
    uint8_t foundIdx = 0;
    if (!objectIndex(objectType, instance, foundIdx) || (propertyId > PID_MAX))
    {
        return nullptr;
    }

    const PropertyEntry* const entry = property(foundIdx, static_cast<PropertyID>(propertyId));
    if (entry != nullptr)
    {
        objectIdx = foundIdx;
    }
    return entry;
}

SystemBReturnCode PropertyObjectList::extLocate(const InterfaceObjectType objectType, const uint16_t instance,
                                                const uint16_t propertyId, const SystemBPropertyAccess access,
                                                uint8_t& objectIdx, PropertyID& id) const
{
    uint8_t foundIdx = 0;
    const PropertyEntry* const entry = extProperty(objectType, instance, propertyId, foundIdx);
    if (entry == nullptr)
    {
        return SystemBReturnCode::AddressVoid;
    }

    // Figure 55 names PDT_CONTROL for both accesses. Deviation: PDT_CONTROL is no type conflict for the element 1,
    // which the TSSJ reaches with both accesses: a write takes the 10 octets of a load event and is answered with
    // E_SUCCESS (4.2.1), a read answers the state (3.8.7.1, 3.8.7.4, 3.8.13.2 read PID_LOAD_STATE_CONTROL with
    // nr_of_elem 1 and start_index 1); extValueRead() and extValueWrite() refuse every other request to it as Figure
    // 55 does. A PDT_FUNCTION property is no data property for both accesses (TSSJ 4.1.11, 4.2.13, 4.3.12)
    if (entry->type == PDT_FUNCTION)
    {
        return SystemBReturnCode::DataTypeConflict;
    }
    if ((access == SystemBPropertyAccess::Write) && !entry->writable())
    {
        return SystemBReturnCode::AccessReadOnly;
    }

    objectIdx = foundIdx;
    id = entry->id;
    return SystemBReturnCode::Success;
}

SystemBReturnCode PropertyObjectList::extValueRead(const uint8_t objectIdx, const PropertyID id, const uint8_t count,
                                                   const uint16_t start, PropertyResponse& response) const
{
    const PropertyEntry* const entry = property(objectIdx, id);
    if (entry == nullptr)
    {
        return SystemBReturnCode::AddressVoid;
    }

    // PDT_CONTROL: only the state, the element 1 with nr_of_elem 1 (see extLocate()). Any other read of it is answered
    // as Figure 55 does, E_DATA_TYPE_CONFLICT, before the number of elements is looked at
    if ((entry->type == PDT_CONTROL) && ((start != FIRST_ELEMENT) || (count != SINGLE_ELEMENT)))
    {
        return SystemBReturnCode::DataTypeConflict;
    }
    if (count == 0)
    {
        return SystemBReturnCode::AddressVoid;
    }

    // Figure 55 reads "start_index + nr_of_elem <= current_nr_of_elem", which no read of the last element would
    // pass; the elements are numbered from 1 (TSSJ 4.1.1 reads the element 1 of PID_MANUFACTURER_ID, 4.1.9 the
    // element 2). The element 0 is read as one element, whatever count is (3.4.5.1)
    uint32_t elements = count;
    uint8_t elementSize = propertyTypeSize(entry->type);
    if (start == COUNT_ELEMENT)
    {
        elements = 1;
        elementSize = COUNT_ELEMENT_SIZE;
    }
    else if (start + count - 1 > currentElementsOf(objectIdx, *entry))
    {
        return SystemBReturnCode::AddressVoid;
    }

    // a type without a size (0) is left to the handler
    if (elements * elementSize > response.capacity)
    {
        return SystemBReturnCode::LengthExceedsMaxApduLength;
    }

    if (!valueRead(objectIdx, id, count, start, response))
    {
        return SystemBReturnCode::Error;
    }
    return SystemBReturnCode::Success;
}

SystemBReturnCode PropertyObjectList::extValueWrite(const uint8_t objectIdx, const PropertyID id, const uint8_t count,
                                                    const uint16_t start, const uint8_t* data, const int dataLength,
                                                    PropertyResponse& response) const
{
    const PropertyEntry* const entry = property(objectIdx, id);
    if (entry == nullptr)
    {
        return SystemBReturnCode::AddressVoid;
    }

    // PDT_CONTROL: only the element 1 with nr_of_elem 1, a load event (see extLocate(); TSSJ 4.2.1, 4.2.10 write it
    // with the start index 1 and nr_of_elem 1, no step of 4.2 or 4.3 expects another request to be served). Any other
    // write to it is E_DATA_TYPE_CONFLICT as in Figure 55, before the number of elements is looked at; the start
    // index 0 has no element of this type to write, the number of elements (2 octets) fits neither the property nor
    // TSSJ 4.2.7
    if ((entry->type == PDT_CONTROL) && ((start != FIRST_ELEMENT) || (count != SINGLE_ELEMENT)))
    {
        return SystemBReturnCode::DataTypeConflict;
    }
    if (count == 0)
    {
        return SystemBReturnCode::AddressVoid;
    }

    // the elements are numbered from 1, see extValueRead(); the element 0 can be addressed, one element of 2 octets
    PropertyHandler* const handler = objects[objectIdx].handler;
    if (start + count - 1 > handler->maxElements(objectIdx, *entry))
    {
        return SystemBReturnCode::AddressVoid;
    }

    // The element 0 is one element of 2 octets. Written with nr_of_elem above 1 it would run into the elements from
    // 1 on, which have other sizes: the data size of Figure 55 (nr_of_elem * element size, 3.4.5.5) can not be met,
    // E_DATA_TYPE_CONFLICT as for the wrong length of TSSJ 4.2.7. A_PropertyValue_Write leaves this to the handler
    if ((start == COUNT_ELEMENT) && (count != SINGLE_ELEMENT))
    {
        return SystemBReturnCode::DataTypeConflict;
    }

    uint8_t elementSize = propertyTypeSize(entry->type);
    if (start == COUNT_ELEMENT)
    {
        elementSize = COUNT_ELEMENT_SIZE;
    }
    else if (entry->type == PDT_CONTROL)
    {
        elementSize = CONTROL_WRITE_SIZE;
    }

    // a type without a size (0) is left to the handler
    if ((elementSize != 0) && (dataLength != count * elementSize))
    {
        return SystemBReturnCode::DataTypeConflict;
    }

    if (valueWrite(objectIdx, id, count, start, data, dataLength, response))
    {
        return SystemBReturnCode::Success;
    }
    return handler->writeFailure(objectIdx, *entry, count, start, data, dataLength);
}

SystemBReturnCode
PropertyHandler::writeFailure([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                              [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                              [[maybe_unused]] const uint8_t* data, [[maybe_unused]] const int dataLength)
{
    return SystemBReturnCode::DataVoid;
}

SystemBReturnCode PropertyObjectList::extFunctionLocate(const InterfaceObjectType objectType, const uint16_t instance,
                                                        const uint16_t propertyId, uint8_t& objectIdx,
                                                        PropertyID& id) const
{
    uint8_t foundIdx = 0;
    const PropertyEntry* const entry = extProperty(objectType, instance, propertyId, foundIdx);
    if (entry == nullptr)
    {
        return SystemBReturnCode::AddressVoid;
    }
    if ((entry->type != PDT_FUNCTION) && (entry->type != PDT_CONTROL))
    {
        return SystemBReturnCode::DataTypeConflict;
    }

    objectIdx = foundIdx;
    id = entry->id;
    return SystemBReturnCode::Success;
}

SystemBReturnCode PropertyObjectList::extFunction(const uint8_t objectIdx, const PropertyID id,
                                                  const SystemBFunctionAccess access, const uint8_t* data,
                                                  const int dataLength, PropertyResponse& response) const
{
    const PropertyEntry* const entry = property(objectIdx, id);
    if (entry == nullptr)
    {
        return SystemBReturnCode::AddressVoid;
    }

    response.length = 0;
    if (entry->type != PDT_CONTROL)
    {
        const SystemBReturnCode code =
                objects[objectIdx].handler->functionProperty(objectIdx, *entry, access, data, dataLength, response);
        if (response.length > response.capacity)
        {
            response.length = 0;
            return SystemBReturnCode::LengthExceedsMaxApduLength;
        }
        return code;
    }

    // PDT_CONTROL (3.4.8.4): the command has the 10 octets of a write, the state read has no data
    const bool commandData = (access == SystemBFunctionAccess::Command) && (dataLength == CONTROL_WRITE_SIZE);
    SystemBReturnCode code = SystemBReturnCode::DataVoid;
    if ((access == SystemBFunctionAccess::StateRead) && (dataLength == 0))
    {
        code = extValueRead(objectIdx, id, 1, FIRST_ELEMENT, response);
    }
    else if (commandData && entry->writable())
    {
        code = extValueWrite(objectIdx, id, 1, FIRST_ELEMENT, data, dataLength, response);
    }
    else if (commandData)
    {
        code = SystemBReturnCode::AccessReadOnly;
    }

    // a negative Return Code has no output data
    if (code != SystemBReturnCode::Success)
    {
        response.length = 0;
    }
    return code;
}

SystemBReturnCode PropertyHandler::functionProperty([[maybe_unused]] const uint8_t objectIdx,
                                                    [[maybe_unused]] const PropertyEntry& property,
                                                    [[maybe_unused]] const SystemBFunctionAccess access,
                                                    [[maybe_unused]] const uint8_t* data,
                                                    [[maybe_unused]] const int dataLength,
                                                    [[maybe_unused]] PropertyResponse& response)
{
    return SystemBReturnCode::CommandInvalid;
}

bool PropertyObjectList::extDescriptionRead(const InterfaceObjectType objectType, const uint16_t instance,
                                            const uint16_t propertyId, const uint16_t index,
                                            PropertyDescription& description) const
{
    uint8_t objectIdx = 0;
    if (!objectIndex(objectType, instance, objectIdx) || (propertyId > PID_MAX))
    {
        return false;
    }

    // the index addresses the property only if the id is 0, else it is ignored (3.4.3.2)
    uint16_t usedIndex = index;
    if (propertyId != static_cast<uint16_t>(PropertyObjectList::SELECT_BY_INDEX))
    {
        usedIndex = 0;
    }
    if (usedIndex > INDEX_MAX)
    {
        return false;
    }
    const auto propertyIndex = static_cast<uint8_t>(usedIndex);
    if (!descriptionRead(objectIdx, static_cast<PropertyID>(propertyId), propertyIndex, description))
    {
        return false;
    }
    describeFunctionAsOneElement(description, true);
    return true;
}

#endif /* SBLIB_SYSTEMB_EXTENDED_SERVICES */
/** @}*/
