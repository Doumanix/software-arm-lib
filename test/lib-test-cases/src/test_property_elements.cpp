/**
 * Unit tests of the element checks of A_PropertyValue_Read and A_PropertyValue_Write of BCU2 and SYSTEM B on the
 * emulated line, with requests in standard and L_Data_Extended frames: start index 0, elements behind the last one and
 * the length of the value. Every property of the property tables holds one element. Only the public interface of the
 * BCU is used.
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "test_bcu_line.h"
#include <sblib/eib/bcu2.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/property_types.h>
#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    using namespace bcu_line;

    // T_Data_Individual, TPCI 00h (KNX 03_03_04 v01.02.03 2, Figure 3, p. 6)
    constexpr uint8_t T_DATA_INDIVIDUAL = 0x00;

    // A_PropertyValue_Read, _Response and _Write: object index, property ID, number of elements in bits 4..7 and start
    // index in bits 0..11 of the next two octets, then the data (KNX 03_03_07 v02.01.01 3.4.4, Figures 46 and 48)
    constexpr uint8_t PROPERTY_APCI_HIGH = 0x03;
    constexpr uint8_t PROPERTY_VALUE_READ = 0xD5;
    constexpr uint8_t PROPERTY_VALUE_RESPONSE = 0xD6;
    constexpr uint8_t PROPERTY_VALUE_WRITE = 0xD7;
    constexpr uint8_t DEVICE_OBJECT = 0;
    constexpr uint8_t ADDRESS_TABLE_OBJECT = 1;

    // Number of elements in bits 4..7 and the upper 4 bits of the start index in bits 0..3, then its lower 8 bits
    constexpr uint8_t NO_ELEMENT = 0x00;
    constexpr uint8_t ONE_ELEMENT = 0x10;
    constexpr uint8_t TWO_ELEMENTS = 0x20;

    // Start index 102h: bits 11..8 in the lower 4 bits of the octet with the number of elements, then bits 7..0
    constexpr uint8_t START_INDEX_102H_HIGH = 0x01;
    constexpr uint8_t START_INDEX_102H_LOW = 0x02;

    // Element 0 of every property of the tables: the current number of elements, 1 (KNX 03_04_01 4.3.2.3)
    constexpr uint16_t CURRENT_NUMBER_OF_ELEMENTS = 1;

    // Table address of the PID_TABLE_REFERENCE test
    constexpr uint16_t TABLE_ADDRESS = 0x1234;

    // PID_HARDWARE_TYPE of the device object: writable, PDT_GENERIC_06, stored in the first 6 octets of order()
    constexpr uint8_t HARDWARE_TYPE_SIZE = 6;
    constexpr uint8_t ORDER_SIZE = 10; // order() holds 10 octets, the 4 behind the hardware type are not part of it

    /** @return The request with the TPDU, standard or extended frame */
    Frame propertyRequest(const bool extended, const uint8_t apci, const uint8_t object, const uint8_t propertyId,
                          const uint8_t elementsHigh, const uint8_t startLow, const Frame& value = {})
    {
        Frame tpdu = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH, apci, object, propertyId, elementsHigh, startLow};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return request(extended, true, tpdu);
    }

    /** @return The A_PropertyValue_Response, a standard frame for the values of these tests */
    Frame propertyResponse(const uint8_t object, const uint8_t propertyId, const uint8_t elementsHigh,
                           const uint8_t startLow, const Frame& value = {})
    {
        Frame tpdu = {T_DATA_INDIVIDUAL | PROPERTY_APCI_HIGH,
                      PROPERTY_VALUE_RESPONSE,
                      object,
                      propertyId,
                      elementsHigh,
                      startLow};
        tpdu.insert(tpdu.end(), value.begin(), value.end());
        return response(true, tpdu);
    }

    /** @return The octets of order() of the BCU: the hardware type and the 4 octets behind it */
    template<class Device>
    Frame orderOctets(BcuOnLine<Device>& t)
    {
        const uint8_t* order = t.device.userEeprom->order();
        return Frame(order, order + ORDER_SIZE);
    }

    /** Fill order() of the BCU with a test pattern */
    template<class Device>
    void fillOrder(BcuOnLine<Device>& t)
    {
        for (uint8_t i = 0; i < ORDER_SIZE; ++i)
        {
            t.device.userEeprom->order()[i] = static_cast<uint8_t>(0xB0 + i);
        }
    }

    /** @return A value of the given length, different from the pattern of fillOrder() */
    Frame newValue(const uint8_t length)
    {
        Frame value;
        for (uint8_t i = 0; i < length; ++i)
        {
            value.push_back(static_cast<uint8_t>(0x10 + i));
        }
        return value;
    }
} // namespace

