/*
 * Tests of SystemBServices: A_PropertyExtValue_Read (KNX 03_03_07 v02.01.01 3.4.5.1) with the cases of 08_TSSJ v1.11
 * 4.1. The requests and responses are APDUs from the TPCI octet on, as in the telegrams of the TSSJ. Built with the
 * CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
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
    constexpr uint8_t MANUFACTURER_HIGH = 0x00; //!< PID_MANUFACTURER_ID of the test, 2 octets, the high one first
    constexpr uint8_t MANUFACTURER_LOW = 0x4C;
    constexpr uint8_t DATA_AT = 10;               //!< first data octet of a response (octet 16 of the spec)

    /** The test sets the manufacturer id, TSSJ 4.1.1 reads "the default value" */
    void setManufacturerId(ExtendedFixture& f)
    {
        const uint8_t manufacturer[] = {MANUFACTURER_HIGH, MANUFACTURER_LOW};
        REQUIRE(f.store.write(START + MANUFACTURER_ID_OFFSET, manufacturer, sizeof(manufacturer)));
    }
} // namespace

// TSSJ 4.1.1: PID_MANUFACTURER_ID (000Ch) of the device object (type 0, instance 1), one element, start index 1
TEST_CASE("SystemBServices A_PropertyExtValue_Read of an existing interface object", "[systemb][services][ext]")
{
    ExtendedFixture f;
    setManufacturerId(f);

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x01, 0x00, 0x01,
                                MANUFACTURER_HIGH, MANUFACTURER_LOW};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// TSSJ 4.1.2: the types 000Fh and 8000h are not there, the response has nr_of_elem 0 and E_ADDRESS_VOID (FDh)
