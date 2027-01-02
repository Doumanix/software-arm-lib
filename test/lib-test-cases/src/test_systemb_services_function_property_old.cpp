/*
 * Tests of SystemBServices: A_FunctionPropertyCommand and A_FunctionPropertyState_Read (KNX 03_03_07 v02.01.01 3.4.7.1
 * to 3.4.7.3, Figures 59 to 61), the services that address the object by its index. They share the call of the
 * function and the output data with the extended services, so every case runs for both services. The requests and
 * responses are APDUs from the TPCI octet on. Built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    using Octets = std::vector<uint8_t>;

    constexpr uint8_t TPCI_CONNECTIONLESS = 0x00;
    constexpr uint8_t APCI_HIGH_Pos = 8;
    constexpr uint8_t OBJECT_NOT_THERE = 0x20;
    constexpr uint8_t PID_NOT_THERE = 0x3F;
    constexpr uint8_t PID_BY_INDEX = 0x00;
    constexpr auto RUN_STATE_PID = static_cast<uint8_t>(PID_RUN_STATE_CONTROL);
    constexpr auto LOAD_STATE_PID = static_cast<uint8_t>(PID_LOAD_STATE_CONTROL);
    constexpr uint8_t MODE_NOT_SUPPORTED = 0x03;
    constexpr uint8_t MODE_SERVICE_ID_UNKNOWN = 0x01;
    constexpr uint8_t REQUEST_HEADER_SIZE = FUNCTION_PROPERTY_INPUT_OFFSET;
    constexpr uint8_t RESPONSE_HEADER_SIZE = FUNCTION_PROPERTY_OUTPUT_OFFSET;
    /// the output data that fit the response of the largest APDU
    constexpr uint8_t OUTPUT_CAPACITY = APDU_SIZE - RESPONSE_HEADER_SIZE;
    constexpr uint8_t FILL_OCTET = 0xA5;

    /// One of the two services, and the access that it makes
    struct Service
    {
        const char* name;
        ApciCommand request;
        SystemBFunctionAccess access;
    };

    constexpr Service COMMAND_SERVICE = {"A_FunctionPropertyCommand", APCI_FUNCTIONPROPERTY_COMMAND_PDU,
                                         SystemBFunctionAccess::Command};
    constexpr Service STATE_READ_SERVICE = {"A_FunctionPropertyState_Read", APCI_FUNCTIONPROPERTY_STATE_READ_PDU,
                                            SystemBFunctionAccess::StateRead};
    constexpr Service SERVICES[] = {COMMAND_SERVICE, STATE_READ_SERVICE};

    Octets apduOf(const ApciCommand apci, const uint8_t objectIdx, const uint8_t pid, const Octets& data)
    {
        Octets apdu = {static_cast<uint8_t>(TPCI_CONNECTIONLESS | (apci >> APCI_HIGH_Pos)), static_cast<uint8_t>(apci),
                       objectIdx, pid};
        apdu.insert(apdu.end(), data.begin(), data.end());
        return apdu;
    }

    /// A_FunctionPropertyState_Response with the Return Code and the output data
    Octets responseOf(const uint8_t objectIdx, const uint8_t pid, const uint8_t returnCode, const Octets& data)
    {
        Octets apdu = apduOf(APCI_FUNCTIONPROPERTY_STATE_RESPONSE_PDU, objectIdx, pid, {returnCode});
        apdu.insert(apdu.end(), data.begin(), data.end());
        return apdu;
    }

    /// A_FunctionPropertyState_Response without the Return Code and without data (3.4.7.3)
    Octets noHitOf(const uint8_t objectIdx, const uint8_t pid)
    {
        return apduOf(APCI_FUNCTIONPROPERTY_STATE_RESPONSE_PDU, objectIdx, pid, {});
    }

    /// Sends the request to the service and returns what the service answered; empty if it did not answer
    Octets ask(ExtendedFixture& f, const Service& service, const Octets& apdu)
    {
        const SystemBServiceResult result = f.request(service.request, apdu.data(), lengthOf(apdu.size()));
        if (result != SystemBServiceResult::Response)
        {
            return {};
        }
        return Octets(f.response, f.response + f.responseLength + 1);
    }
} // namespace

// 3.4.7.1: the request holds the object index, the property id and the input data; the response repeats both, has the
// Return Code and the output data of the function (the function of the user object answers its input data)
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read call a function property",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        const Octets with = {0x01, 0x02, 0x03};
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_FUNCTION_TEST, with)) ==
              responseOf(FIRST_USER_OBJECT, PID_FUNCTION_TEST, RETURN_CODE_SUCCESS, with));
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.firstHandler.lastAccess == service.access);

        // without input data the function is called all the same, and answers no output data
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_FUNCTION_TEST, {})) ==
              responseOf(FIRST_USER_OBJECT, PID_FUNCTION_TEST, RETURN_CODE_SUCCESS, {}));
        CHECK(f.firstHandler.functionCalls == 2);
    }
}

// the second object of a type has its own handler
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read reach the handler of the object index",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        CHECK(ask(f, service, apduOf(service.request, SECOND_USER_OBJECT, PID_FUNCTION_TEST, {0x07})) ==
              responseOf(SECOND_USER_OBJECT, PID_FUNCTION_TEST, RETURN_CODE_SUCCESS, {0x07}));
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.secondHandler.functionCalls == 1);
    }
}

// the Return Code of the function is the one of the response, an error comes with the data of the function (TSSJ
// 3.8.8.2 (1), (2): the mode 3 is E_DATA_VOID with one octet; 3.8.8.2 (5), (6): the service id 01h is
// E_COMMAND_INVALID)
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read answer an error of the function with its data",
          "[systemb][services][function]")
{
    ExtendedFixture f;

    const Octets unsupportedMode = {MODE_SERVICE_ID, MODE_SERVICE_ID, MODE_NOT_SUPPORTED};
    CHECK(ask(f, COMMAND_SERVICE,
              apduOf(COMMAND_SERVICE.request, MODE_OBJECT, PID_MODE_FUNCTION, unsupportedMode)) ==
          responseOf(MODE_OBJECT, PID_MODE_FUNCTION, RETURN_CODE_DATA_VOID, {MODE_SERVICE_ID}));
    CHECK(f.modeHandler.mode == MODE_OFF);

    const Octets unknownServiceId = {MODE_SERVICE_ID, MODE_SERVICE_ID_UNKNOWN};
    CHECK(ask(f, STATE_READ_SERVICE,
              apduOf(STATE_READ_SERVICE.request, MODE_OBJECT, PID_MODE_FUNCTION, unknownServiceId)) ==
          responseOf(MODE_OBJECT, PID_MODE_FUNCTION, RETURN_CODE_COMMAND_INVALID, {MODE_SERVICE_ID_UNKNOWN}));

    // and the success of the command with its one octet
    const Octets modeOn = {MODE_SERVICE_ID, MODE_SERVICE_ID, MODE_ON};
    CHECK(ask(f, COMMAND_SERVICE, apduOf(COMMAND_SERVICE.request, MODE_OBJECT, PID_MODE_FUNCTION, modeOn)) ==
          responseOf(MODE_OBJECT, PID_MODE_FUNCTION, RETURN_CODE_SUCCESS, {MODE_SERVICE_ID}));
    CHECK(f.modeHandler.mode == MODE_ON);
}

// 3.4.7.3: an object or a property that is not there is answered with the object index and the property id only: no
// Return Code, no data; no function is called
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read to an object or property that is not there",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        CHECK(ask(f, service, apduOf(service.request, OBJECT_NOT_THERE, PID_FUNCTION_TEST, {0x01})) ==
              noHitOf(OBJECT_NOT_THERE, PID_FUNCTION_TEST));
        // an object of the list without a handler counts as not there
        CHECK(ask(f, service, apduOf(service.request, SECOND_USER_OBJECT + 1, PID_FUNCTION_TEST, {0x01})) ==
              noHitOf(SECOND_USER_OBJECT + 1, PID_FUNCTION_TEST));
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_NOT_THERE, {0x01})) ==
              noHitOf(FIRST_USER_OBJECT, PID_NOT_THERE));
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.secondHandler.functionCalls == 0);
        CHECK(f.modeHandler.calls == 0);
    }
}

// 3.4.7.3: a property that is not PDT_FUNCTION has no Return Code either; the data property is neither read nor written
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read to a data property",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_TABLE, {0x01})) ==
              noHitOf(FIRST_USER_OBJECT, PID_TABLE));
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, static_cast<uint8_t>(PID_RANGE), {0x05})) ==
              noHitOf(FIRST_USER_OBJECT, static_cast<uint8_t>(PID_RANGE)));
        CHECK(f.firstHandler.reads == 0);
        CHECK(f.firstHandler.writes == 0);
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.firstHandler.range == RANGE_MIN);
    }
}

// the old services take PDT_FUNCTION only (3.4.7.1, 3.4.7.3): a PDT_CONTROL property is answered as one that is no
// function, and nothing is done with it. (3.4.8.4 names the old services for PDT_CONTROL as well; 3.4.7 has no such
// case, and the decision is the one of the older text.) The extended services keep serving PDT_CONTROL.
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read to a PDT_CONTROL property",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;
        REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

        // the run state control of the application: a restart event would restart the application
        const Octets restart = {RUN_EVENT_RESTART, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        REQUIRE(restart.size() == CONTROL_EVENT_SIZE);
        CHECK(ask(f, service, apduOf(service.request, APPLICATION_PROGRAM_1, RUN_STATE_PID, restart)) ==
              noHitOf(APPLICATION_PROGRAM_1, RUN_STATE_PID));
        CHECK(f.host.restarts == 0);

        // the load state control of the address table: a load event would change the load state
        const Octets load = {LOAD_EVENT_START, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        CHECK(ask(f, service, apduOf(service.request, ADDRESS_TABLE, LOAD_STATE_PID, load)) ==
              noHitOf(ADDRESS_TABLE, LOAD_STATE_PID));
        CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);
        CHECK(f.host.storedLoadStates == 0);

        // a PDT_CONTROL property of the user object, which no write enables
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_READ_ONLY_CONTROL, {})) ==
              noHitOf(FIRST_USER_OBJECT, PID_READ_ONLY_CONTROL));
        CHECK(f.firstHandler.functionCalls == 0);
    }
}

// the property id 0 selects a property by its index in A_PropertyDescription_Read only; here it is a property that is
// not there, whatever the object has at the index that the next octet might name
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read with the property id 0",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        CHECK(ask(f, service, apduOf(service.request, MODE_OBJECT, PID_BY_INDEX, {MODE_SERVICE_ID})) ==
              noHitOf(MODE_OBJECT, PID_BY_INDEX));
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_BY_INDEX, {0x03})) ==
              noHitOf(FIRST_USER_OBJECT, PID_BY_INDEX));
        CHECK(f.modeHandler.calls == 0);
        CHECK(f.firstHandler.functionCalls == 0);
    }
}

// a request without the octets up to the property id is ignored; the shortest one that is whole has no input data
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read that are too short",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        Octets request = apduOf(service.request, FIRST_USER_OBJECT, PID_FUNCTION_TEST, {});
        request.pop_back();
        CHECK(f.request(service.request, request.data(), lengthOf(request.size())) == SystemBServiceResult::NoResponse);
        request.pop_back();
        CHECK(f.request(service.request, request.data(), lengthOf(request.size())) == SystemBServiceResult::NoResponse);
        CHECK(f.firstHandler.functionCalls == 0);

        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_FUNCTION_TEST, {})).size() ==
              RESPONSE_HEADER_SIZE);
        CHECK(f.firstHandler.functionCalls == 1);
    }
}

// the response of the largest APDU holds output data of APDU_SIZE less the octets in front of them; one octet more is
// E_LENGTH_EXCEEDS_MAX_APDU_LENGTH (F4h) without data. The function of the test reports the length of its input, so
// that the F4h is the answer of the service
TEST_CASE("SystemBServices A_FunctionPropertyCommand and State_Read with output data at and over the largest APDU",
          "[systemb][services][function]")
{
    for (const Service& service: SERVICES)
    {
        INFO(service.name);
        ExtendedFixture f;

        const Octets fits(OUTPUT_CAPACITY, FILL_OCTET);
        const Octets answer = ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_FUNCTION_TEST, fits));
        CHECK(f.responseLength == SBLIB_MAX_APDU_LENGTH);
        CHECK(answer == responseOf(FIRST_USER_OBJECT, PID_FUNCTION_TEST, RETURN_CODE_SUCCESS, fits));

        const Octets over(OUTPUT_CAPACITY + 1, FILL_OCTET);
        CHECK(ask(f, service, apduOf(service.request, FIRST_USER_OBJECT, PID_FUNCTION_TEST, over)) ==
              responseOf(FIRST_USER_OBJECT, PID_FUNCTION_TEST, RETURN_CODE_LENGTH_EXCEEDS, {}));
        CHECK(f.firstHandler.functionCalls == 2);
    }
}

// a handler that has no function refuses: E_COMMAND_INVALID (F2h) without data, as at the extended services
TEST_CASE("SystemBServices A_FunctionPropertyCommand with a handler without the function",
          "[systemb][services][function]")
{
    FunctionlessFixture f;

    const Octets request = apduOf(APCI_FUNCTIONPROPERTY_COMMAND_PDU, 0, PID_MODE_FUNCTION, {MODE_SERVICE_ID});
    REQUIRE(f.services.processApci(APCI_FUNCTIONPROPERTY_COMMAND_PDU, request.data(), lengthOf(request.size()),
                                   f.response, f.responseLength) == SystemBServiceResult::Response);
    const Octets answer(f.response, f.response + f.responseLength + 1);
    CHECK(answer == responseOf(0, PID_MODE_FUNCTION, RETURN_CODE_COMMAND_INVALID, {}));
}
