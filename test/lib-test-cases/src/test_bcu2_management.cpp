/**
 * Unit tests of management services of BCU2 and the masks derived from it on the emulated line:
 * A_IndividualAddressSerialNumber_Write as T_Data_Broadcast and A_PropertyDescription_Read as T_Data_Individual, with
 * requests in standard and L_Data_Extended frames. Only the public interface of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <algorithm>
#include <array>
#include <sblib/eib/bcu2.h>
#include <sblib/eib/mask0701.h>
#include <sblib/eib/mask0705.h>
#include <sblib/eib/property_types.h>
#include <sblib/eib/serial_number.h>
#include <sblib/eib/systemb.h>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    using SerialNumber = std::array<uint8_t, KNX_SERIAL_NUMBER_LENGTH>;

    constexpr uint16_t BROADCAST = 0x0000;   // destination of a broadcast, address type group
    constexpr uint16_t NEW_ADDRESS = 0x11D2; // 1.1.210

    // T_Data_Broadcast, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_BROADCAST = 0x00;

    // A_IndividualAddressSerialNumber_Write: APCI 1111011110b, the serial number in the 6 octets after the APCI, the
    // new address in the next 2 octets, then 4 reserved octets (KNX 03_03_07 v02.01.01 3.2.5, Figure 14, p. 23)
    constexpr uint8_t SERIAL_NUMBER_APCI_HIGH = 0x03;
    constexpr uint8_t SERIAL_NUMBER_WRITE = 0xDE;
    constexpr uint8_t SERIAL_NUMBER_WRITE_RESERVED_OCTETS = 4;

    // Serial number of the device under test and one that differs from it only in the last octet
    constexpr SerialNumber DEVICE_SERIAL_NUMBER = {0x00, 0x04, 0x12, 0x34, 0x56, 0x78};
    constexpr SerialNumber OTHER_SERIAL_NUMBER = {0x00, 0x04, 0x12, 0x34, 0x56, 0x79};

    /** @return The A_IndividualAddressSerialNumber_Write of the remote device with the serial number */
    Frame serialNumberWrite(const bool extended, const SerialNumber& serialNumber)
    {
        Frame tpdu = {T_DATA_BROADCAST | SERIAL_NUMBER_APCI_HIGH, SERIAL_NUMBER_WRITE};
        tpdu.insert(tpdu.end(), serialNumber.begin(), serialNumber.end());
        tpdu.push_back(HIGH_BYTE(NEW_ADDRESS));
        tpdu.push_back(lowByte(NEW_ADDRESS));
        tpdu.insert(tpdu.end(), SERIAL_NUMBER_WRITE_RESERVED_OCTETS, 0);
        return frame(extended, false, REMOTE_ADDRESS, BROADCAST, true, tpdu);
    }

    // T_Data_Individual, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;

    // A_PropertyDescription_Read: object index, property ID and property index after the APCI. The response adds
    // write_enable in bit 7 and the type in bits 0..5, max_nr_of_elem in bits 0..11 of the next two octets and the
    // access levels (KNX 03_03_07 v02.01.01 3.4.3.1, Figures 29 and 43, p. 56)
    constexpr uint8_t PROPERTY_APCI_HIGH = 0x03;
    constexpr uint8_t PROPERTY_DESCRIPTION_READ = 0xD8;
    constexpr uint8_t PROPERTY_DESCRIPTION_RESPONSE = 0xD9;
    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t BY_PROPERTY_INDEX = 0; // property ID 0: the property index addresses the property (p. 55)

    // Property indices of the device object table of PropertiesBCU2 (deviceObjectProps): PID_DEVICE_CONTROL,
    // PID_MAX_APDULENGTH and the end of the table behind it
    constexpr uint8_t DEVICE_CONTROL_INDEX = 1;
    constexpr uint8_t MAX_APDU_LENGTH_INDEX = 11;
    constexpr uint8_t TABLE_END_INDEX = 12;

    // max_nr_of_elem 1: bits 11..8 in the first octet, bits 7..0 in the second one
    constexpr uint8_t ONE_ELEMENT_HIGH = 0x00;
    constexpr uint8_t ONE_ELEMENT_LOW = 0x01;

    // Access octet of PropertiesBCU2 for writable and read-only properties: read level in bits 4..7, write level in
    // bits 0..3 (Figure 43)
    constexpr uint8_t ACCESS_WRITABLE = 0xF1;
    constexpr uint8_t ACCESS_READ_ONLY = 0x50;

    // Octet of write_enable and type of PID_DEVICE_CONTROL (writable, PDT_GENERIC_01) and PID_MAX_APDULENGTH
    // (PDT_UNSIGNED_INT); all fields 0 if the property does not exist (p. 56)
    constexpr uint8_t DEVICE_CONTROL_TYPE = PC_WRITABLE | PDT_GENERIC_01;
    constexpr uint8_t MAX_APDU_LENGTH_TYPE = PDT_UNSIGNED_INT;
    constexpr uint8_t NO_PROPERTY = 0;

    // Property indices without a property behind the end of the device object table, the first one and the largest
    // value of the 8-bit field (Figure 29)
    constexpr uint8_t BEHIND_TABLE_END_INDEX = TABLE_END_INDEX + 1;
    constexpr uint8_t LAST_PROPERTY_INDEX = 0xFF;

    // Object indices without an interface object: PropertiesBCU2 has the interface objects 0 to 5, the largest value
    // of the 8-bit field
    constexpr uint8_t FIRST_MISSING_OBJECT = 6;
    constexpr uint8_t LAST_OBJECT_INDEX = 0xFF;

    /** @return The A_PropertyDescription_Read of the property with the ID or at the index of the object */
    Frame objectDescriptionRead(const bool extended, const uint8_t objectIndex, const uint8_t propertyId,
                                const uint8_t propertyIndex)
    {
        return request(extended, true,
                       {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_DESCRIPTION_READ, objectIndex, propertyId,
                        propertyIndex});
    }

    /** @return The A_PropertyDescription_Read of the property at the index of the device object */
    Frame descriptionRead(const bool extended, const uint8_t propertyIndex)
    {
        return objectDescriptionRead(extended, DEVICE_OBJECT, BY_PROPERTY_INDEX, propertyIndex);
    }

    /** @return The A_PropertyDescription_Response of a property that does not exist, a standard frame */
    Frame missingDescriptionResponse(const uint8_t objectIndex, const uint8_t propertyId, const uint8_t propertyIndex)
    {
        return response(true, {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_DESCRIPTION_RESPONSE, objectIndex,
                               propertyId, propertyIndex, NO_PROPERTY, NO_PROPERTY, NO_PROPERTY, NO_PROPERTY});
    }

    /** @return The A_PropertyDescription_Response of the device object, a standard frame */
    Frame descriptionResponse(const uint8_t propertyId, const uint8_t propertyIndex, const uint8_t type,
                              const uint8_t elementsHigh, const uint8_t elementsLow, const uint8_t access)
    {
        return response(true, {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_DESCRIPTION_RESPONSE, DEVICE_OBJECT,
                               propertyId, propertyIndex, type, elementsHigh, elementsLow, access});
    }
} // namespace