TEMPLATE_TEST_CASE("Property elements: start index 0 reads the number of elements", "[SBLIB][KNX][BCU2][SYSTEMB]",
                   BCU2, SYSTEMB)
{
    // Element 0 is the current number of elements, an unsigned 16 bit value (KNX 03_04_01 4.3.2.3): 1
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<TestType> t;
    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_MANUFACTURER_ID, ONE_ELEMENT, 0)));
    REQUIRE(t.sentFrame() ==
            propertyResponse(DEVICE_OBJECT, PID_MANUFACTURER_ID, ONE_ELEMENT, 0,
                             {HIGH_BYTE(CURRENT_NUMBER_OF_ELEMENTS), lowByte(CURRENT_NUMBER_OF_ELEMENTS)}));

    // element 0 is read alone (4.3.5): no elements, no value
    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_MANUFACTURER_ID, TWO_ELEMENTS, 0)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_MANUFACTURER_ID, NO_ELEMENT, 0));
}

TEMPLATE_TEST_CASE("Property elements: read behind the last element", "[SBLIB][KNX][BCU2][SYSTEMB]", BCU2, SYSTEMB)
{
    // The requested elements do not exist (KNX 03_04_01 4.3.5): number of elements 0, no value, the start index stays
    // (KNX 03_03_07 v02.01.01 3.4.4.1)
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<TestType> t;
    // start index 2 behind the only element
    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_MANUFACTURER_ID, ONE_ELEMENT, 2)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_MANUFACTURER_ID, NO_ELEMENT, 2));

    // start index 102h: the upper 4 bits of the start index stay in the response
    REQUIRE(t.receive(propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_MANUFACTURER_ID,
                                      ONE_ELEMENT | START_INDEX_102H_HIGH, START_INDEX_102H_LOW)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_MANUFACTURER_ID, NO_ELEMENT | START_INDEX_102H_HIGH,
                                              START_INDEX_102H_LOW));

    // start index 1 and two elements: the second one does not exist
    REQUIRE(t.receive(propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_ORDER_INFO, TWO_ELEMENTS, 1)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_ORDER_INFO, NO_ELEMENT, 1));
}

TEMPLATE_TEST_CASE("Property elements: write start index 0 or behind the last element", "[SBLIB][KNX][BCU2][SYSTEMB]",
                   BCU2, SYSTEMB)
{
    // The number of elements is fixed, element 0 is not written; elements behind the last one do not exist
    // (KNX 03_04_01 4.3.2.3, 4.3.5). Nothing is written, not before and not behind the hardware type.
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<TestType> t;
    fillOrder(t);
    const Frame before = orderOctets(t);
    const Frame value = newValue(HARDWARE_TYPE_SIZE);

    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_WRITE, DEVICE_OBJECT, PID_HARDWARE_TYPE, ONE_ELEMENT, 0, value)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_HARDWARE_TYPE, NO_ELEMENT, 0));
    REQUIRE(orderOctets(t) == before);

    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_WRITE, DEVICE_OBJECT, PID_HARDWARE_TYPE, ONE_ELEMENT, 2, value)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_HARDWARE_TYPE, NO_ELEMENT, 2));
    REQUIRE(orderOctets(t) == before);

    // the first element is written as before; the response carries the written value
    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_WRITE, DEVICE_OBJECT, PID_HARDWARE_TYPE, ONE_ELEMENT, 1, value)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_HARDWARE_TYPE, ONE_ELEMENT, 1, value));
    const Frame after = orderOctets(t);
    CHECK(Frame(after.begin() + HARDWARE_TYPE_SIZE, after.end()) ==
          Frame(before.begin() + HARDWARE_TYPE_SIZE, before.end()));
    CHECK(after != before);
}

TEMPLATE_TEST_CASE("Property elements: write longer than a standard frame", "[SBLIB][KNX][BCU2][SYSTEMB]",
                   BCU2, SYSTEMB)
{
    // PID_HARDWARE_TYPE with two elements: 12 octets of data, an APDU of 17 octets. In a standard frame at most 10
    // octets fit. The second element does not exist: number of elements 0, nothing is written. An extended request
    // the telegram buffers do not hold is not acknowledged (layer 2) and not answered.
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<TestType> t;
    fillOrder(t);
    const Frame before = orderOctets(t);

    Frame value = newValue(2 * HARDWARE_TYPE_SIZE);
    if (!extended)
    {
        value.resize(LPDU_STANDARD_MAX_APDU_LENGTH - 5);
    }
    const Frame write =
            propertyRequest(extended, PROPERTY_VALUE_WRITE, DEVICE_OBJECT, PID_HARDWARE_TYPE, TWO_ELEMENTS, 1, value);
    if (extended && !extendedFrameFits(static_cast<uint16_t>(write.size() - LPDU_EXTENDED_HEADER_LENGTH)))
    {
        REQUIRE_FALSE(t.receive(write));
        REQUIRE(t.sentFrame().empty());
    }
    else
    {
        REQUIRE(t.receive(write));
        REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_HARDWARE_TYPE, NO_ELEMENT, 1));
    }
    REQUIRE(orderOctets(t) == before);
}

