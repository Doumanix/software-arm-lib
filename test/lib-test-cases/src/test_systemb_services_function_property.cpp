/*
 * Tests of SystemBServices: A_PropertyValue_Read, A_PropertyValue_Write and A_PropertyDescription_Read on a property of
 * the data type PDT_FUNCTION and PDT_CONTROL (KNX 03_03_07 v02.01.01 3.4.7.3). A PDT_FUNCTION property is no data
 * property with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES only; without it the services serve it like any other
 * property, as before.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/property_types.h>
#include <sblib/eib/systemb/property_object_list.h>
#include <sblib/eib/systemb/services.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    constexpr uint8_t PID_FUNCTION = 0x36;   //!< a PDT_FUNCTION property that is write enabled
    constexpr uint8_t PID_CONTROL = 0x37;    //!< a PDT_CONTROL property that is write enabled
    constexpr uint8_t FUNCTION_INDEX = 1;    //!< property index of PID_FUNCTION
    constexpr uint8_t CONTROL_INDEX = 2;     //!< property index of PID_CONTROL
    constexpr uint16_t HANDLER_ELEMENTS = 5; //!< max_nr_of_elem that the handler reports
    constexpr uint8_t INITIAL_VALUE = 0x5A;  //!< the octet the handler holds, and reads
    constexpr uint8_t WRITTEN_VALUE = 0xAA;
    constexpr uint8_t TYPE_FUNCTION = 0x3E;      //!< PDT_FUNCTION (KNX 03_07_03 v01.04.01 4)
    constexpr uint8_t TYPE_CONTROL = 0x00;       //!< PDT_CONTROL
    constexpr uint8_t OBJECT_INDEX = 0;          //!< the one object of the test list
    constexpr uint16_t USER_OBJECT_TYPE = 50001; //!< a user interface object (KNX 08_TSSJ v1.11 4.1.7)

    constexpr PropertyEntry PROPERTIES[] = {
            {PID_OBJECT_TYPE, PDT_UNSIGNED_INT, ACCESS_RO, 0, 0},
            {static_cast<PropertyID>(PID_FUNCTION), PDT_FUNCTION, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
            {static_cast<PropertyID>(PID_CONTROL), PDT_CONTROL, ACCESS_RW, PropertyEntry::WRITABLE_Msk, 0},
    };
    constexpr uint8_t PROPERTY_COUNT = 3;

    /** Handler of the test: one octet that it reads and writes, and the calls it gets */
    class OctetHandler final : public PropertyHandler
    {
    public:
        uint16_t maxElements([[maybe_unused]] const uint8_t objectIdx,
                             [[maybe_unused]] const PropertyEntry& property) override
        {
            return HANDLER_ELEMENTS;
        }

        bool read([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                  [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start,
                  PropertyResponse& response) override
        {
            reads++;
            response.data[0] = value;
            response.length = 1;
            return true;
        }

        bool write([[maybe_unused]] const uint8_t objectIdx, [[maybe_unused]] const PropertyEntry& property,
                   [[maybe_unused]] const uint8_t count, [[maybe_unused]] const uint16_t start, const uint8_t* data,
                   [[maybe_unused]] const int dataLength, PropertyResponse& response) override
        {
            writes++;
            value = data[0];
            response.data[0] = value;
            response.length = 1;
            return true;
        }

        uint8_t value = INITIAL_VALUE;
        int reads = 0;
        int writes = 0;
    };

    /** The core with an object of the test in a list of its own, the services and a response buffer */
    struct FunctionPropertyFixture : CoreFixture
    {
        OctetHandler handler;
        PropertyObject objects[1] = {
                {static_cast<InterfaceObjectType>(USER_OBJECT_TYPE), PROPERTIES, PROPERTY_COUNT, &handler}};
        PropertyObjectList propertyList{objects, 1};
        SystemBServices services{store, propertyList, host, MASK_VERSION};
        uint8_t response[APDU_SIZE] = {};
        uint8_t responseLength = 0;

        /// Sends @p request of @p size octets and checks that the response is @p expected
        template<size_t RequestSize, size_t ExpectedSize>
        void exchange(const ApciCommand apciCmd, const uint8_t (&apdu)[RequestSize],
                      const uint8_t (&expected)[ExpectedSize])
        {
            REQUIRE(services.processApci(apciCmd, apdu, lengthOf(RequestSize), response, responseLength) ==
                    SystemBServiceResult::Response);
            REQUIRE(responseLength == lengthOf(ExpectedSize));
            CHECK(memcmp(response, expected, ExpectedSize) == 0);
        }
    };
} // namespace

#ifdef SBLIB_SYSTEMB_EXTENDED_SERVICES
// 3.4.7.3: A_PropertyValue_Read of a function property is answered as any data property error: nr_of_elem 0, the
// start index of the request and no data. The handler would read a value, so the list must not ask it.
TEST_CASE("SystemBServices A_PropertyValue_Read of a function property", "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t read[] = {0x03, 0xD5, OBJECT_INDEX, PID_FUNCTION, 0x10, 0x01};
    const uint8_t expected[] = {0x03, 0xD6, OBJECT_INDEX, PID_FUNCTION, 0x00, 0x01};
    f.exchange(APCI_PROPERTY_VALUE_READ_PDU, read, expected);

    CHECK(f.handler.reads == 0);
}

// 3.4.7.3: A_PropertyValue_Write to a function property fails the same way, though the property is write enabled; the
// handler is not called and its value stays
TEST_CASE("SystemBServices A_PropertyValue_Write to a function property", "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t write[] = {0x03, 0xD7, OBJECT_INDEX, PID_FUNCTION, 0x10, 0x01, WRITTEN_VALUE};
    const uint8_t expected[] = {0x03, 0xD6, OBJECT_INDEX, PID_FUNCTION, 0x00, 0x01};
    f.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, write, expected);

    CHECK(f.handler.writes == 0);
    CHECK(f.handler.value == INITIAL_VALUE);
}

