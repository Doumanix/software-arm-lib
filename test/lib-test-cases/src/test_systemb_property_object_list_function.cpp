/*
 * Tests for the part of PropertyObjectList that the extended function property services need (KNX 03_03_07 v02.01.01
 * 3.4.8): the property of the request (3.4.8.3, Figure 65) and the call of a PDT_FUNCTION or the access to a
 * PDT_CONTROL property (3.4.8.4), with the handlers of the fixture. Built with the CMake option
 * SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/systemb/property_object_list.h>
#include <cstdint>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    constexpr uint16_t FIRST_INSTANCE = 1;
    constexpr uint16_t NO_INSTANCE = 0;
    constexpr uint16_t ADDRESS_TABLE_OBJECT_TYPE = 1;  //!< address table object, PID_LOAD_STATE_CONTROL (TSSJ 4.6.1)
    constexpr uint16_t APPLICATION_OBJECT_TYPE = 3;    //!< application program object, PID_RUN_STATE_CONTROL (4.6.1)
    constexpr uint16_t DEVICE_OBJECT_TYPE = 0;         //!< device object, PID_MANUFACTURER_ID (TSSJ 4.6.5)
    constexpr uint16_t UNKNOWN_OBJECT_TYPE = 0x000F;   //!< an object type that is not there (TSSJ 4.6.3)
    constexpr uint16_t PID_MANUFACTURER = 0x0C;
    constexpr uint16_t PID_RUN_STATE = 0x06;
    constexpr uint16_t PID_LOAD_STATE = 0x05;
    constexpr uint16_t PID_UNKNOWN = 0x03;             //!< a property that is not there (TSSJ 4.6.4)
    constexpr uint16_t PID_RUN_STATE_256 = 0x106;      //!< 106h must not be taken for 06h
    constexpr uint16_t PID_FUNCTION_TEST_256 = 0x136;  //!< 136h must not be taken for 36h
    constexpr uint8_t RESPONSE_CAPACITY = 8;           //!< output octets of the response of the test
    constexpr uint8_t INPUT_SIZE = 3;                  //!< input octets of the function of the test

    struct FunctionList : ExtendedFixture
    {
        uint8_t objectIdx = 0;
        PropertyID id = PropertyObjectList::SELECT_BY_INDEX;
        uint8_t output[RESPONSE_CAPACITY] = {};
        PropertyResponse response{output, RESPONSE_CAPACITY, 0, 0};

        SystemBReturnCode locate(const uint16_t type, const uint16_t instance, const uint16_t propertyId)
        {
            return extendedList.extFunctionLocate(static_cast<InterfaceObjectType>(type), instance, propertyId,
                                                  objectIdx, id);
        }

        SystemBReturnCode function(const SystemBFunctionAccess access, const uint8_t* data, const int dataLength)
        {
            return extendedList.extFunction(objectIdx, id, access, data, dataLength, response);
        }
    };
} // namespace

// 3.4.8.3: a property of PDT_FUNCTION or PDT_CONTROL is found by type, instance and 12 bit id
TEST_CASE("PropertyObjectList extFunctionLocate finds a function and a control property",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;

    CHECK(f.locate(USER_OBJECT_TYPE, FIRST_INSTANCE, PID_FUNCTION_TEST) == SystemBReturnCode::Success);
    CHECK(f.objectIdx == FIRST_USER_OBJECT);
    CHECK(f.id == static_cast<PropertyID>(PID_FUNCTION_TEST));

    CHECK(f.locate(APPLICATION_OBJECT_TYPE, FIRST_INSTANCE, PID_RUN_STATE) == SystemBReturnCode::Success);
    CHECK(f.objectIdx == APPLICATION_PROGRAM_1);
    CHECK(f.id == PID_RUN_STATE_CONTROL);
}

// TSSJ 4.6.5: a data property is E_DATA_TYPE_CONFLICT (FEh)
TEST_CASE("PropertyObjectList extFunctionLocate refuses a data property",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;

    CHECK(f.locate(DEVICE_OBJECT_TYPE, FIRST_INSTANCE, PID_MANUFACTURER) == SystemBReturnCode::DataTypeConflict);
    CHECK(f.locate(USER_OBJECT_TYPE, FIRST_INSTANCE, PID_RANGE) == SystemBReturnCode::DataTypeConflict);
}

// TSSJ 4.6.3, 4.6.4, 4.7.3: the object type, the instance and the property are not there, E_ADDRESS_VOID (FDh); the
// id is 12 bit, 136h is not 36h
TEST_CASE("PropertyObjectList extFunctionLocate does not find what is not there",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;

    CHECK(f.locate(UNKNOWN_OBJECT_TYPE, FIRST_INSTANCE, PID_FUNCTION_TEST) == SystemBReturnCode::AddressVoid);
    CHECK(f.locate(USER_OBJECT_TYPE, NO_INSTANCE, PID_FUNCTION_TEST) == SystemBReturnCode::AddressVoid);
    CHECK(f.locate(MODE_OBJECT_TYPE, FIRST_INSTANCE + 1, PID_MODE_FUNCTION) == SystemBReturnCode::AddressVoid);
    CHECK(f.locate(APPLICATION_OBJECT_TYPE, FIRST_INSTANCE, PID_UNKNOWN) == SystemBReturnCode::AddressVoid);
    CHECK(f.locate(APPLICATION_OBJECT_TYPE, FIRST_INSTANCE, PID_RUN_STATE_256) == SystemBReturnCode::AddressVoid);
    CHECK(f.locate(USER_OBJECT_TYPE, FIRST_INSTANCE, PID_FUNCTION_TEST_256) == SystemBReturnCode::AddressVoid);
    CHECK(f.locate(static_cast<uint16_t>(NO_HANDLER_OBJECT_TYPE), FIRST_INSTANCE, PID_FUNCTION_TEST) ==
          SystemBReturnCode::AddressVoid);
}

// 3.4.8.1, 3.4.8.2: the handler gets the access and the input data and answers its Return Code and output data
TEST_CASE("PropertyObjectList extFunction calls the handler of a function property",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(USER_OBJECT_TYPE, FIRST_INSTANCE, PID_FUNCTION_TEST) == SystemBReturnCode::Success);
    const uint8_t input[INPUT_SIZE] = {0x01, 0x02, 0x03};

    CHECK(f.function(SystemBFunctionAccess::Command, input, INPUT_SIZE) == SystemBReturnCode::Success);
    CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::Command);
    REQUIRE(f.response.length == INPUT_SIZE);
    CHECK(f.output[2] == 0x03);

    CHECK(f.function(SystemBFunctionAccess::StateRead, input, 0) == SystemBReturnCode::Success);
    CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::StateRead);
    CHECK(f.response.length == 0);
    CHECK(f.firstHandler.functionCalls == 2);
    CHECK(f.secondHandler.functionCalls == 0);
}

// 3.8.8.2: a function answers an error with data
TEST_CASE("PropertyObjectList extFunction answers a Return Code that is an error with its data",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(MODE_OBJECT_TYPE, FIRST_INSTANCE, PID_MODE_FUNCTION) == SystemBReturnCode::Success);

    // 3.8.8.2 (1): mode 3 is E_DATA_VOID (F8h) with one octet of data
    const uint8_t badMode[MODE_COMMAND_SIZE] = {0x00, 0x00, 0x03};
    CHECK(f.function(SystemBFunctionAccess::Command, badMode, MODE_COMMAND_SIZE) == SystemBReturnCode::DataVoid);
    REQUIRE(f.response.length == 1);
    CHECK(f.output[0] == MODE_SERVICE_ID);

    // 3.8.8.2 (5): a read with the service id 01h is E_COMMAND_INVALID (F2h) with the service id as data
    const uint8_t badRead[MODE_READ_SIZE] = {0x00, 0x01};
    CHECK(f.function(SystemBFunctionAccess::StateRead, badRead, MODE_READ_SIZE) ==
          SystemBReturnCode::CommandInvalid);
    REQUIRE(f.response.length == 1);
    CHECK(f.output[0] == 0x01);
    CHECK(f.modeHandler.mode == MODE_OFF);
}

// a handler that does not know the function: the default of PropertyHandler is E_COMMAND_INVALID without data
TEST_CASE("PropertyObjectList extFunction with a handler without the function",
          "[systemb][property_object_list][ext][function]")
{
    FunctionlessFixture plain;
    uint8_t output[RESPONSE_CAPACITY] = {};
    PropertyResponse response{output, RESPONSE_CAPACITY, 0, 0};
    const uint8_t input[MODE_READ_SIZE] = {0x00, 0x00};

    CHECK(plain.extendedList.extFunction(0, static_cast<PropertyID>(PID_MODE_FUNCTION),
                                         SystemBFunctionAccess::StateRead, input, MODE_READ_SIZE,
                                         response) == SystemBReturnCode::CommandInvalid);
    CHECK(response.length == 0);
}

// Figure 65: a response that does not fit is E_LENGTH_EXCEEDS_MAX_APDU_LENGTH (F4h) without data: the output data
// that fill the room are answered, a handler that reports one octet more is cut, however it does that
TEST_CASE("PropertyObjectList extFunction with output data that do not fit",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(USER_OBJECT_TYPE, FIRST_INSTANCE, PID_FUNCTION_TEST) == SystemBReturnCode::Success);
    const uint8_t input[RESPONSE_CAPACITY + 1] = {};

    CHECK(f.function(SystemBFunctionAccess::Command, input, RESPONSE_CAPACITY) == SystemBReturnCode::Success);
    CHECK(f.response.length == RESPONSE_CAPACITY);

    // the handler of the test reports the length of its input without checking it: the list cuts the response
    CHECK(f.function(SystemBFunctionAccess::Command, input, RESPONSE_CAPACITY + 1) ==
          SystemBReturnCode::LengthExceedsMaxApduLength);
    CHECK(f.response.length == 0);
}

// 3.4.8.4: a command to a PDT_CONTROL property has exactly the 10 octets of a write and answers the state it returns;
// the load event reaches the host as the one of a write does
TEST_CASE("PropertyObjectList extFunction commands a PDT_CONTROL property",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(ADDRESS_TABLE_OBJECT_TYPE, FIRST_INSTANCE, PID_LOAD_STATE) == SystemBReturnCode::Success);
    const uint8_t command[CONTROL_EVENT_SIZE + 1] = {LOAD_EVENT_START};

    CHECK(f.function(SystemBFunctionAccess::Command, command, CONTROL_EVENT_SIZE) == SystemBReturnCode::Success);
    REQUIRE(f.response.length == 1);
    CHECK(f.output[0] == LOAD_STATE_LOADING);
    CHECK(f.host.storedLoadStates == 1);
    CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_LOADING);
}

// TSSJ 4.2.10 for the function services: 9 and 11 octets are not the data of a write, E_DATA_VOID (F8h) without data
// and without effect
TEST_CASE("PropertyObjectList extFunction refuses a command to a PDT_CONTROL property with a wrong length",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(ADDRESS_TABLE_OBJECT_TYPE, FIRST_INSTANCE, PID_LOAD_STATE) == SystemBReturnCode::Success);
    const uint8_t command[CONTROL_EVENT_SIZE + 1] = {LOAD_EVENT_START};

    CHECK(f.function(SystemBFunctionAccess::Command, command, CONTROL_EVENT_SIZE - 1) == SystemBReturnCode::DataVoid);
    CHECK(f.response.length == 0);
    CHECK(f.function(SystemBFunctionAccess::Command, command, CONTROL_EVENT_SIZE + 1) == SystemBReturnCode::DataVoid);
    CHECK(f.response.length == 0);
    CHECK(f.function(SystemBFunctionAccess::Command, command, 0) == SystemBReturnCode::DataVoid);

    CHECK(f.host.storedLoadStates == 0);
    CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);
}

// a PDT_CONTROL property that is not write enabled takes no command
TEST_CASE("PropertyObjectList extFunction refuses a command to a PDT_CONTROL property that is read only",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(USER_OBJECT_TYPE, FIRST_INSTANCE, PID_READ_ONLY_CONTROL) == SystemBReturnCode::Success);
    const uint8_t command[CONTROL_EVENT_SIZE] = {};

    CHECK(f.function(SystemBFunctionAccess::Command, command, CONTROL_EVENT_SIZE) == SystemBReturnCode::AccessReadOnly);
    CHECK(f.response.length == 0);
    CHECK(f.firstHandler.writes == 0);
}

// 3.4.8.4: the state read of a PDT_CONTROL property has no data and answers the state in one octet, data are
// E_DATA_VOID (F8h)
TEST_CASE("PropertyObjectList extFunction reads the state of a PDT_CONTROL property",
          "[systemb][property_object_list][ext][function]")
{
    FunctionList f;
    REQUIRE(f.locate(ADDRESS_TABLE_OBJECT_TYPE, FIRST_INSTANCE, PID_LOAD_STATE) == SystemBReturnCode::Success);
    REQUIRE(f.store.setLoadState(ADDRESS_TABLE, LOAD_STATE_LOADED));
    const uint8_t input[1] = {0};

    CHECK(f.function(SystemBFunctionAccess::StateRead, input, 0) == SystemBReturnCode::Success);
    REQUIRE(f.response.length == 1);
    CHECK(f.output[0] == LOAD_STATE_LOADED);

    CHECK(f.function(SystemBFunctionAccess::StateRead, input, 1) == SystemBReturnCode::DataVoid);
    CHECK(f.response.length == 0);
}