TEMPLATE_TEST_CASE("BCU2: A_IndividualAddressSerialNumber_Write sets the address of the device with the serial number",
                   "[SBLIB][KNX][BCU2][SYSTEMB]", BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // The device identified by the serial number takes the new address (KNX 03_03_07 v02.01.01 3.2.5, p. 23 and 24)
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<TestType> t;
    std::copy(DEVICE_SERIAL_NUMBER.begin(), DEVICE_SERIAL_NUMBER.end(), t.device.userEeprom->serial());
    REQUIRE(t.device.ownAddress() == OWN_ADDRESS);

    // another serial number: the address stays
    REQUIRE(t.receive(serialNumberWrite(extended, OTHER_SERIAL_NUMBER)));
    CHECK(t.device.ownAddress() == OWN_ADDRESS);

    // the serial number of the device: it takes the new address
    REQUIRE(t.receive(serialNumberWrite(extended, DEVICE_SERIAL_NUMBER)));
    CHECK(t.device.ownAddress() == NEW_ADDRESS);
    REQUIRE(t.sentFrame().empty());
}

TEMPLATE_TEST_CASE("BCU2: A_PropertyDescription_Read addresses the property by its index",
                   "[SBLIB][KNX][BCU2][SYSTEMB]", BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // Property ID 0: the property index addresses the property, the response carries the property index of the request
    // (KNX 03_03_07 v02.01.01 3.4.3.1, p. 55 and 56)
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<TestType> t;
    REQUIRE(t.receive(descriptionRead(extended, DEVICE_CONTROL_INDEX)));
    REQUIRE(t.sentFrame() == descriptionResponse(PID_DEVICE_CONTROL, DEVICE_CONTROL_INDEX, DEVICE_CONTROL_TYPE,
                                                 ONE_ELEMENT_HIGH, ONE_ELEMENT_LOW, ACCESS_WRITABLE));

    REQUIRE(t.receive(descriptionRead(extended, MAX_APDU_LENGTH_INDEX)));
    REQUIRE(t.sentFrame() == descriptionResponse(PID_MAX_APDULENGTH, MAX_APDU_LENGTH_INDEX, MAX_APDU_LENGTH_TYPE,
                                                 ONE_ELEMENT_HIGH, ONE_ELEMENT_LOW, ACCESS_READ_ONLY));

    // no property at the index: write_enable, type, max_nr_of_elem and access 0
    REQUIRE(t.receive(descriptionRead(extended, TABLE_END_INDEX)));
    REQUIRE(t.sentFrame() == descriptionResponse(BY_PROPERTY_INDEX, TABLE_END_INDEX, NO_PROPERTY, NO_PROPERTY,
                                                 NO_PROPERTY, NO_PROPERTY));
}