TEST_CASE("SystemBServices A_PropertyExtValue_Read of an object type that is not there", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t readLow[] = {0x01, 0xCC, 0x00, 0x0F, 0x00, 0x10, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t voidLow[] = {0x01, 0xCD, 0x00, 0x0F, 0x00, 0x10, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, readLow, voidLow);

    const uint8_t readHigh[] = {0x01, 0xCC, 0x80, 0x00, 0x00, 0x10, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t voidHigh[] = {0x01, 0xCD, 0x80, 0x00, 0x00, 0x10, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, readHigh, voidHigh);
}

// TSSJ 4.1.3: the instances 0000h, 0002h and 0800h of the device object are not there (the 12 bit instance holds
// the octet 10 and the upper nibble of the octet 11, the property id the lower nibble of the octet 11 and the octet 12)
TEST_CASE("SystemBServices A_PropertyExtValue_Read of an object instance that is not there", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read0[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t void0[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read0, void0);

    const uint8_t read2[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x20, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t void2[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x20, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read2, void2);

    const uint8_t read0800[] = {0x01, 0xCC, 0x00, 0x00, 0x80, 0x00, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t void0800[] = {0x01, 0xCD, 0x00, 0x00, 0x80, 0x00, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read0800, void0800);
}

// TSSJ 4.1.4: the property ids 0003h and 0800h are not in the device object. PID 010Ch (the id 0Ch is
// PID_MANUFACTURER_ID) must not be taken for 0Ch: the id has 12 bit, the property id of the core has 8
TEST_CASE("SystemBServices A_PropertyExtValue_Read of a property that is not there", "[systemb][services][ext]")
{
    ExtendedFixture f;
    setManufacturerId(f);

    const uint8_t read03[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x03, 0x01, 0x00, 0x01};
    const uint8_t void03[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x10, 0x03, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read03, void03);

    const uint8_t read0800[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x18, 0x00, 0x01, 0x00, 0x01};
    const uint8_t void0800[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read0800, void0800);

    const uint8_t read010C[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x11, 0x0C, 0x01, 0x00, 0x01};
    const uint8_t void010C[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x11, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read010C, void010C);
}

// TSSJ 4.1.5: nr_of_elem 0 is E_ADDRESS_VOID, also at a start index that exists
TEST_CASE("SystemBServices A_PropertyExtValue_Read with no element", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x00, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// TSSJ 4.1.6: two elements of PID_MANUFACTURER_ID, which has one
TEST_CASE("SystemBServices A_PropertyExtValue_Read with too many elements", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x02, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// TSSJ 4.1.7: the largest value that fits into the APDU (TSSJ: 245 elements of PID_TABLE with Maximum APDU Length 254,
// here the 9 octets in front of the data less than SBLIB_MAX_APDU_LENGTH)
TEST_CASE("SystemBServices A_PropertyExtValue_Read with data up to the Maximum APDU Length", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, EXT_VALUE_CAPACITY, 0x00, 0x01};
    REQUIRE(f.request(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, lengthOf(sizeof(read))) ==
            SystemBServiceResult::Response);

    REQUIRE(f.responseLength == SBLIB_MAX_APDU_LENGTH);
    const uint8_t header[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, 0x17, EXT_VALUE_CAPACITY, 0x00, 0x01};
    CHECK(memcmp(f.response, header, sizeof(header)) == 0);
    for (uint8_t element = 1; element <= EXT_VALUE_CAPACITY; element++)
    {
        INFO("element " << static_cast<int>(element));
        REQUIRE(f.response[DATA_AT + element - 1] == static_cast<uint8_t>(TABLE_PATTERN + element));
    }
}

// TSSJ 4.1.8: one element more does not fit, nr_of_elem 0 and E_LENGTH_EXCEEDS_MAX_APDU_LENGTH (F4h); the TSSJ reads
// 254 elements, more than any APDU takes
TEST_CASE("SystemBServices A_PropertyExtValue_Read with data beyond the Maximum APDU Length",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, EXT_VALUE_CAPACITY + 1, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x00, 0x00, 0x01, 0xF4};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);

    const uint8_t readMore[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, 0xFE, 0x00, 0x01};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, readMore, expected);
}

// 3.4.5.1 Figure 49: the start index has 16 bit, the high octet first. Element 258 of PID_LONG_TABLE (0038h, 300
// elements) is the octet 258 + pattern; the high octet alone (0100h is element 256) and the low octet alone (0001h)
// would read other elements
TEST_CASE("SystemBServices A_PropertyExtValue_Read with a start index above 255", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x02};
    const uint8_t expected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x02,
                                static_cast<uint8_t>(TABLE_PATTERN + 0x0102)};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
    CHECK(f.firstHandler.lastStart == 0x0102);
}

// the last element, 300 = 012Ch, is there; 301 = 012Dh is not, though its low octet 2Dh is below the count
TEST_CASE("SystemBServices A_PropertyExtValue_Read at the end of a table of more than 255 elements",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t last[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x2C};
    const uint8_t lastExpected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x2C,
                                    static_cast<uint8_t>(TABLE_PATTERN + 0x012C)};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, last, lastExpected);

    const uint8_t beyond[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x01, 0x01, 0x2D};
    const uint8_t beyondExpected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, PID_LONG_TABLE, 0x00, 0x01, 0x2D, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, beyond, beyondExpected);
}

// a type without a size (PDT_VARIABLE_LENGTH) is left to the handler: its octet is the value
TEST_CASE("SystemBServices A_PropertyExtValue_Read of a property without a fixed size", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, PID_VARIABLE, 0x01, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, PID_VARIABLE, 0x01, 0x00, 0x01, RANGE_MIN};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// TSSJ 4.1.9: the start index 2 of PID_MANUFACTURER_ID, which has one element
TEST_CASE("SystemBServices A_PropertyExtValue_Read with a start index that is too big", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x01, 0x00, 0x02};
    const uint8_t expected[] = {0x01, 0xCD, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x00, 0x00, 0x02, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// two objects of one type: the instance selects the object in the order of the list
TEST_CASE("SystemBServices A_PropertyExtValue_Read of the second instance of a type", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x20, 0x17, 0x01, 0x00, 0x03};
    const uint8_t expected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x20, 0x17, 0x01, 0x00, 0x03,
                                static_cast<uint8_t>(SECOND_TABLE_PATTERN + 3)};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
    CHECK(f.firstHandler.reads == 0);
    CHECK(f.secondHandler.reads == 1);

    const uint8_t readFirst[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x01, 0x00, 0x03};
    const uint8_t expectedFirst[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x01, 0x00, 0x03,
                                     static_cast<uint8_t>(TABLE_PATTERN + 3)};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, readFirst, expectedFirst);
}

