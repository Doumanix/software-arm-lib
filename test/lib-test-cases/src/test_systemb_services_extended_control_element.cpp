/*
 * Tests of SystemBServices: A_PropertyExtValue_WriteCon and _WriteUnCon (KNX 03_03_07 v02.01.01 3.4.5.2, 3.4.5.3) at
 * the start index 0 of a PDT_CONTROL property. The element 0 of a property is its number of elements, a PDT_CONTROL
 * property has none to write: Figure 55 (3.4.5.5) answers a PDT_CONTROL property with E_DATA_TYPE_CONFLICT, as TSSJ
 * 4.2.7 does for the start index 0 with more than 2 octets. Built with the CMake option
 * SBLIB_SYSTEMB_EXTENDED_SERVICES.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_extended_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstdint>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesExtendedFixture;

namespace
{
    /// A write at the start index 0 of PID_LOAD_STATE_CONTROL (05h, address table object, type 1): the 2 octets of the
    /// number of elements, and the 10 octets of a load event
    const uint8_t LOAD_WRITE_2[] = {0x01, 0xCE, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t LOAD_WRITE_10[] = {0x01, 0xCE, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x00, LOAD_EVENT_START,
                                     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t LOAD_REFUSED[] = {0x01, 0xCF, 0x00, 0x01, 0x00, 0x10, 0x05, 0x00, 0x00, 0x00, 0xFE};
    /// the same for PID_RUN_STATE_CONTROL (06h, application program object, type 3)
    const uint8_t RUN_WRITE_2[] = {0x01, 0xCE, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t RUN_WRITE_10[] = {0x01, 0xCE, 0x00, 0x03, 0x00, 0x10, 0x06, 0x01, 0x00, 0x00, RUN_EVENT_RESTART,
                                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t RUN_REFUSED[] = {0x01, 0xCF, 0x00, 0x03, 0x00, 0x10, 0x06, 0x00, 0x00, 0x00, 0xFE};

    /// Sets @p request to the unconfirmed write (WriteUnCon) of @p write: the same request with the APCI 1D0h
    template <size_t Size>
    void unconfirmed(uint8_t (&request)[Size], const uint8_t (&write)[Size])
    {
        for (size_t idx = 0; idx < Size; idx++)
        {
            request[idx] = write[idx];
        }
        request[1] = static_cast<uint8_t>(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU);
    }
} // namespace

// the WriteCon at the start index 0 with 2 and with 10 octets is E_DATA_TYPE_CONFLICT (FEh) with nr_of_elem 0 and the
// start index of the request; the load state stays and no load event reaches the host
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon at the start index 0 of PID_LOAD_STATE_CONTROL",
          "[systemb][services][ext][control]")
{
    ExtendedFixture f;

    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, LOAD_WRITE_2, LOAD_REFUSED);
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, LOAD_WRITE_10, LOAD_REFUSED);

    CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);
    CHECK(f.host.storedLoadStates == 0);
}

// the run event Restart at the start index 0 of a loaded application: refused, the device does not restart
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon at the start index 0 of PID_RUN_STATE_CONTROL",
          "[systemb][services][ext][control]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, RUN_WRITE_2, RUN_REFUSED);
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, RUN_WRITE_10, RUN_REFUSED);

    CHECK(f.host.restarts == 0);
    CHECK(f.store.loadState(APPLICATION_PROGRAM_1) == LOAD_STATE_LOADED);
}

// the WriteUnCon at the start index 0 is not answered and has no effect (3.4.5.3: a request with a fault is ignored)
TEST_CASE("SystemBServices A_PropertyExtValue_WriteUnCon at the start index 0 of a PDT_CONTROL property",
          "[systemb][services][ext][control]")
{
    ExtendedFixture f;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    uint8_t loadUnCon2[sizeof(LOAD_WRITE_2)];
    uint8_t loadUnCon10[sizeof(LOAD_WRITE_10)];
    uint8_t runUnCon2[sizeof(RUN_WRITE_2)];
    uint8_t runUnCon10[sizeof(RUN_WRITE_10)];
    unconfirmed(loadUnCon2, LOAD_WRITE_2);
    unconfirmed(loadUnCon10, LOAD_WRITE_10);
    unconfirmed(runUnCon2, RUN_WRITE_2);
    unconfirmed(runUnCon10, RUN_WRITE_10);

    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, loadUnCon2, lengthOf(sizeof(loadUnCon2))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, loadUnCon10, lengthOf(sizeof(loadUnCon10))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, runUnCon2, lengthOf(sizeof(runUnCon2))) ==
          SystemBServiceResult::NoResponse);
    CHECK(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_UN_CON_PDU, runUnCon10, lengthOf(sizeof(runUnCon10))) ==
          SystemBServiceResult::NoResponse);

    CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);
    CHECK(f.host.storedLoadStates == 0);
    CHECK(f.host.restarts == 0);
}

// the start index 1 with the 10 octets of a load event still acts (TSSJ 4.2.1)
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon at the start index 1 of PID_LOAD_STATE_CONTROL",
          "[systemb][services][ext][control]")
{
    ExtendedFixture f;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x01, LOAD_EVENT_START,
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x01, 0x00, 0x10, 0x05, 0x01, 0x00, 0x01, 0x00};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_LOADING);
    CHECK(f.host.storedLoadStates == 1);
}

// the element 0 of a data property is left to the handler: PID_PROGMODE (0036h) of the device object takes no write of
// its number of elements, the handler refuses it, E_DATA_VOID (F8h, "the data is not valid for this receiver", 3.4.5.5)
// with nr_of_elem 0; the programming mode that was on stays on
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon at the start index 0 of a data property",
          "[systemb][services][ext][control]")
{
    ExtendedFixture f;
    f.host.programming = true;

    const uint8_t write[] = {0x01, 0xCE, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x00, 0x00, 0x00};
    const uint8_t expected[] = {0x01, 0xCF, 0x00, 0x00, 0x00, 0x10, 0x36, 0x00, 0x00, 0x00, 0xF8};
    f.exchange(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write, expected);

    const uint8_t read[] = {0x01, 0xCC, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01};
    REQUIRE(f.request(APCI_PROPERTY_EXT_VALUE_READ_PDU, read, lengthOf(sizeof(read))) ==
            SystemBServiceResult::Response);
    CHECK(f.response[PROPERTY_EXT_DATA_OFFSET] == 0x01);
}

// Figure 55 (3.4.5.5): a write to a PDT_CONTROL property is served for the element 1 with nr_of_elem 1 only (TSSJ
// 4.2.1); every other combination of the start index 0, 1 and 2 with nr_of_elem 0, 1 and 2 is E_DATA_TYPE_CONFLICT
// (FEh), also nr_of_elem 0 and the elements that are not there, with nr_of_elem 0 and the start index of the request;
// no load event reaches the host. The data have nr_of_elem * 10 octets
TEST_CASE("SystemBServices A_PropertyExtValue_WriteCon to PID_LOAD_STATE_CONTROL with each start index and number",
          "[systemb][services][ext][control]")
{
    constexpr uint8_t RESPONSE_NR_OF_ELEM = 7;
    constexpr uint8_t RESPONSE_START_LOW = 9;
    constexpr uint8_t RESPONSE_RETURN_CODE = 10;
    constexpr uint8_t ONLY_START = 1;
    constexpr uint8_t ONLY_COUNT = 1;
    constexpr uint8_t LAST_START = 2;
    constexpr uint8_t LAST_COUNT = 2;

    for (uint8_t start = 0; start <= LAST_START; start++)
    {
        for (uint8_t count = 0; count <= LAST_COUNT; count++)
        {
            INFO("start index " << static_cast<int>(start) << ", nr_of_elem " << static_cast<int>(count));
            ExtendedFixture f;

            std::vector<uint8_t> write = {0x01, 0xCE, 0x00, 0x01, 0x00, 0x10, 0x05, count, 0x00, start};
            for (uint8_t element = 0; element < count; element++)
            {
                write.push_back(LOAD_EVENT_START); // only the first event counts for the element 1
                write.insert(write.end(), CONTROL_EVENT_SIZE - 1, 0x00);
            }

            REQUIRE(f.request(APCI_PROPERTY_EXT_VALUE_WRITE_CON_PDU, write.data(), lengthOf(write.size())) ==
                    SystemBServiceResult::Response);
            CHECK(f.response[RESPONSE_START_LOW] == start);
            if ((start == ONLY_START) && (count == ONLY_COUNT))
            {
                CHECK(f.response[RESPONSE_NR_OF_ELEM] == ONLY_COUNT);
                CHECK(f.response[RESPONSE_RETURN_CODE] == 0x00);
                CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_LOADING);
            }
            else
            {
                CHECK(f.response[RESPONSE_NR_OF_ELEM] == 0);
                CHECK(f.response[RESPONSE_RETURN_CODE] == 0xFE);
                CHECK(f.store.loadState(ADDRESS_TABLE) == LOAD_STATE_UNLOADED);
                CHECK(f.host.storedLoadStates == 0);
            }
        }
    }
}
