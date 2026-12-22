/**
 * Unit tests of the application layer services of BCU2 with requests in standard and L_Data_Extended frames on the
 * emulated line: A_PropertyValue_Read and A_PropertyValue_Write as T_Data_Individual. The responses are standard
 * frames. Only the public interface of the BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <sblib/eib/bcu2.h>
#include <sblib/eib/property_types.h>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    // T_Data_Individual, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;

    // A_PropertyValue_Read and A_PropertyValue_Response: object index, property ID, number of elements in bits 4..7
    // and start index in bits 0..11 of the next two octets, then the data
    // (KNX 03_03_07 v02.01.01 3.4.4.1, Figure 46, p. 63)
    constexpr uint8_t PROPERTY_APCI_HIGH = 0x03;
    constexpr uint8_t PROPERTY_VALUE_READ = 0xD5;
    constexpr uint8_t PROPERTY_VALUE_RESPONSE = 0xD6;
    constexpr uint8_t PROPERTY_VALUE_WRITE = 0xD7; // A_PropertyValue_Write (3.4.4.2, Figure 48, p. 66)
    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t ONE_ELEMENT_HIGH = 0x10;
    constexpr uint8_t START_INDEX_1 = 0x01;
} // namespace

TEST_CASE("BCU2: A_PropertyValue_Read in a standard and an extended frame", "[SBLIB][KNX][BCU2]")
{
    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU2> t;
    // PID_MANUFACTURER_ID of the device object, 2 octets: the manufacturer given to begin()
    const Frame read = request(extended, true,
                               {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_VALUE_READ, DEVICE_OBJECT,
                                PID_MANUFACTURER_ID, ONE_ELEMENT_HIGH, START_INDEX_1});
    REQUIRE(t.receive(read));
    REQUIRE(t.sentFrame() == response(true, {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, PROPERTY_VALUE_RESPONSE,
                                             DEVICE_OBJECT, PID_MANUFACTURER_ID, ONE_ELEMENT_HIGH, START_INDEX_1,
                                             HIGH_BYTE(MANUFACTURER), lowByte(MANUFACTURER)}));
}

TEST_CASE("BCU2: A_PropertyValue_Write in a standard and an extended frame", "[SBLIB][KNX][BCU2]")
{
    // PID_HARDWARE_TYPE of the device object, writable, 6 octets: an APDU of 11 octets, as extended frame 20 octets,
    // it fits every telegram buffer. The response carries the written value (propertiesBCU2.cpp,
    // PropertiesBCU2::propertyValueWriteTelegram()).
    const Frame value = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB};

    const bool extended = GENERATE(false, true);
    INFO("extended " << extended);

    BcuOnLine<BCU2> t;
    Frame header = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH,
                    PROPERTY_VALUE_WRITE,
                    DEVICE_OBJECT,
                    PID_HARDWARE_TYPE,
                    ONE_ELEMENT_HIGH,
                    START_INDEX_1};
    Frame write = header;
    write.insert(write.end(), value.begin(), value.end());
    REQUIRE(t.receive(request(extended, true, write)));

    Frame answer = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH,
                    PROPERTY_VALUE_RESPONSE,
                    DEVICE_OBJECT,
                    PID_HARDWARE_TYPE,
                    ONE_ELEMENT_HIGH,
                    START_INDEX_1};
    answer.insert(answer.end(), value.begin(), value.end());
    REQUIRE(t.sentFrame() == response(true, answer));
}