TEMPLATE_TEST_CASE("BCU2: A_PropertyDescription_Read of a property or object that does not exist",
                   "[SBLIB][KNX][BCU2][SYSTEMB]", BCU2, MASK0701, MASK0705, SYSTEMB)
{
    // A missing interface object or property: the response carries object_index, property_id and property_index of
    // the request, write_enable, type, max_nr_of_elem and access are 0 (KNX 03_03_07 v02.01.01 3.4.3.1, p. 56)
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<TestType> t;
    for (const uint8_t propertyIndex: {BEHIND_TABLE_END_INDEX, LAST_PROPERTY_INDEX})
    {
        INFO("property index " << static_cast<uint32_t>(propertyIndex));
        REQUIRE(t.receive(descriptionRead(extended, propertyIndex)));
        REQUIRE(t.sentFrame() == missingDescriptionResponse(DEVICE_OBJECT, BY_PROPERTY_INDEX, propertyIndex));
    }

    for (const uint8_t objectIndex: {FIRST_MISSING_OBJECT, LAST_OBJECT_INDEX})
    {
        INFO("object index " << static_cast<uint32_t>(objectIndex));
        REQUIRE(t.receive(objectDescriptionRead(extended, objectIndex, BY_PROPERTY_INDEX, DEVICE_CONTROL_INDEX)));
        REQUIRE(t.sentFrame() == missingDescriptionResponse(objectIndex, BY_PROPERTY_INDEX, DEVICE_CONTROL_INDEX));

        REQUIRE(t.receive(objectDescriptionRead(extended, objectIndex, PID_OBJECT_TYPE, DEVICE_CONTROL_INDEX)));
        REQUIRE(t.sentFrame() == missingDescriptionResponse(objectIndex, PID_OBJECT_TYPE, DEVICE_CONTROL_INDEX));
    }
}