TEST_CASE("SYSTEM B: PID_TABLE_REFERENCE with two zero octets before the value", "[SBLIB][KNX][SYSTEMB]")
{
    // PropertiesSYSTEMB::propertyValueReadTelegram() answers the 2 octet table address with two zero octets before it,
    // 4 octets of value. The test sets the address itself, other tests may have left one in the EEPROM; the address
    // is stored low octet first (PropertiesSYSTEMB::loadProperty()). The value found is restored at the end.
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<SYSTEMB> t;
    uint8_t* address =
            t.device.properties->propertyDef(ADDRESS_TABLE_OBJECT, PID_TABLE_REFERENCE)->valuePointer(&t.device);
    const Frame found(address, address + 2);
    address[0] = 0x34;
    address[1] = 0x12;

    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_READ, ADDRESS_TABLE_OBJECT, PID_TABLE_REFERENCE, ONE_ELEMENT, 1)));
    const Frame sent = t.sentFrame();
    address[0] = found[0];
    address[1] = found[1];
    REQUIRE(sent == propertyResponse(ADDRESS_TABLE_OBJECT, PID_TABLE_REFERENCE, ONE_ELEMENT, 1,
                                     {0, 0, HIGH_BYTE(TABLE_ADDRESS), lowByte(TABLE_ADDRESS)}));
    CHECK(apduLength(sent.data()) == 5 + 4);
}

TEST_CASE("SYSTEM B: A_PropertyValue_Response of 15 octets in a standard frame", "[SBLIB][KNX][SYSTEMB]")
{
    // PID_ORDER_INFO, one element of 10 octets: the longest value of the property tables, an APDU of 15 octets in a
    // standard frame with both buffer sizes
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<SYSTEMB> t;
    uint8_t* orderInfo = t.device.userEeprom->orderInfo();
    for (uint8_t i = 0; i < 10; ++i)
    {
        orderInfo[i] = static_cast<uint8_t>(0xA0 + i);
    }
    const Frame value(orderInfo, orderInfo + 10);
    REQUIRE(t.receive(propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_ORDER_INFO, ONE_ELEMENT, 1)));
    const Frame sent = t.sentFrame();
    REQUIRE(sent == propertyResponse(DEVICE_OBJECT, PID_ORDER_INFO, ONE_ELEMENT, 1, value));
    CHECK(frameType(sent.data()) == FRAME_STANDARD);
}

TEMPLATE_TEST_CASE("Property elements: two elements of a short property", "[SBLIB][KNX][BCU2][SYSTEMB]", BCU2, SYSTEMB)
{
    // PID_MANUFACTURER_ID (2 octets, read) and PID_SERVICE_CONTROL (2 octets, writable): two elements are 4 octets
    // and fit into a standard frame, so only the number of elements rejects them (KNX 03_04_01 4.3.5), with both
    // buffer sizes. Nothing is written, not at the value and not behind it.
    constexpr uint8_t SHORT_SIZE = 2;
    const bool extended = GENERATE(false, true);
    INFO("extended request " << extended);

    BcuOnLine<TestType> t;
    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_MANUFACTURER_ID, TWO_ELEMENTS, 1)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_MANUFACTURER_ID, NO_ELEMENT, 1));

    uint8_t* serviceControl =
            t.device.properties->propertyDef(DEVICE_OBJECT, PID_SERVICE_CONTROL)->valuePointer(&t.device);
    const Frame found(serviceControl, serviceControl + 2 * SHORT_SIZE);
    REQUIRE(t.receive(propertyRequest(extended, PROPERTY_VALUE_WRITE, DEVICE_OBJECT, PID_SERVICE_CONTROL, TWO_ELEMENTS,
                                      1, newValue(2 * SHORT_SIZE))));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_SERVICE_CONTROL, NO_ELEMENT, 1));
    REQUIRE(Frame(serviceControl, serviceControl + 2 * SHORT_SIZE) == found);

    REQUIRE(t.receive(
            propertyRequest(extended, PROPERTY_VALUE_READ, DEVICE_OBJECT, PID_SERVICE_CONTROL, TWO_ELEMENTS, 1)));
    REQUIRE(t.sentFrame() == propertyResponse(DEVICE_OBJECT, PID_SERVICE_CONTROL, NO_ELEMENT, 1));
}
