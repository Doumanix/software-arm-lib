/*
 * Tests of the write guard of SystemBServices (build option SBLIB_SYSTEMB_WRITE_GUARD) for the extended services and
 * the function property services: a request that would change the device asks SystemBHost::writeAllowed() once, right
 * before its effect; a refused one changes nothing and is answered E_ACCESS_DENIED (the unconfirmed write without a
 * response). A faulty request and a read never ask. The requests and responses are APDUs from the TPCI octet on (KNX
 * 03_03_07 v02.01.01, the figures are named at each case). Built with the CMake option
 * SBLIB_SYSTEMB_EXTENDED_SERVICES, runs in the host test of the core with the write guard
 * (systemb-write-guard-test_x64).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    using Octets = std::vector<uint8_t>;

    constexpr uint8_t TPCI_EXT = 0x01;
    constexpr uint8_t TPCI_OLD = 0x03;
    constexpr uint8_t APCI_EXT_WRITE_CON = 0xCE;
    constexpr uint8_t APCI_EXT_WRITE_CON_RESPONSE = 0xCF;
    constexpr uint8_t APCI_EXT_WRITE_UN_CON = 0xD0;
    constexpr uint8_t APCI_EXT_FUNCTION_COMMAND = 0xD4;
    constexpr uint8_t APCI_EXT_FUNCTION_STATE_READ = 0xD5;
    constexpr uint8_t APCI_EXT_FUNCTION_RESPONSE = 0xD6;
    constexpr uint8_t USER_TYPE_HIGH = 0xC3; //!< the object type 50001 of the user interface object
    constexpr uint8_t USER_TYPE_LOW = 0x51;
    constexpr uint8_t DEVICE_TYPE_HIGH = 0x00;
    constexpr uint8_t DEVICE_TYPE_LOW = 0x00;
    constexpr uint8_t INSTANCE_1_ID_HIGH_0 = 0x10; //!< instance 1 of the object, the property id has no high bits
    constexpr uint8_t INSTANCE_HIGH = 0x00;
    constexpr auto PID_PROGMODE_OCTET = static_cast<uint8_t>(PID_PROGMODE);
    constexpr uint8_t ONE_ELEMENT = 0x01;
    constexpr uint8_t NO_ELEMENT = 0x00;
    constexpr uint8_t START_HIGH = 0x00;
    constexpr uint8_t START_LOW = 0x01;
    constexpr uint8_t RANGE_WRITTEN = 0x05;
    constexpr uint8_t RANGE_BELOW_MIN = 0x00;
    constexpr uint8_t FUNCTION_INPUT = 0x01;
    constexpr uint8_t NOT_THERE_TYPE_LOW = 0x0F;
    constexpr auto PID_TABLE_OCTET = static_cast<uint8_t>(PID_TABLE);
    constexpr uint8_t PID_FUNCTION_OCTET = PID_FUNCTION_TEST;
    constexpr uint8_t APCI_HIGH_Pos = 8;
    constexpr uint8_t APCI_MEMORY_EXT_WRITE_LOW = 0xFB; //!< A_MemoryExtended_Write, 3.4.9.2 Figure 69
    constexpr uint8_t APCI_MEMORY_EXT_WRITE_RESPONSE_LOW = 0xFC;
    constexpr uint8_t ADDRESS_HIGH_Pos = 16;
    constexpr uint8_t ADDRESS_MIDDLE_Pos = 8;

    /// The request A_PropertyExtValue_WriteCon or _WriteUnCon (3.4.5.2, 3.4.5.3) from the TPCI octet on
    Octets writeRequest(const uint8_t apci, const uint8_t typeHigh, const uint8_t typeLow, const uint8_t propertyId,
                        const uint8_t count, const Octets& data)
    {
        Octets request = {TPCI_EXT,   apci,  typeHigh,   typeLow,  INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0,
                          propertyId, count, START_HIGH, START_LOW};
        request.insert(request.end(), data.begin(), data.end());
        return request;
    }

    /// The response A_PropertyExtValue_WriteConRes (3.4.5.2 Figure 52)
    Octets writeResponse(const uint8_t typeHigh, const uint8_t typeLow, const uint8_t propertyId, const uint8_t count,
                         const uint8_t returnCode)
    {
        return {TPCI_EXT,      APCI_EXT_WRITE_CON_RESPONSE,
                typeHigh,      typeLow,
                INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0,
                propertyId,    count,
                START_HIGH,    START_LOW,
                returnCode};
    }

    /// The request A_FunctionPropertyExtCommand or _State_Read (3.4.8.1, 3.4.8.2) of the property @p propertyId of the
    /// object type @p typeHigh, @p typeLow, with one octet of input data
    Octets functionRequest(const uint8_t apci, const uint8_t typeHigh = USER_TYPE_HIGH,
                           const uint8_t typeLow = USER_TYPE_LOW, const uint8_t propertyId = PID_FUNCTION_OCTET)
    {
        return {TPCI_EXT, apci, typeHigh, typeLow, INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0, propertyId, FUNCTION_INPUT};
    }

    /// The response A_FunctionPropertyExtState_Response (3.4.8.3 Figure 64) with the Return Code and no output data
    Octets functionResponse(const uint8_t returnCode)
    {
        return {TPCI_EXT,      APCI_EXT_FUNCTION_RESPONSE, USER_TYPE_HIGH,     USER_TYPE_LOW,
                INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0,       PID_FUNCTION_OCTET, returnCode};
    }

    /// @return the response of the last request of @p f, empty if there is none
    template<class Fixture>
    Octets answer(const Fixture& f, const SystemBServiceResult result)
    {
        if (result != SystemBServiceResult::Response)
        {
            return {};
        }
        return Octets(f.response, f.response + f.responseLength + 1);
    }

    /// The request A_FunctionPropertyCommand or _State_Read (3.4.7.1, 3.4.7.2) of the function test property
    Octets oldFunctionRequest(const ApciCommand apci, const uint8_t propertyId = PID_FUNCTION_OCTET)
    {
        return {static_cast<uint8_t>(apci >> APCI_HIGH_Pos), static_cast<uint8_t>(apci), FIRST_USER_OBJECT, propertyId,
                FUNCTION_INPUT};
    }

    /// The response A_FunctionPropertyState_Response (3.4.7.3) with the Return Code and the output data
    Octets oldFunctionResponse(const uint8_t returnCode, const Octets& output = {})
    {
        Octets response = {static_cast<uint8_t>(APCI_FUNCTIONPROPERTY_STATE_RESPONSE_PDU >> APCI_HIGH_Pos),
                           static_cast<uint8_t>(APCI_FUNCTIONPROPERTY_STATE_RESPONSE_PDU), FIRST_USER_OBJECT,
                           PID_FUNCTION_OCTET, returnCode};
        response.insert(response.end(), output.begin(), output.end());
        return response;
    }

    /// A_MemoryExtended_Write from the TPCI octet on (3.4.9.2 Figure 69): the number, the 24 bit address, the data
    Octets memoryWriteRequest(const uint8_t count, const uint32_t address, const Octets& data)
    {
        Octets request = {TPCI_EXT,
                          APCI_MEMORY_EXT_WRITE_LOW,
                          count,
                          static_cast<uint8_t>(address >> ADDRESS_HIGH_Pos),
                          static_cast<uint8_t>(address >> ADDRESS_MIDDLE_Pos),
                          static_cast<uint8_t>(address)};
        request.insert(request.end(), data.begin(), data.end());
        return request;
    }

    /// A_MemoryExtended_Write_Response (3.4.9.2 Figure 71): the Return Code and the address of the request
    Octets memoryWriteResponse(const uint8_t returnCode, const uint32_t address)
    {
        return {TPCI_EXT,
                APCI_MEMORY_EXT_WRITE_RESPONSE_LOW,
                returnCode,
                static_cast<uint8_t>(address >> ADDRESS_HIGH_Pos),
                static_cast<uint8_t>(address >> ADDRESS_MIDDLE_Pos),
                static_cast<uint8_t>(address)};
    }

    constexpr uint32_t MEMORY_ADDRESS = HOST_MEMORY_START;
    constexpr uint8_t MEMORY_COUNT = 2;
    constexpr uint8_t MEMORY_VALUE_0 = 0xA5;
    constexpr uint8_t MEMORY_VALUE_1 = 0x5A;
    constexpr uint32_t MEMORY_BEHIND = 0x01000000; //!< behind the 24 bit address space
    constexpr size_t MEMORY_OFFSET_1 = 1;

    // the address table object (object type 1) with PID_LOAD_STATE_CONTROL (PDT_CONTROL), which a load event changes
    constexpr uint8_t ADDRESS_TABLE_TYPE_LOW = 0x01;
    constexpr auto PID_LOAD_STATE_CONTROL_OCTET = static_cast<uint8_t>(PID_LOAD_STATE_CONTROL);

    /// The request A_FunctionPropertyExtCommand of the load state control of the address table with the load event
    /// Start Loading (3.4.8.4, 03_05_01 4.2.5: the 10 octets of a Load Control)
    Octets loadEventRequest()
    {
        Octets request = {TPCI_EXT,
                          APCI_EXT_FUNCTION_COMMAND,
                          DEVICE_TYPE_HIGH,
                          ADDRESS_TABLE_TYPE_LOW,
                          INSTANCE_HIGH,
                          INSTANCE_1_ID_HIGH_0,
                          PID_LOAD_STATE_CONTROL_OCTET,
                          LOAD_EVENT_START};
        request.resize(request.size() + CONTROL_EVENT_SIZE - 1, 0);
        return request;
    }

    /// The response of the load state control of the address table: the Return Code and the state, if there is one
    Octets loadStateResponse(const uint8_t returnCode, const Octets& state)
    {
        Octets response = {TPCI_EXT,
                           APCI_EXT_FUNCTION_RESPONSE,
                           DEVICE_TYPE_HIGH,
                           ADDRESS_TABLE_TYPE_LOW,
                           INSTANCE_HIGH,
                           INSTANCE_1_ID_HIGH_0,
                           PID_LOAD_STATE_CONTROL_OCTET,
                           returnCode};
        response.insert(response.end(), state.begin(), state.end());
        return response;
    }
} // namespace

// 3.4.5.2: A_PropertyExtValue_WriteCon to PID_RANGE of the user object (TSSJ 4.2.12) is answered with nr_of_elem and
// the Return Code; a write that the host refuses is E_ACCESS_DENIED with nr_of_elem 0
TEST_CASE("SystemBServices write guard A_PropertyExtValue_WriteCon", "[systemb][services][ext][write-guard]")
{
    ExtendedFixture f;
    const Octets write =
            writeRequest(APCI_EXT_WRITE_CON, USER_TYPE_HIGH, USER_TYPE_LOW, PID_RANGE, ONE_ELEMENT, {RANGE_WRITTEN});

    SECTION("allowed: written, asked once")
    {
        CHECK(answer(f, f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write.data(), lengthOf(write.size()))) ==
              writeResponse(USER_TYPE_HIGH, USER_TYPE_LOW, PID_RANGE, ONE_ELEMENT, RETURN_CODE_SUCCESS));
        CHECK(f.firstHandler.range == RANGE_WRITTEN);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: E_ACCESS_DENIED, nothing is written, asked once")
    {
        f.host.writesAllowed = false;
        CHECK(answer(f, f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write.data(), lengthOf(write.size()))) ==
              writeResponse(USER_TYPE_HIGH, USER_TYPE_LOW, PID_RANGE, NO_ELEMENT, RETURN_CODE_ACCESS_DENIED));
        CHECK(f.firstHandler.writes == 0);
        CHECK(f.firstHandler.range == RANGE_MIN);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("a property that is not write enabled: E_ACCESS_READ_ONLY, the host is not asked")
    {
        const Octets readOnly = writeRequest(APCI_EXT_WRITE_CON, USER_TYPE_HIGH, USER_TYPE_LOW, PID_TABLE_OCTET,
                                             ONE_ELEMENT, {RANGE_WRITTEN});
        CHECK(answer(f, f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, readOnly.data(), lengthOf(readOnly.size()))) ==
              writeResponse(USER_TYPE_HIGH, USER_TYPE_LOW, PID_TABLE_OCTET, NO_ELEMENT, RETURN_CODE_READ_ONLY));
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("an object type that is not there: E_ADDRESS_VOID, the host is not asked")
    {
        const Octets notThere = writeRequest(APCI_EXT_WRITE_CON, DEVICE_TYPE_HIGH, NOT_THERE_TYPE_LOW,
                                             PID_PROGMODE_OCTET, ONE_ELEMENT, {RANGE_WRITTEN});
        CHECK(answer(f, f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, notThere.data(), lengthOf(notThere.size()))) ==
              writeResponse(DEVICE_TYPE_HIGH, NOT_THERE_TYPE_LOW, PID_PROGMODE_OCTET, NO_ELEMENT, RETURN_CODE_VOID));
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the start index: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write.data(), lengthOf(write.size() - 4)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }

    // the range of the value is checked by the handler of the property inside extValueWrite(), like the length and the
    // range of a write of A_PropertyValue_Write inside valueWrite(): the host is asked, nothing is written
    SECTION("a value that the handler refuses: asked once, the handler refuses, nothing is written")
    {
        const Octets below = writeRequest(APCI_EXT_WRITE_CON, USER_TYPE_HIGH, USER_TYPE_LOW, PID_RANGE, ONE_ELEMENT,
                                          {RANGE_BELOW_MIN});
        CHECK(answer(f, f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, below.data(), lengthOf(below.size()))) ==
              writeResponse(USER_TYPE_HIGH, USER_TYPE_LOW, PID_RANGE, NO_ELEMENT, RETURN_CODE_DATA_MIN));
        CHECK(f.firstHandler.range == RANGE_MIN);
        CHECK(f.host.writeQuestions == 1);
    }
}

// 3.4.5.3: A_PropertyExtValue_WriteUnCon has no response, neither for a write nor for one that the host refuses
TEST_CASE("SystemBServices write guard A_PropertyExtValue_WriteUnCon", "[systemb][services][ext][write-guard]")
{
    ExtendedFixture f;
    const Octets write =
            writeRequest(APCI_EXT_WRITE_UN_CON, USER_TYPE_HIGH, USER_TYPE_LOW, PID_RANGE, ONE_ELEMENT, {RANGE_WRITTEN});

    SECTION("allowed: written, asked once")
    {
        CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write.data(), lengthOf(write.size())) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.firstHandler.range == RANGE_WRITTEN);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: nothing is written, no response, asked once")
    {
        f.host.writesAllowed = false;
        CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write.data(), lengthOf(write.size())) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.firstHandler.writes == 0);
        CHECK(f.firstHandler.range == RANGE_MIN);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("a property that is not write enabled: ignored, the host is not asked")
    {
        const Octets readOnly = writeRequest(APCI_EXT_WRITE_UN_CON, USER_TYPE_HIGH, USER_TYPE_LOW, PID_TABLE_OCTET,
                                             ONE_ELEMENT, {RANGE_WRITTEN});
        CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, readOnly.data(), lengthOf(readOnly.size())) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the start index: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, write.data(), lengthOf(write.size() - 4)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// 3.4.8.1: A_FunctionPropertyExtCommand calls the function; a command that the host refuses is answered with
// E_ACCESS_DENIED and no output data, and the function is not called. 3.4.8.2:
// A_FunctionPropertyExtState_Read only reads, so it never asks
TEST_CASE("SystemBServices write guard A_FunctionPropertyExtCommand", "[systemb][services][ext][write-guard]")
{
    ExtendedFixture f;
    const Octets command = functionRequest(APCI_EXT_FUNCTION_COMMAND);

    SECTION("allowed: the function is called, asked once")
    {
        const Octets response =
                answer(f, f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command.data(), lengthOf(command.size())));
        REQUIRE(response.size() > 1);
        CHECK(response[response.size() - 2] == RETURN_CODE_SUCCESS);
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: E_ACCESS_DENIED without data, the function is not called, asked once")
    {
        f.host.writesAllowed = false;
        CHECK(answer(f, f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command.data(), lengthOf(command.size()))) ==
              functionResponse(RETURN_CODE_ACCESS_DENIED));
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("the state read of a refusing host: the function is called, the host is not asked")
    {
        f.host.writesAllowed = false;
        const Octets stateRead = functionRequest(APCI_EXT_FUNCTION_STATE_READ);
        REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, stateRead.data(), lengthOf(stateRead.size())) ==
                SystemBServiceResult::Response);
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::StateRead);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a property that is no function: E_DATA_TYPE_CONFLICT, the host is not asked")
    {
        const Octets noFunction =
                functionRequest(APCI_EXT_FUNCTION_COMMAND, USER_TYPE_HIGH, USER_TYPE_LOW, PID_TABLE_OCTET);
        REQUIRE(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, noFunction.data(), lengthOf(noFunction.size())) ==
                SystemBServiceResult::Response);
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("an object that is not there: E_ADDRESS_VOID, the host is not asked")
    {
        const Octets notThere =
                functionRequest(APCI_EXT_FUNCTION_COMMAND, DEVICE_TYPE_HIGH, NOT_THERE_TYPE_LOW, PID_FUNCTION_OCTET);
        const Octets response = answer(
                f, f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, notThere.data(), lengthOf(notThere.size())));
        REQUIRE(response.size() > 1);
        CHECK(response[response.size() - 1] == RETURN_CODE_VOID);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the input data octets: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command.data(), lengthOf(command.size() - 4)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// 3.4.7.1: the old A_FunctionPropertyCommand and 3.4.7.2 the State_Read, as the extended services
TEST_CASE("SystemBServices write guard A_FunctionPropertyCommand", "[systemb][services][function][write-guard]")
{
    ExtendedFixture f;
    const Octets command = oldFunctionRequest(APCI_FUNCTIONPROPERTY_COMMAND_PDU);

    SECTION("allowed: the function is called, asked once")
    {
        // the function answers its input data as output data
        CHECK(answer(f, f.request(APCI_FUNCTIONPROPERTY_COMMAND_PDU, command.data(), lengthOf(command.size()))) ==
              oldFunctionResponse(RETURN_CODE_SUCCESS, {FUNCTION_INPUT}));
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: E_ACCESS_DENIED without data, the function is not called, asked once")
    {
        f.host.writesAllowed = false;
        CHECK(answer(f, f.request(APCI_FUNCTIONPROPERTY_COMMAND_PDU, command.data(), lengthOf(command.size()))) ==
              oldFunctionResponse(RETURN_CODE_ACCESS_DENIED));
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("the state read of a refusing host: the function is called, the host is not asked")
    {
        f.host.writesAllowed = false;
        const Octets stateRead = oldFunctionRequest(APCI_FUNCTIONPROPERTY_STATE_READ_PDU);
        REQUIRE(f.request(APCI_FUNCTIONPROPERTY_STATE_READ_PDU, stateRead.data(), lengthOf(stateRead.size())) ==
                SystemBServiceResult::Response);
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a property that is no function: no Return Code, the host is not asked")
    {
        const Octets noFunction = oldFunctionRequest(APCI_FUNCTIONPROPERTY_COMMAND_PDU, PID_TABLE_OCTET);
        REQUIRE(f.request(APCI_FUNCTIONPROPERTY_COMMAND_PDU, noFunction.data(), lengthOf(noFunction.size())) ==
                SystemBServiceResult::Response);
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the property id: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_FUNCTIONPROPERTY_COMMAND_PDU, command.data(), lengthOf(command.size() - 2)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// 3.4.9.2: A_MemoryExtended_Write is answered with the Return Code and the address; a write that the host refuses is
// E_ACCESS_DENIED and changes nothing
TEST_CASE("SystemBServices write guard A_MemoryExtended_Write", "[systemb][services][ext][memory][write-guard]")
{
    ServicesFixture f;
    const Octets write = memoryWriteRequest(MEMORY_COUNT, MEMORY_ADDRESS, {MEMORY_VALUE_0, MEMORY_VALUE_1});

    SECTION("allowed: written, asked once")
    {
        CHECK(answer(f, f.request(APCI_MEMORY_EXT_WRITE_PDU, write.data(), lengthOf(write.size()))) ==
              memoryWriteResponse(RETURN_CODE_SUCCESS, MEMORY_ADDRESS));
        CHECK(f.host.memory[0] == MEMORY_VALUE_0);
        CHECK(f.host.memory[MEMORY_OFFSET_1] == MEMORY_VALUE_1);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: E_ACCESS_DENIED, nothing is written, asked once")
    {
        f.host.writesAllowed = false;
        CHECK(answer(f, f.request(APCI_MEMORY_EXT_WRITE_PDU, write.data(), lengthOf(write.size()))) ==
              memoryWriteResponse(RETURN_CODE_ACCESS_DENIED, MEMORY_ADDRESS));
        CHECK(f.host.memory[0] == 0);
        CHECK(f.host.memory[MEMORY_OFFSET_1] == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("a number that is not the number of the data octets: E_ERROR, the host is not asked")
    {
        const Octets mismatch = memoryWriteRequest(MEMORY_COUNT + 1, MEMORY_ADDRESS, {MEMORY_VALUE_0, MEMORY_VALUE_1});
        CHECK(answer(f, f.request(APCI_MEMORY_EXT_WRITE_PDU, mismatch.data(), lengthOf(mismatch.size()))) ==
              memoryWriteResponse(RETURN_CODE_ERROR, MEMORY_ADDRESS));
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("the number 0: E_ERROR, the host is not asked")
    {
        const Octets none = memoryWriteRequest(0, MEMORY_ADDRESS, {});
        CHECK(answer(f, f.request(APCI_MEMORY_EXT_WRITE_PDU, none.data(), lengthOf(none.size()))) ==
              memoryWriteResponse(RETURN_CODE_ERROR, MEMORY_ADDRESS));
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a range behind the address space: E_ADDRESS_VOID, the host is not asked")
    {
        const Octets behind = memoryWriteRequest(MEMORY_COUNT, MEMORY_BEHIND - 1, {MEMORY_VALUE_0, MEMORY_VALUE_1});
        CHECK(answer(f, f.request(APCI_MEMORY_EXT_WRITE_PDU, behind.data(), lengthOf(behind.size()))) ==
              memoryWriteResponse(RETURN_CODE_VOID, MEMORY_BEHIND - 1));
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the address: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_MEMORY_EXT_WRITE_PDU, write.data(), lengthOf(write.size() - 4)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// 3.4.8.4: A_FunctionPropertyExtCommand to a PDT_CONTROL property carries out the load event; a command that the host
// refuses is E_ACCESS_DENIED without the state, and the load state stays. The state read of the property reads only
TEST_CASE("SystemBServices write guard A_FunctionPropertyExtCommand to a PDT_CONTROL property",
          "[systemb][services][ext][function][write-guard]")
{
    ExtendedFixture f;
    const Octets command = loadEventRequest();

    SECTION("allowed: the load event is carried out, asked once")
    {
        CHECK(answer(f, f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command.data(), lengthOf(command.size()))) ==
              loadStateResponse(RETURN_CODE_SUCCESS, {LOAD_STATE_LOADING}));
        CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_LOADING);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: E_ACCESS_DENIED, the load state stays, asked once")
    {
        f.host.writesAllowed = false;
        CHECK(answer(f, f.request(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, command.data(), lengthOf(command.size()))) ==
              loadStateResponse(RETURN_CODE_ACCESS_DENIED, {}));
        CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("the state read of a refusing host: the state is read, the host is not asked")
    {
        f.host.writesAllowed = false;
        const Octets stateRead = {TPCI_EXT,
                                  APCI_EXT_FUNCTION_STATE_READ,
                                  DEVICE_TYPE_HIGH,
                                  ADDRESS_TABLE_TYPE_LOW,
                                  INSTANCE_HIGH,
                                  INSTANCE_1_ID_HIGH_0,
                                  PID_LOAD_STATE_CONTROL_OCTET};
        CHECK(answer(f, f.request(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, stateRead.data(),
                                  lengthOf(stateRead.size()))) ==
              loadStateResponse(RETURN_CODE_SUCCESS, {LOAD_STATE_UNLOADED}));
        CHECK(f.host.writeQuestions == 0);
    }
}
