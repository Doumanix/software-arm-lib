/*
 * Tests of SystemBServices: A_FunctionPropertyExtState_Read (KNX 03_03_07 v02.01.01 3.4.8.2, 3.4.8.3, 3.4.8.4) with the
 * cases of 08_TSSJ v1.11 4.7 and the mode function of 3.8.8. The requests and responses are APDUs from the TPCI octet
 * on, as in the telegrams of the TSSJ. Built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    constexpr uint8_t REQUEST_HEADER_SIZE = FUNCTION_PROPERTY_EXT_INPUT_OFFSET;
    constexpr uint8_t RESPONSE_HEADER_SIZE = FUNCTION_PROPERTY_EXT_OUTPUT_OFFSET;
    /// the output data that fit the response of the largest APDU
    constexpr uint8_t OUTPUT_CAPACITY = APDU_SIZE - RESPONSE_HEADER_SIZE;
    constexpr uint8_t FILL_OCTET = 0xA5;
} // namespace

// TSSJ 4.7.1 (1), (2): the state read of PID_LOAD_STATE_CONTROL (0005h) of the application program object (type 3)
// has no data and answers the state in one octet, here Loaded
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of a PDT_CONTROL property",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x03, 0x00, 0x10, 0x05};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x10, 0x05, 0x00, LOAD_STATE_LOADED};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);
}

// 3.4.8.4: the data field of the request is empty; data are E_DATA_VOID (F8h) without data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of a PDT_CONTROL property with data",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x03, 0x00, 0x10, 0x05, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x10, 0x05, 0xF8};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);
}

// TSSJ 4.6.1 (3), (4): the state read of the function property of the user object (type 50001, PID 0036h); the
// function of the test answers the input data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of a function property",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD5, 0xC3, 0x51, 0x00, 0x10, 0x36, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0xC3, 0x51, 0x00, 0x10, 0x36, 0x00, 0x00, 0x00};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);

    CHECK(f.firstHandler.functionCalls == 1);
    CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::StateRead);
}

// TSSJ 3.8.8.1 (3), (4), (7), (8): the mode is read with the service id 00h, off and on
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read answers the Return Code and the data of the function",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00};

    const uint8_t off[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, MODE_OFF};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, off);

    f.modeHandler.mode = MODE_ON;
    const uint8_t on[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, MODE_ON};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, on);
}

// TSSJ 3.8.8.2 (5), (6), TSSJ 4.6.2: the read service id 01h is E_COMMAND_INVALID (F2h) with the service id as data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read answers an error of the function with its data",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xF2, 0x01};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);
}

// TSSJ 4.7.2: the types 000Fh and 8000h are not there, E_ADDRESS_VOID (FDh) without data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of an object type that is not there",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t unknown[] = {0x01, 0xD5, 0x00, 0x0F, 0x00, 0x10, 0x34, 0x00, 0x00};
    const uint8_t unknownVoid[] = {0x01, 0xD6, 0x00, 0x0F, 0x00, 0x10, 0x34, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, unknown, unknownVoid);

    const uint8_t high[] = {0x01, 0xD5, 0x80, 0x00, 0x00, 0x10, 0x34, 0x00, 0x00};
    const uint8_t highVoid[] = {0x01, 0xD6, 0x80, 0x00, 0x00, 0x10, 0x34, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, high, highVoid);

    CHECK(f.modeHandler.calls == 0);
}

// TSSJ 4.7.3: the instances 0, 2 and 800h of an object type with one instance (the mode object, the user objects
// of the fixture have two) are not there, E_ADDRESS_VOID (FDh) without data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of an object instance that is not there",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t zero[] = {0x01, 0xD5, 0x00, 0x11, 0x00, 0x00, 0x33, 0x00, 0x00};
    const uint8_t zeroVoid[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x00, 0x33, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, zero, zeroVoid);

    const uint8_t second[] = {0x01, 0xD5, 0x00, 0x11, 0x00, 0x20, 0x33, 0x00, 0x00};
    const uint8_t secondVoid[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x20, 0x33, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, second, secondVoid);

    const uint8_t high[] = {0x01, 0xD5, 0x00, 0x11, 0x80, 0x00, 0x33, 0x00, 0x00};
    const uint8_t highVoid[] = {0x01, 0xD6, 0x00, 0x11, 0x80, 0x00, 0x33, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, high, highVoid);

    CHECK(f.modeHandler.calls == 0);
}

// TSSJ 4.7.4: PID 0003h and 800h of the application program object are not there; 105h is not 05h
// (PID_LOAD_STATE_CONTROL), the id has 12 bit
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of a property that is not there",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t low[] = {0x01, 0xD5, 0x00, 0x03, 0x00, 0x10, 0x03, 0x00, 0x00};
    const uint8_t lowVoid[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x10, 0x03, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, low, lowVoid);

    const uint8_t high[] = {0x01, 0xD5, 0x00, 0x03, 0x00, 0x18, 0x00, 0x00, 0x00};
    const uint8_t highVoid[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x18, 0x00, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, high, highVoid);

    const uint8_t loadState[] = {0x01, 0xD5, 0x00, 0x03, 0x00, 0x11, 0x05};
    const uint8_t loadStateVoid[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x11, 0x05, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, loadState, loadStateVoid);
}

// TSSJ 4.7.5: PID_MANUFACTURER_ID (000Ch) of the device object is a data property, E_DATA_TYPE_CONFLICT (FEh) without
// data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read of a data property", "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x00, 0x00, 0x10, 0x0C};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x00, 0x00, 0x10, 0x0C, 0xFE};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);
}

// a request without the octets up to the property id is ignored
TEST_CASE("SystemBServices ignores an A_FunctionPropertyExtState_Read that is too short",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t tooShort[] = {0x01, 0xD5, 0x00, 0x03, 0x00, 0x10};
    CHECK(f.request(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, tooShort, lengthOf(sizeof(tooShort))) ==
          SystemBServiceResult::NoResponse);
}

// a handler that does not override the function property refuses: E_COMMAND_INVALID (F2h) without data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read with a handler without the function",
          "[systemb][services][ext][function]")
{
    FunctionlessFixture f;

    const uint8_t read[] = {0x01, 0xD5, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xF2};
    REQUIRE(f.services.processApci(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, lengthOf(sizeof(read)),
                                   f.response, f.responseLength) == SystemBServiceResult::Response);
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
}

// two objects of a type have their own handler: the instance 2 of the user objects is the second handler
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read reaches the handler of the instance",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t read[] = {0x01, 0xD5, 0xC3, 0x51, 0x00, 0x20, 0x36, 0x07};
    const uint8_t expected[] = {0x01, 0xD6, 0xC3, 0x51, 0x00, 0x20, 0x36, 0x00, 0x07};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, read, expected);

    CHECK(f.firstHandler.functionCalls == 0);
    CHECK(f.secondHandler.functionCalls == 1);
}

// Figure 65, response fits in max_apdu_length: the output data of the largest APDU are answered, one octet more is
// E_LENGTH_EXCEEDS_MAX_APDU_LENGTH (F4h) without data
TEST_CASE("SystemBServices A_FunctionPropertyExtState_Read with output data at and over the largest APDU",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    uint8_t request[APDU_SIZE] = {0x01, 0xD5, 0xC3, 0x51, 0x00, 0x10, 0x36};
    memset(request + REQUEST_HEADER_SIZE, FILL_OCTET, OUTPUT_CAPACITY + 1);

    REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, request,
                      lengthOf(REQUEST_HEADER_SIZE + OUTPUT_CAPACITY)) == SystemBServiceResult::Response);
    CHECK(f.responseLength == SBLIB_MAX_APDU_LENGTH);
    CHECK(f.response[FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET] == 0x00);
    CHECK(f.response[APDU_SIZE - 1] == FILL_OCTET);

    REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, request,
                      lengthOf(REQUEST_HEADER_SIZE + OUTPUT_CAPACITY + 1)) == SystemBServiceResult::Response);
    CHECK(f.responseLength == lengthOf(RESPONSE_HEADER_SIZE));
    CHECK(f.response[FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET] == 0xF4);
}
