/*
 * Tests of the function property services of SystemBServices with the extended services, the coupler services and the
 * write guard built together (KNX 03_03_07 v02.01.01 3.4.7.1, 3.4.7.2, 3.4.8.1, 3.4.8.2), as the core of a KNXnet/IP
 * router is built: a command asks SystemBHost::writeAllowed() exactly once, a refused one is answered E_ACCESS_DENIED
 * without output data and the function is not called, a state read never asks. The requests and responses are APDUs
 * from the TPCI octet on. Runs in the host test of the core with the coupler services (systemb-coupler-test_x64),
 * built with the CMake option SBLIB_SYSTEMB_EXTENDED_SERVICES.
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

#if defined(SBLIB_SYSTEMB_EXTENDED_SERVICES) && defined(SBLIB_SYSTEMB_COUPLER_SERVICES) && \
        defined(SBLIB_SYSTEMB_WRITE_GUARD)

using namespace systemBServicesExtendedFixture;

namespace
{
    constexpr uint8_t TPCI_EXT = 0x01;
    constexpr uint8_t TPCI_OLD = 0x02; //!< the bits 9 and 8 of the APCI 2C7h
    constexpr uint8_t APCI_EXT_COMMAND = 0xD4;
    constexpr uint8_t APCI_EXT_STATE_READ = 0xD5;
    constexpr uint8_t APCI_EXT_STATE_RESPONSE = 0xD6;
    constexpr uint8_t APCI_OLD_COMMAND = 0xC7;
    constexpr uint8_t APCI_OLD_STATE_READ = 0xC8;
    constexpr uint8_t APCI_OLD_STATE_RESPONSE = 0xC9;
    constexpr uint8_t USER_TYPE_HIGH = 0xC3; //!< the object type 50001 of the user interface object
    constexpr uint8_t USER_TYPE_LOW = 0x51;
    constexpr uint8_t INSTANCE_HIGH = 0x00;
    constexpr uint8_t INSTANCE_1_ID_HIGH_0 = 0x10; //!< instance 1 of the object, the property id has no high bits
    constexpr uint8_t PID_FUNCTION_OCTET = PID_FUNCTION_TEST;
    constexpr uint8_t INPUT = 0x01; //!< the input data of the function, which it answers as output data

    /// The request of an extended function property service of the function property of the first user object
    constexpr uint8_t EXT_REQUEST[] = {TPCI_EXT,      APCI_EXT_COMMAND,     USER_TYPE_HIGH,     USER_TYPE_LOW,
                                       INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0, PID_FUNCTION_OCTET, INPUT};
    constexpr uint8_t EXT_STATE_REQUEST[] = {TPCI_EXT,      APCI_EXT_STATE_READ,  USER_TYPE_HIGH,     USER_TYPE_LOW,
                                             INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0, PID_FUNCTION_OCTET, INPUT};
    /// The same for the old services: the object is addressed by its index
    constexpr uint8_t OLD_REQUEST[] = {TPCI_OLD, APCI_OLD_COMMAND, FIRST_USER_OBJECT, PID_FUNCTION_OCTET, INPUT};
    constexpr uint8_t OLD_STATE_REQUEST[] = {TPCI_OLD, APCI_OLD_STATE_READ, FIRST_USER_OBJECT, PID_FUNCTION_OCTET,
                                             INPUT};

    /// The response of the function of the test: the Return Code and the input data as output data
    constexpr uint8_t EXT_ALLOWED[] = {TPCI_EXT,      APCI_EXT_STATE_RESPONSE, USER_TYPE_HIGH,     USER_TYPE_LOW,
                                       INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0,    PID_FUNCTION_OCTET, 0x00, INPUT};
    constexpr uint8_t EXT_REFUSED[] = {TPCI_EXT,      APCI_EXT_STATE_RESPONSE, USER_TYPE_HIGH,     USER_TYPE_LOW,
                                       INSTANCE_HIGH, INSTANCE_1_ID_HIGH_0,    PID_FUNCTION_OCTET,
                                       RETURN_CODE_ACCESS_DENIED};
    constexpr uint8_t OLD_ALLOWED[] = {TPCI_OLD, APCI_OLD_STATE_RESPONSE, FIRST_USER_OBJECT, PID_FUNCTION_OCTET, 0x00,
                                       INPUT};
    constexpr uint8_t OLD_REFUSED[] = {TPCI_OLD, APCI_OLD_STATE_RESPONSE, FIRST_USER_OBJECT, PID_FUNCTION_OCTET,
                                       RETURN_CODE_ACCESS_DENIED};
} // namespace

// A_FunctionPropertyExtCommand: one question, the function is called; refused: E_ACCESS_DENIED, no call, one question
TEST_CASE("SystemBServices A_FunctionPropertyExtCommand with the coupler services and the write guard",
          "[systemb][services][ext][function][coupler][write-guard]")
{
    ExtendedFixture f;

    SECTION("allowed")
    {
        f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, EXT_REQUEST, EXT_ALLOWED);
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::Command);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused")
    {
        f.host.writesAllowed = false;
        f.exchange(APCI_FUNCTION_PROPERTY_EXT_COMMAND_PDU, EXT_REQUEST, EXT_REFUSED);
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.host.writeQuestions == 1);
    }
}

// A_FunctionPropertyCommand: the same for the old service
TEST_CASE("SystemBServices A_FunctionPropertyCommand with the coupler services and the write guard",
          "[systemb][services][function][coupler][write-guard]")
{
    ExtendedFixture f;

    SECTION("allowed")
    {
        f.exchange(APCI_FUNCTIONPROPERTY_COMMAND_PDU, OLD_REQUEST, OLD_ALLOWED);
        CHECK(f.firstHandler.functionCalls == 1);
        CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::Command);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused")
    {
        f.host.writesAllowed = false;
        f.exchange(APCI_FUNCTIONPROPERTY_COMMAND_PDU, OLD_REQUEST, OLD_REFUSED);
        CHECK(f.firstHandler.functionCalls == 0);
        CHECK(f.host.writeQuestions == 1);
    }
}

// A_FunctionPropertyExtState_Read and A_FunctionPropertyState_Read only read: the function is called and the host is
// never asked, whether it allows a write or not
TEST_CASE("SystemBServices A_FunctionPropertyState_Read with the coupler services and the write guard never asks",
          "[systemb][services][ext][function][coupler][write-guard]")
{
    ExtendedFixture f;

    for (const bool writesAllowed : {true, false})
    {
        INFO("the host allows a write: " << writesAllowed);
        f.host.writesAllowed = writesAllowed;

        f.exchange(APCI_FUNCTION_PROPERTY_EXT_STATE_READ_PDU, EXT_STATE_REQUEST, EXT_ALLOWED);
        CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::StateRead);
        f.exchange(APCI_FUNCTIONPROPERTY_STATE_READ_PDU, OLD_STATE_REQUEST, OLD_ALLOWED);
        CHECK(f.firstHandler.lastAccess == SystemBFunctionAccess::StateRead);
    }

    CHECK(f.firstHandler.functionCalls == 4);
    CHECK(f.host.writeQuestions == 0);
}

#endif
