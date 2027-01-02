/*
 * Tests of SystemBServices: A_FunctionPropertyExtCommand (KNX 03_03_07 v02.01.01 3.4.8.1, 3.4.8.3, 3.4.8.4) with the
 * cases of 08_TSSJ v1.11 4.6 and the mode function of 3.8.8. The requests and responses are APDUs from the TPCI octet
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
    constexpr uint8_t RUN_EVENT_NOP = 0;
    constexpr uint8_t UNKNOWN_LOAD_EVENT = 0x13; //!< 13h is no load event, it is ignored (03_05_01 4.23.2.3.2)
    constexpr uint8_t CONTROL_STATE_RUNNING = 1; //!< the run state Running (KNX 03_05_01 v01.10.01 4.24.2.3.1 Table 95)
    // the octets of a request up to the property id, behind the TPCI octet: APCI, type, instance and id (Figure 62)
    constexpr uint8_t REQUEST_HEADER_SIZE = FUNCTION_PROPERTY_EXT_INPUT_OFFSET;
    constexpr uint8_t RESPONSE_HEADER_SIZE = FUNCTION_PROPERTY_EXT_OUTPUT_OFFSET;
    /// the output data that fit the response of the largest APDU
    constexpr uint8_t OUTPUT_CAPACITY = APDU_SIZE - RESPONSE_HEADER_SIZE;
    constexpr uint8_t FILL_OCTET = 0xA5;

    /// A request of the command with the header of @p request and @p count octets of input data
    uint8_t buildRequest(uint8_t* request, const uint8_t (&header)[REQUEST_HEADER_SIZE], const uint8_t count)
    {
        memcpy(request, header, REQUEST_HEADER_SIZE);
        memset(request + REQUEST_HEADER_SIZE, FILL_OCTET, count);
        return static_cast<uint8_t>(REQUEST_HEADER_SIZE + count);
    }
} // namespace

// TSSJ 4.6.1 (1), (2): the command to the function property of the user object (type 50001, PID 0036h); the response
// repeats the address, has the Return Code (here E_SUCCESS, the function of the test answers the input data) and the
// output data of the function
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to a function property", "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t command[] = {0x01, 0xD4, 0xC3, 0x51, 0x00, 0x10, 0x36, 0x00, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xD6, 0xC3, 0x51, 0x00, 0x10, 0x36, 0x00, 0x00, 0x00, 0x01};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command, expected);

    CHECK(f.firstHandler.functionCalls == 1);
    CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::Command);
}

// TSSJ 4.6.1 (5), (6): the command to PID_RUN_STATE_CONTROL (0006h) of the application program object (type 3) with
// the 10 octets of a write answers the state of the control, here Running
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to a PDT_CONTROL property",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));
    f.host.ram[static_cast<uint8_t>(SystemBRamValue::RunState)] = CONTROL_STATE_RUNNING; // the application runs

    const uint8_t command[] = {0x01, 0xD4, 0x00, 0x03, 0x00, 0x10, 0x06, RUN_EVENT_NOP, 0x00, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x10, 0x06, 0x00, CONTROL_STATE_RUNNING};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command, expected);

    CHECK(f.host.restarts == 0);
}

// TSSJ 3.8.8.1 (1), (2): the mode is switched on; the response has E_SUCCESS and one octet of data
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand answers the Return Code and the data of the function",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t on[] = {0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, MODE_ON};
    const uint8_t onExpected[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, MODE_SERVICE_ID};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, on, onExpected);
    CHECK(f.modeHandler.mode == MODE_ON);

    const uint8_t off[] = {0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, MODE_OFF};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, off, onExpected);
    CHECK(f.modeHandler.mode == MODE_OFF);
}

// TSSJ 3.8.8.2 (1), (2), TSSJ 4.6.2: the function refuses the mode 3, E_DATA_VOID (F8h) with its data; the mode stays
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand answers an error of the function with its data",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t command[] = {0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x03};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xF8, MODE_SERVICE_ID};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command, expected);

    CHECK(f.modeHandler.mode == MODE_OFF);
}

// TSSJ 4.6.3: the types 000Fh and 8000h are not there, E_ADDRESS_VOID (FDh) without data; the function is not called
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to an object type that is not there",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t unknown[] = {0x01, 0xD4, 0x00, 0x0F, 0x00, 0x10, 0x34, 0x00, 0x00, 0x00};
    const uint8_t unknownVoid[] = {0x01, 0xD6, 0x00, 0x0F, 0x00, 0x10, 0x34, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, unknown, unknownVoid);

    const uint8_t high[] = {0x01, 0xD4, 0x80, 0x00, 0x00, 0x10, 0x34, 0x00, 0x00, 0x00};
    const uint8_t highVoid[] = {0x01, 0xD6, 0x80, 0x00, 0x00, 0x10, 0x34, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, high, highVoid);

    CHECK(f.modeHandler.calls == 0);
}

// the instances 0, 2 and 800h of the mode object (one instance) are not there, as in TSSJ 4.7.3
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to an object instance that is not there",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t zero[] = {0x01, 0xD4, 0x00, 0x11, 0x00, 0x00, 0x33, 0x00, 0x00, 0x01};
    const uint8_t zeroVoid[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x00, 0x33, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, zero, zeroVoid);

    const uint8_t second[] = {0x01, 0xD4, 0x00, 0x11, 0x00, 0x20, 0x33, 0x00, 0x00, 0x01};
    const uint8_t secondVoid[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x20, 0x33, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, second, secondVoid);

    const uint8_t high[] = {0x01, 0xD4, 0x00, 0x11, 0x80, 0x00, 0x33, 0x00, 0x00, 0x01};
    const uint8_t highVoid[] = {0x01, 0xD6, 0x00, 0x11, 0x80, 0x00, 0x33, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, high, highVoid);

    CHECK(f.modeHandler.calls == 0);
    CHECK(f.modeHandler.mode == MODE_OFF);
}

// TSSJ 4.6.4: PID 0003h and 800h of the application program object are not there; 106h is not 06h
// (PID_RUN_STATE_CONTROL, a PDT_CONTROL property that takes the command), the id has 12 bit
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to a property that is not there",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    const uint8_t low[] = {0x01, 0xD4, 0x00, 0x03, 0x00, 0x10, 0x03, 0x00, 0x00, 0x00};
    const uint8_t lowVoid[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x10, 0x03, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, low, lowVoid);

    const uint8_t high[] = {0x01, 0xD4, 0x00, 0x03, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00};
    const uint8_t highVoid[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x18, 0x00, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, high, highVoid);

    const uint8_t restart[] = {0x01, 0xD4, 0x00, 0x03, 0x00, 0x11, 0x06, RUN_EVENT_RESTART, 0x00, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t restartVoid[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x11, 0x06, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, restart, restartVoid);
    CHECK(f.host.restarts == 0);

    const uint8_t functionTest[] = {0x01, 0xD4, 0xC3, 0x51, 0x00, 0x11, 0x36, 0x00};
    const uint8_t functionTestVoid[] = {0x01, 0xD6, 0xC3, 0x51, 0x00, 0x11, 0x36, 0xFD};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, functionTest, functionTestVoid);
    CHECK(f.firstHandler.functionCalls == 0);
}

// TSSJ 4.6.5: PID_MANUFACTURER_ID (000Ch) of the device object is a data property, E_DATA_TYPE_CONFLICT (FEh) without
// data
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to a data property", "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t command[] = {0x01, 0xD4, 0x00, 0x00, 0x00, 0x10, 0x0C, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x00, 0x00, 0x10, 0x0C, 0xFE};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command, expected);
}

// a request without the octets up to the property id is ignored; one without input data is a command without data
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand that is too short or has no data",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t tooShort[] = {0x01, 0xD4, 0xC3, 0x51, 0x00, 0x10};
    CHECK(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, tooShort, lengthOf(sizeof(tooShort))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.firstHandler.functionCalls == 0);

    const uint8_t noData[] = {0x01, 0xD4, 0xC3, 0x51, 0x00, 0x10, 0x36};
    const uint8_t expected[] = {0x01, 0xD6, 0xC3, 0x51, 0x00, 0x10, 0x36, 0x00};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, noData, expected);
    CHECK(f.firstHandler.functionCalls == 1);
}

// two objects of a type have their own handler: the instance 2 of the user objects is the second handler
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand reaches the handler of the instance",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;

    const uint8_t second[] = {0x01, 0xD4, 0xC3, 0x51, 0x00, 0x20, 0x36, 0x07};
    const uint8_t expected[] = {0x01, 0xD6, 0xC3, 0x51, 0x00, 0x20, 0x36, 0x00, 0x07};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, second, expected);

    CHECK(f.firstHandler.functionCalls == 0);
    CHECK(f.secondHandler.functionCalls == 1);
}

// a handler that does not override the function property refuses: E_COMMAND_INVALID (F2h) without data
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand with a handler without the function",
          "[systemb][services][ext][function]")
{
    FunctionlessFixture f;

    const uint8_t command[] = {0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x01};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xF2};
    REQUIRE(f.services.processApci(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command, lengthOf(sizeof(command)),
                                   f.response, f.responseLength) == SystemBServiceResult::Response);
    REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
    CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
}

// 3.4.8.4: the command to a PDT_CONTROL property has exactly 10 octets, 9 and 11 are E_DATA_VOID (F8h) without data and
// without effect (the load state of the address table object stays)
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand to a PDT_CONTROL property with 9, 10 and 11 octets",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    const uint8_t header[REQUEST_HEADER_SIZE] = {0x01, 0xD4, 0x00, 0x01, 0x00, 0x10, 0x05};
    uint8_t request[APDU_SIZE] = {};
    const uint8_t voidData[] = {0x01, 0xD6, 0x00, 0x01, 0x00, 0x10, 0x05, 0xF8};

    for (const uint8_t count : {CONTROL_EVENT_SIZE - 1, CONTROL_EVENT_SIZE + 1})
    {
        INFO("octets of data " << static_cast<int>(count));
        const uint8_t size = buildRequest(request, header, count);
        REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, request, lengthOf(size)) ==
                SystemBServiceResult::Response);
        REQUIRE(f.responseLength == lengthOf(sizeof(voidData)));
        CHECK(memcmp(f.response, voidData, sizeof(voidData)) == 0);
    }
    CHECK(f.host.storedLoadStates == 0);
    CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);

    // 10 octets of an event that no state takes are a write: E_SUCCESS with the state
    const uint8_t size = buildRequest(request, header, CONTROL_EVENT_SIZE);
    request[REQUEST_HEADER_SIZE] = UNKNOWN_LOAD_EVENT;
    REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, request, lengthOf(size)) ==
            SystemBServiceResult::Response);
    CHECK(f.response[FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET] == 0x00);
    CHECK(f.responseLength == lengthOf(RESPONSE_HEADER_SIZE + 1));
    CHECK(f.response[FUNCTION_PROPERTY_EXT_OUTPUT_OFFSET] == LOAD_STATE_UNLOADED);
}

// 3.4.8.4: the load event of a command reaches the host once; the response is the state, Loading (03_05_01 v01.10.01
// 4.23.2.3.2 Table 94: Start Loading in the state Unloaded)
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand of a load event reaches the host once",
          "[systemb][services][ext][function]")
{
    ExtendedFixture command;

    const uint8_t commandRequest[] = {0x01, 0xD4, 0x00, 0x01, 0x00, 0x10, 0x05, LOAD_EVENT_START,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, LOAD_STATE_LOADING};
    command.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, commandRequest, expected);

    CHECK(command.host.storedLoadStates == 1);
    CHECK(command.store.loadState(ADDRESS_TABLE) == LOAD_STATE_LOADING);
}

// KNX 03_05_01 v01.10.01 4.23.2.3.2 Table 94: the event Additional Load Controls (03h) is not allowed in the state
// Loaded and takes it to Error (03h); the command answers the new state
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand of a load event that the load state does not allow",
          "[systemb][services][ext][function]")
{
    ExtendedFixture command;
    REQUIRE(command.store.setLoadState(ADDRESS_TABLE, LOAD_STATE_LOADED));

    const uint8_t commandRequest[] = {0x01, 0xD4, 0x00, 0x01, 0x00, 0x10, 0x05, LOAD_EVENT_ADDITIONAL,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, LOAD_STATE_ERROR};
    command.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, commandRequest, expected);

    CHECK(command.store.loadState(ADDRESS_TABLE) == LOAD_STATE_ERROR);
    CHECK(command.host.storedLoadStates == 1); // the transition to Error is stored once (Table 94)
}

// 3.4.8.4: the run event Restart of a command restarts a loaded application once, like the one of a write
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand of a run event restarts a loaded application",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    const uint8_t command[] = {0x01, 0xD4, 0x00, 0x03, 0x00, 0x10, 0x06, RUN_EVENT_RESTART,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xD6, 0x00, 0x03, 0x00, 0x10, 0x06, 0x00, CONTROL_STATE_RUNNING};
    f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command, expected);

    CHECK(f.host.restarts == 1);
    CHECK(f.host.restartType == RestartType::Basic);
}

// 3.4.8.3 Figure 65, response fits in max_apdu_length: the largest response of the APDU is answered with its
// output data, one octet more is E_LENGTH_EXCEEDS_MAX_APDU_LENGTH (F4h) without data. The function of the test does
// not check the room, it reports the length of its input: the F4h is the answer of the service
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand with output data at and over the largest APDU",
          "[systemb][services][ext][function]")
{
    ExtendedFixture f;
    const uint8_t header[REQUEST_HEADER_SIZE] = {0x01, 0xD4, 0xC3, 0x51, 0x00, 0x10, 0x36};
    uint8_t request[APDU_SIZE] = {};

    // the function answers its input data: the request has the octets of the response less the Return Code
    const uint8_t size = buildRequest(request, header, OUTPUT_CAPACITY);
    REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, request, lengthOf(size)) ==
            SystemBServiceResult::Response);
    CHECK(f.responseLength == SBLIB_MAX_APDU_LENGTH);
    CHECK(f.response[FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET] == 0x00);
    CHECK(f.response[APDU_SIZE - 1] == FILL_OCTET);

    const uint8_t over = buildRequest(request, header, OUTPUT_CAPACITY + 1);
    REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, request, lengthOf(over)) ==
            SystemBServiceResult::Response);
    CHECK(f.responseLength == lengthOf(RESPONSE_HEADER_SIZE));
    CHECK(f.response[FUNCTION_PROPERTY_EXT_RETURN_CODE_OFFSET] == 0xF4);
}
