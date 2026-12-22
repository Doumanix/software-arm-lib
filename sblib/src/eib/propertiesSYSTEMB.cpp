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
    constexpr int NR_OF_ELEM_Pos = 4;             //!< nr_of_elem is the upper nibble in front of the start index
    constexpr uint8_t START_INDEX_HIGH_Msk = 0x0F; //!< the lower nibble holds the upper 4 bit of the start index
    constexpr uint8_t MAX_NR_OF_ELEM_HIGH_Msk = 0x0F; //!< max_nr_of_elem has 12 bit, octet 6 holds the upper 4
    constexpr int BITS_PER_OCTET = 8;

    /** The value of the A_PropertyValue_Response in @p sendBuffer (KNX 03_03_07 3.4.4.1) */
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
            countOctet = static_cast<uint8_t>((response.count << NR_OF_ELEM_Pos) | (countOctet & START_INDEX_HIGH_Msk));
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
        // KNX 03_03_07 3.4.3.2: a property that is not there has the type 0 and max_nr_of_elem 0
        sendBuffer[tpciIndex + PROPERTY_ID_OFFSET] = propertyId;
        sendBuffer[tpciIndex + PROPERTY_TYPE_OFFSET] = 0;
        sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] = 0;
        sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_LOW_OFFSET] = 0;
        sendBuffer[tpciIndex + PROPERTY_ACCESS_OFFSET] = 0;
        return false;
    }

    sendBuffer[tpciIndex + PROPERTY_ID_OFFSET] = static_cast<uint8_t>(description.id);
    sendBuffer[tpciIndex + PROPERTY_TYPE_OFFSET] = description.type;
    sendBuffer[tpciIndex + PROPERTY_MAX_NR_OF_ELEM_HIGH_OFFSET] =
            static_cast<uint8_t>(description.maxElements >> BITS_PER_OCTET) & MAX_NR_OF_ELEM_HIGH_Msk;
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

void PropertiesSYSTEMB::setWriteRequest(const uint8_t* telegram, const int telegramLength)
{
    if (telegram == nullptr)
    {
        writeData = nullptr;
        writeDataLength = 0;
        return;
    }

    // A_PropertyValue_Write has the TPCI in octet 6 of a standard and in octet 7 of an extended frame, the value
    // follows the start index; the length includes the checksum behind the value
    const int dataIndex = telegramTpciIndex(telegram) + PROPERTY_VALUE_OFFSET;
    writeData = telegram + dataIndex;
    writeDataLength = telegramLength - (dataIndex + 1);
}

bool PropertiesSYSTEMB::propertyValueWriteTelegram(const int objectIdx, const PropertyID propertyId, const int count,
                                                   const int start, uint8_t* sendBuffer)
{
    PropertyResponse response = valueResponse(sendBuffer, count);
    if (!bcu->propertyObjects().valueWrite(static_cast<uint8_t>(objectIdx), static_cast<Pid>(propertyId),
                                           static_cast<uint8_t>(count), static_cast<uint16_t>(start), writeData,
                                           writeDataLength, response))
    {
        return false;
    }

    // a value in the user EEPROM marks it as modified; a load event is stored by BCU2::storeLoadState()
    const PropertyDef* def = propertyDef(objectIdx, propertyId);
    if ((def != nullptr) && def->isEepromPointer() && (def->type() != PDT_CONTROL))
    {
        bcu->userEeprom->modified(true);
    }
    finishValueResponse(sendBuffer, count, response);
    return true;
}