// an object without a handler counts as not there (3.4.4.1), the type 50002 is only in the list without one
TEST_CASE("SystemBServices A_PropertyExtValue_Read of an object without a handler", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0xC3, 0x52, 0x00, 0x10, 0x17, 0x01, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0xC3, 0x52, 0x00, 0x10, 0x17, 0x00, 0x00, 0x01, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// PDT_CONTROL, the element 1 with nr_of_elem 1: the state, as TSSJ 3.8.7.1, 3.8.7.4 and 3.8.13.2 read it from
// PID_LOAD_STATE_CONTROL (05h, address table object, type 1); Figure 55 (3.4.5.5) names a type conflict, which the
// TSSJ contradicts. The load state Unloaded is 00h
TEST_CASE("SystemBServices A_PropertyExtValue_Read of the state of a PDT_CONTROL property", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xCD, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, expected);
}

// PDT_CONTROL, any other request: Figure 55 answers a PDT_CONTROL property with E_DATA_TYPE_CONFLICT (FEh), before it
// looks at nr_of_elem, with nr_of_elem 0 and the start index of the request: the element 0, the element 2, 2 elements
// and no element
TEST_CASE("SystemBServices A_PropertyExtValue_Read of a PDT_CONTROL property other than its state",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t element0[] = {0x01, 0xCC, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x00};
    const uint8_t element0Expected[] = {0x01, 0xCD, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, 0x00, 0x00, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, element0, element0Expected);

    const uint8_t element2[] = {0x01, 0xCC, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x02};
    const uint8_t element2Expected[] = {0x01, 0xCD, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, 0x00, 0x02, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, element2, element2Expected);

    const uint8_t two[] = {0x01, 0xCC, 0x00, 0x01, 0x00, 0x10, 0x05, 0x02, 0x00, 0x01};
    const uint8_t twoExpected[] = {0x01, 0xCD, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, two, twoExpected);

    const uint8_t none[] = {0x01, 0xCC, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, 0x00, 0x01};
    const uint8_t noneExpected[] = {0x01, 0xCD, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, 0x00, 0x01, 0xFE};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, none, noneExpected);
}

// 3.4.5.1 Figure 49: the request has 10 octets from the TPCI octet on, a shorter one is ignored without a response
TEST_CASE("SystemBServices ignores an A_PropertyExtValue_Read that is too short", "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x01, 0x00};
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, lengthOf(sizeof(read))) ==
          SystemBServiceResult::NoResponse);
}

// 3.4.5.1 Error and exception handling and Figure 55: the element 0 (the start index 0) is read as one element of 2
// octets, whatever nr_of_elem is, and no element (nr_of_elem 0) is E_ADDRESS_VOID (FDh); PID_TABLE (17h) of the user
// object has 255 elements
TEST_CASE("SystemBServices A_PropertyExtValue_Read of the element 0 with 0, 1 and 2 elements",
          "[systemb][services][ext]")
{
    ExtendedFixture f;

    const uint8_t none[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x00, 0x00, 0x00};
    const uint8_t noneExpected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x00, 0x00, 0x00, 0xFD};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, none, noneExpected);

    const uint8_t one[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x01, 0x00, 0x00};
    const uint8_t oneExpected[] = {0x01, 0xCD, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x01, 0x00, 0x00, 0x00, 0xFF};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, one, oneExpected);

    const uint8_t two[] = {0x01, 0xCC, 0xC3, 0x51, 0x00, 0x10, 0x17, 0x02, 0x00, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_READ_PDU, two, oneExpected); // one element: nr_of_elem 1 in the response
}