// 3.4.7.3: A_PropertyDescription_Read of a function property has the type PDT_FUNCTION and max_nr_of_elem 1, whatever
// the handler reports (5); the type octet holds the write enable flag, the access octet the levels 3 and 3
TEST_CASE("SystemBServices A_PropertyDescription_Read of a function property", "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t read[] = {0x03, 0xD8, OBJECT_INDEX, PID_FUNCTION, 0x00};
    const uint8_t expected[] = {0x03, 0xD9, OBJECT_INDEX, PID_FUNCTION, FUNCTION_INDEX, WRITE_ENABLE | TYPE_FUNCTION,
                                0x00, 0x01, ACCESS_RW};
    f.exchange(APCI_PROPERTY_DESCRIPTION_READ_PDU, read, expected);
}

#else
// Without the option a PDT_FUNCTION property is served like any data property: the handler reads and writes it, and the
// description keeps the max_nr_of_elem of the handler
TEST_CASE("SystemBServices serves a function property like a data property without the option",
          "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t read[] = {0x03, 0xD5, OBJECT_INDEX, PID_FUNCTION, 0x10, 0x01};
    const uint8_t readExpected[] = {0x03, 0xD6, OBJECT_INDEX, PID_FUNCTION, 0x10, 0x01, INITIAL_VALUE};
    f.exchange(APCI_PROPERTY_VALUE_READ_PDU, read, readExpected);

    const uint8_t write[] = {0x03, 0xD7, OBJECT_INDEX, PID_FUNCTION, 0x10, 0x01, WRITTEN_VALUE};
    const uint8_t writeExpected[] = {0x03, 0xD6, OBJECT_INDEX, PID_FUNCTION, 0x10, 0x01, WRITTEN_VALUE};
    f.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, write, writeExpected);
    CHECK(f.handler.reads == 1);
    CHECK(f.handler.writes == 1);

    const uint8_t describe[] = {0x03, 0xD8, OBJECT_INDEX, PID_FUNCTION, 0x00};
    const uint8_t described[] = {0x03,           0xD9,
                                 OBJECT_INDEX,   PID_FUNCTION,
                                 FUNCTION_INDEX, WRITE_ENABLE | TYPE_FUNCTION,
                                 0x00,           HANDLER_ELEMENTS,
                                 ACCESS_RW};
    f.exchange(APCI_PROPERTY_DESCRIPTION_READ_PDU, describe, described);
}
#endif

// A PDT_CONTROL property is no function property for the old services: the handler reads and writes it
TEST_CASE("SystemBServices A_PropertyValue_Read and _Write of a control property", "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t read[] = {0x03, 0xD5, OBJECT_INDEX, PID_CONTROL, 0x10, 0x01};
    const uint8_t readExpected[] = {0x03, 0xD6, OBJECT_INDEX, PID_CONTROL, 0x10, 0x01, INITIAL_VALUE};
    f.exchange(APCI_PROPERTY_VALUE_READ_PDU, read, readExpected);

    const uint8_t write[] = {0x03, 0xD7, OBJECT_INDEX, PID_CONTROL, 0x10, 0x01, WRITTEN_VALUE};
    const uint8_t writeExpected[] = {0x03, 0xD6, OBJECT_INDEX, PID_CONTROL, 0x10, 0x01, WRITTEN_VALUE};
    f.exchange(APCI_PROPERTY_VALUE_WRITE_PDU, write, writeExpected);

    CHECK(f.handler.reads == 1);
    CHECK(f.handler.writes == 1);
    CHECK(f.handler.value == WRITTEN_VALUE);
}

// 3.4.7.3 names PDT_FUNCTION only: the description of a PDT_CONTROL property keeps the max_nr_of_elem of the
// handler (5)
TEST_CASE("SystemBServices A_PropertyDescription_Read of a control property", "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t read[] = {0x03, 0xD8, OBJECT_INDEX, PID_CONTROL, 0x00};
    const uint8_t expected[] = {0x03,          0xD9,
                                OBJECT_INDEX,  PID_CONTROL,
                                CONTROL_INDEX, WRITE_ENABLE | TYPE_CONTROL,
                                0x00,          HANDLER_ELEMENTS,
                                ACCESS_RW};
    f.exchange(APCI_PROPERTY_DESCRIPTION_READ_PDU, read, expected);
}

#ifndef SBLIB_SYSTEMB_EXTENDED_SERVICES
// Without the extended services the core does not serve the old function services either: a request is handed on
// (SystemBServiceResult::NotHandled), the handler is not called and nothing is answered
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read are not served without the option",
          "[systemb][services][function]")
{
    FunctionPropertyFixture f;

    const uint8_t command[] = {0x02, 0xC7, OBJECT_INDEX, PID_FUNCTION, 0x01};
    const uint8_t stateRead[] = {0x02, 0xC8, OBJECT_INDEX, PID_FUNCTION, 0x01};
    CHECK(f.services.processApci(APCI_FUNCTIONPROPERTY_COMMAND_PDU, command, lengthOf(sizeof(command)), f.response,
                                 f.responseLength) == SystemBServiceResult::NotHandled);
    CHECK(f.services.processApci(APCI_FUNCTIONPROPERTY_STATE_READ_PDU, stateRead, lengthOf(sizeof(stateRead)),
                                 f.response, f.responseLength) == SystemBServiceResult::NotHandled);
    CHECK(f.handler.reads == 0);
    CHECK(f.handler.writes == 0);
}
#endif
