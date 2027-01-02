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
