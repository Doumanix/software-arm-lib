/*
 *  properties.cpp - properties of EIB objects for all BCUs except BCU 1
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/eib/propertiesSYSTEMB.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/knx_npdu.h>

namespace
{
    constexpr int BITS_PER_OCTET = 8;

    /** The value of the A_PropertyValue_Response in @p sendBuffer (KNX 03_03_07 v02.01.01 3.4.4.1) */
    PropertyResponse valueResponse(uint8_t* sendBuffer, const int count)
    {
        return {sendBuffer + (telegramTpciIndex(sendBuffer) + PROPERTY_VALUE_OFFSET), PROPERTY_MAX_VALUE_LENGTH, 0,
                static_cast<uint8_t>(count)};
    }

    /** Takes the value of @p response into the A_PropertyValue_Response in @p sendBuffer */
    void finishValueResponse(uint8_t* sendBuffer, const int count, const PropertyResponse& response)
    {
        if (response.count != count)
        {
            uint8_t& countOctet = sendBuffer[telegramTpciIndex(sendBuffer) + PROPERTY_NR_OF_ELEM_OFFSET];
            countOctet = static_cast<uint8_t>((response.count << PROPERTY_NR_OF_ELEM_Pos) |
                                              (countOctet & PROPERTY_START_INDEX_HIGH_Msk));
        }
        telegramAddApduLength(sendBuffer, response.length);
    }
} // namespace

int PropertiesSYSTEMB::loadProperty(const int objectIdx, const uint8_t* data, const int len)
{
    return bcu->systemBProperties().loadEvent(static_cast<uint8_t>(objectIdx), data, len);
}

uint16_t PropertiesSYSTEMB::crc16(const uint8_t* ptr, const int len)
{
    return SystemBProperties::crc16(ptr, static_cast<uint32_t>(len));
}

bool PropertiesSYSTEMB::propertyDescReadTelegram(const int objectIdx, const PropertyID propertyId, const int index,
                                                 uint8_t* sendBuffer)
{
    PropertyDescription description{};
    const bool found = bcu->propertyObjects().descriptionRead(static_cast<uint8_t>(objectIdx),
                                                              static_cast<Pid>(propertyId),
                                                              static_cast<uint8_t>(index), description);
    const int tpciIndex = telegramTpciIndex(sendBuffer);
    sendBuffer[tpciIndex + PROPERTY_INDEX_OFFSET] = static_cast<uint8_t>(index);
    if (!found)
    {
        // KNX 03_03_07 v02.01.01 3.4.3.1: a property that is not there has the type 0 and max_nr_of_elem 0
        sendBuffer[tpciIndex + PROPERTY_ID_OFFSET] = propertyId;
        sendBuffer[tpciIndex + PROPERTY_TYPE_OFFSET] = 0;
        sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] = 0;
        sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET] = 0;
        sendBuffer[tpciIndex + PROPERTY_ACCESS_OFFSET] = 0;
        return false;
    }

    // the correct property_index also for a request by the property id (KNX 03_03_07 v02.01.01 3.4.3.1 p. 56)
    sendBuffer[tpciIndex + PROPERTY_INDEX_OFFSET] = description.index;
    sendBuffer[tpciIndex + PROPERTY_ID_OFFSET] = static_cast<uint8_t>(description.id);
    sendBuffer[tpciIndex + PROPERTY_TYPE_OFFSET] = description.type;
    sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] =
            static_cast<uint8_t>(description.maxElements >> BITS_PER_OCTET) & PROPERTY_MAX_NR_OF_ELEM_HIGH_Msk;
    sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET] = static_cast<uint8_t>(description.maxElements);
    sendBuffer[tpciIndex + PROPERTY_ACCESS_OFFSET] = description.access;
    return true;
}

bool PropertiesSYSTEMB::propertyValueReadTelegram(const int objectIdx, const PropertyID propertyId, const int count,
                                                  const int start, uint8_t* sendBuffer)
{
    PropertyResponse response = valueResponse(sendBuffer, count);
    if (!bcu->propertyObjects().valueRead(static_cast<uint8_t>(objectIdx), static_cast<Pid>(propertyId),
                                          static_cast<uint8_t>(count), static_cast<uint16_t>(start), response))
    {
        return false;
    }
    finishValueResponse(sendBuffer, count, response);
    return true;
}

const PropertyDef* PropertiesSYSTEMB::propertyDef(const int /* objectIdx */, const PropertyID /* propertyId */)
{
    return nullptr; // no PropertyDef tables, the properties are those of the core (SystemBProperties)
}

bool PropertiesSYSTEMB::propertyValueWriteTelegram(const int /* objectIdx */, const PropertyID /* propertyId */,
                                                   const int /* count */, const int /* start */,
                                                   uint8_t* /* sendBuffer */)
{
    return false; // without the request there is no value, see SystemBServices
}
