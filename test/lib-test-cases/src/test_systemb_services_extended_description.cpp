/*
 * Tests of SystemBServices: A_PropertyExtDescription_Read (KNX 03_03_07 v02.01.01 3.4.3.2) with the cases of
 * 08_TSSJ v1.11 4.5. The requests and responses are APDUs from the TPCI octet on, as in the telegrams of the TSSJ.
 * Built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    // The index and the access octets of the properties of the device object (KNX 06 Profiles v02.01.01 A.2.3, the
    // order of SystemBProperties::DEVICE_OBJECT_PROPS): PID_DEVICE_CONTROL (0Eh) is the property 1, PID_SERIAL_NUMBER
    // (0Bh) the property 5. The serial number is read only (3/x, write level 0 as it is not write enabled), the
    // device control is writable (3/3).
    constexpr uint8_t DEVICE_CONTROL_INDEX = 1;
    constexpr uint8_t SERIAL_NUMBER_INDEX_OF_PROPERTY = 5;
    constexpr uint8_t SERIAL_NUMBER_TYPE = 0x16;  //!< the type of PID_SERIAL_NUMBER (KNX 03_05_01 v01.10.01 4.3)
    constexpr uint8_t DEVICE_CONTROL_TYPE = 0x91; //!< PDT_GENERIC_01 (11h) with the write enable flag
    constexpr uint8_t LONG_TABLE_INDEX = 5;           //!< PID_LONG_TABLE is the sixth property of the user object
    constexpr uint8_t FIRST_OCTET_BEHIND = 17;        //!< the octet behind the 17 octets of the response
    constexpr uint8_t UNTOUCHED = 0xEE;               //!< fills the response buffer before a request
} // namespace

// TSSJ 4.5.1: the description of PID_SERIAL_NUMBER by its property id: the address as requested, the property index,
// the DPT 0 (3.4.3.2: "If no DPT is available, both DPT fields shall be set to zero"), the type with the write enable
// flag, max_nr_of_elem 1 and the access octet. The response has 16 octets behind the TPCI octet.
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a property by its id", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, SERIAL_NUMBER_INDEX_OF_PROPERTY,
                                0x00, 0x00, 0x00, 0x00, SERIAL_NUMBER_TYPE, 0x00, 0x01, ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read, expected);

    const uint8_t readDeviceControl[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0x00};
    const uint8_t expectedDeviceControl[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, DEVICE_CONTROL_INDEX,
                                             0x00, 0x00, 0x00, 0x00, DEVICE_CONTROL_TYPE, 0x00, 0x01,
                                             ACCESS_RW};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readDeviceControl, expectedDeviceControl);
}

// TSSJ 4.5.2: the types 000Fh and 8000h are not there; everything behind the address is 0, the property index is the
// one of the request
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of an object type that is not there",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t readLow[] = {0x01, 0xD2, 0x00, 0x0F, 0x00, 0x10, 0x0B, 0x00, 0x00};
    const uint8_t zeroLow[] = {0x01, 0xD3, 0x00, 0x0F, 0x00, 0x10, 0x0B, 0x00, 0x00, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readLow, zeroLow);

    const uint8_t readHigh[] = {0x01, 0xD2, 0x80, 0x00, 0x00, 0x10, 0x0B, 0x00, 0x00};
    const uint8_t zeroHigh[] = {0x01, 0xD3, 0x80, 0x00, 0x00, 0x10, 0x0B, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readHigh, zeroHigh);
}

// TSSJ 4.5.3: the instances 0000h, 0002h and 0800h of the device object are not there
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of an object instance that is not there",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read0[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x00, 0x0B, 0x00, 0x00};
    const uint8_t zero0[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x00,
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read0, zero0);

    const uint8_t read2[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x20, 0x0B, 0x00, 0x00};
    const uint8_t zero2[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x20, 0x0B, 0x00, 0x00, 0x00, 0x00,
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read2, zero2);

    const uint8_t read0800[] = {0x01, 0xD2, 0x00, 0x00, 0x80, 0x00, 0x0B, 0x00, 0x00};
    const uint8_t zero0800[] = {0x01, 0xD3, 0x00, 0x00, 0x80, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read0800, zero0800);
}

// TSSJ 4.5.4: the property id 0 selects the property by its index; the response holds the property id
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a property by its index", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t readSerial[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, SERIAL_NUMBER_INDEX_OF_PROPERTY};
    const uint8_t expectedSerial[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, SERIAL_NUMBER_INDEX_OF_PROPERTY,
                                      0x00, 0x00, 0x00, 0x00, SERIAL_NUMBER_TYPE, 0x00, 0x01, ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readSerial, expectedSerial);

    const uint8_t readControl[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, DEVICE_CONTROL_INDEX};
    const uint8_t expectedControl[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, DEVICE_CONTROL_INDEX,
                                       0x00, 0x00, 0x00, 0x00, DEVICE_CONTROL_TYPE, 0x00, 0x01, ACCESS_RW};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readControl, expectedControl);
}

// 3.4.3.2: with a property id other than 0 the property index of the request is ignored, the response holds the correct
// one
TEST_CASE("SystemBServices A_PropertyExtDescription_Read ignores the index when the id is given",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, DEVICE_CONTROL_INDEX};
    const uint8_t expected[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, SERIAL_NUMBER_INDEX_OF_PROPERTY,
                                0x00, 0x00, 0x00, 0x00, SERIAL_NUMBER_TYPE, 0x00, 0x01, ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read, expected);

    // an index that the 12 bit field reaches but no property has is ignored as well
    const uint8_t readHighIndex[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x08, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readHighIndex, expected);
}

// TSSJ 4.5.5: the property indices 00FFh and 0800h are not there; the response has the index of the request
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a property index that is not there",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read00FF[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0xFF};
    const uint8_t zero00FF[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0xFF, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read00FF, zero00FF);

    // 0800h: the index must not be cut to its low octet 00h, which is PID_OBJECT_TYPE (the property 0)
    const uint8_t read0800[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x00, 0x08, 0x00};
    const uint8_t zero0800[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x00, 0x08, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read0800, zero0800);

    // 0100h is the low octet 00h of the index too
    const uint8_t read0100[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x00, 0x01, 0x00};
    const uint8_t zero0100[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x00, 0x01, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read0100, zero0100);
}

// TSSJ 4.5.6: a Property Description Type other than 0 (here Fh) is answered with the type 0
TEST_CASE("SystemBServices A_PropertyExtDescription_Read with a description type other than 0",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0B, 0xF0, 0x00};
    const uint8_t expected[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, SERIAL_NUMBER_INDEX_OF_PROPERTY,
                                0x00, 0x00, 0x00, 0x00, SERIAL_NUMBER_TYPE, 0x00, 0x01, ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read, expected);

    // the property index as well, with the type in its octet
    const uint8_t readByIndex[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x00, 0xF0, SERIAL_NUMBER_INDEX_OF_PROPERTY};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, readByIndex, expected);
}

// TSSJ 4.5.7: the property ids 00FFh and 0800h are not in the device object; 010Bh must not be taken for
// PID_SERIAL_NUMBER (0Bh), the id has 12 bit
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a property id that is not there",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read00FF[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0xFF, 0x00, 0x00};
    const uint8_t zero00FF[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x10, 0xFF, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read00FF, zero00FF);

    const uint8_t read0800[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00};
    const uint8_t zero0800[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read0800, zero0800);

    const uint8_t read010B[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x11, 0x0B, 0x00, 0x00};
    const uint8_t zero010B[] = {0x01, 0xD3, 0x00, 0x00, 0x00, 0x11, 0x0B, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read010B, zero010B);
}

// the description of a property of a user object: PID_TABLE has 255 elements, max_nr_of_elem 00FFh
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a property of a user object", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD2, 0xC3, 0x51, 0x00, 0x20, 0x17, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD3, 0xC3, 0x51, 0x00, 0x20, 0x17, 0x00, 0x01, 0x00, 0x00,
                                0x00, 0x00, static_cast<uint8_t>(PDT_UNSIGNED_CHAR), 0x00, 0xFF, ACCESS_RO};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read, expected);
}

// max_nr_of_elem has 16 bit in this service (3.4.3.2 Figure 45): PID_LONG_TABLE has 300 elements, 012Ch, a writable
// property with the write enable flag
TEST_CASE("SystemBServices A_PropertyExtDescription_Read of a property with more than 255 elements",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD2, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD3, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x00, LONG_TABLE_INDEX,
                                0x00, 0x00, 0x00, 0x00, WRITE_ENABLE | static_cast<uint8_t>(PDT_UNSIGNED_CHAR), 0x01,
                                0x2C, ACCESS_RW};
    f.exchange(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read, expected);
}

// 3.4.3.2 Figure 44: the request has 9 octets from the TPCI octet on, a shorter one is ignored; the response has 17
// octets, no octet behind it is written
TEST_CASE("SystemBServices A_PropertyExtDescription_Read ignores a request that is too short and sizes its response",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t tooShort[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00};
    CHECK(f.request(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, tooShort, lengthOf(sizeof(tooShort))) ==
          SystemBServiceResult::NoResponse);

    memset(f.response, UNTOUCHED, sizeof(f.response));
    const uint8_t read[] = {0x01, 0xD2, 0x00, 0x00, 0x00, 0x10, 0x0B, 0x00, 0x00};
    REQUIRE(f.request(APCI_PROPERTY_EXT_DESCRIPTION_READ_PDU, read, lengthOf(sizeof(read))) ==
            SystemBServiceResult::Response);
    CHECK(f.responseLength == lengthOf(FIRST_OCTET_BEHIND));
    // the buffer of the test holds the TPCI octet and SBLIB_MAX_APDU_LENGTH octets (254): the octet behind the response
    // is still untouched
    CHECK(f.response[FIRST_OCTET_BEHIND] == UNTOUCHED);
}
