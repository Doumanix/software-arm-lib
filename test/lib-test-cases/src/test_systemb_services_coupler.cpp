/*
 * Tests of the coupler specific services of SystemBServices (build option SBLIB_SYSTEMB_COUPLER_SERVICES):
 * A_FilterTable_Open, A_FilterTable_Read and A_FilterTable_Write (KNX 03_03_07 v02.01.01 3.6) on the Filter Table
 * Realisation Type 2 from 0200h to 21FFh (KNX 03_05_01 v01.10.01 5.2.1.2), A_NetworkParameter_Read of the router
 * object (03_03_07 v02.01.01 3.2.6, 03_05_01 v01.10.01 4.5.2.2) and the reset of the host by a Master Reset (03_05_02
 * v02.01.02 3.7.1.2). The requests and responses are APDUs from the TPCI octet on (the figures are named at each
 * case); the lengths count the octets behind the TPCI octet. The write guard is on as well, so a test sees how often
 * the host is asked. Runs in the host test of the core with the coupler services (systemb-coupler-test_x64).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/systemb/services.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    // TPCI octet with the APCI bits 9 and 8 set (03xxh): T_Data_Connected with the sequence number 0, T_Data_Individual
    // (KNX 03_03_04 v01.02.03 Figure 3); the response of the services holds the APCI bits only
    constexpr uint8_t TPCI_CONNECTED_APCI_3 = 0x43;
    constexpr uint8_t TPCI_INDIVIDUAL_APCI_3 = 0x03;
    constexpr uint8_t RESPONSE_APCI_3 = 0x03;

    // the second APCI octet of A_FilterTable_Open, _Read, _Response and _Write: 3C0h to 3C3h (03_03_07 Table 1 p. 10,
    // Figures 91 to 94)
    constexpr uint8_t FILTER_TABLE_OPEN = 0xC0;
    constexpr uint8_t FILTER_TABLE_READ = 0xC1;
    constexpr uint8_t FILTER_TABLE_RESPONSE = 0xC2;
    constexpr uint8_t FILTER_TABLE_WRITE = 0xC3;

    // the octet 021Dh with the value 01h holds the group address 0/232 (03_05_01 5.2.1.3 Example 43), the octet behind
    // it another value
    constexpr uint8_t ADDRESS_HIGH = 0x02;
    constexpr uint8_t ADDRESS_LOW = 0x1D;
    constexpr uint16_t ADDRESS = 0x021D;
    constexpr uint8_t VALUE_0 = 0x01;
    constexpr uint8_t VALUE_1 = 0x80;
    constexpr uint8_t TWO_OCTETS = 2;

    // the first and the last octet of the table and the octets in front of and behind it (03_05_01 5.2.1.2)
    constexpr uint8_t FIRST_HIGH = 0x02;
    constexpr uint8_t FIRST_LOW = 0x00;
    constexpr uint8_t LAST_HIGH = 0x21;
    constexpr uint8_t LAST_LOW = 0xFF;
    constexpr uint8_t IN_FRONT_HIGH = 0x01;
    constexpr uint8_t IN_FRONT_LOW = 0xFF;
    constexpr uint8_t BEHIND_HIGH = 0x22;
    constexpr uint8_t BEHIND_LOW = 0x00;

    /// A larger number is answered with the number 0: more than Maximum APDU Length - 4 (03_03_07 3.6.2 Error
    /// handling), the Maximum APDU Length of the lib
    constexpr uint8_t MAX_NUMBER = SBLIB_MAX_APDU_LENGTH - 4;

    /// The request @p apdu of @p size octets to the services of @p f
    SystemBServiceResult send(ServicesFixture& f, const ApciCommand apciCmd, const uint8_t* apdu, const size_t size)
    {
        return f.request(apciCmd, apdu, lengthOf(size));
    }

    /// The response of @p f is the A_FilterTable_Response with the number 0 and no data for @p high and @p low
    void requireNumberZero(const ServicesFixture& f, const uint8_t high, const uint8_t low)
    {
        const uint8_t expected[] = {RESPONSE_APCI_3, FILTER_TABLE_RESPONSE, 0, high, low};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
    }

    /// @return true if the octets at ADDRESS of the table of @p f are unchanged (00h)
    bool tableUnchanged(const ServicesFixture& f)
    {
        return (f.host.filterTable[ADDRESS - FILTER_TABLE_START] == 0) &&
               (f.host.filterTable[ADDRESS - FILTER_TABLE_START + 1] == 0);
    }
} // namespace

// KNX 03_03_07 3.6.1 Figure 91: A_FilterTable_Open (03C0h), no response in either mode; new implementations may ignore
// it (footnotes 26 and 29), so it changes nothing and doesn't ask the host
TEST_CASE("SystemBServices A_FilterTable_Open", "[systemb][services][coupler]")
{
    ServicesFixture f;
    f.setVerifyMode();

    SECTION("connected: no response, nothing changes")
    {
        const uint8_t open[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_OPEN};
        CHECK(send(f, APCI_FILTER_TABLE_OPEN_PDU, open, sizeof(open)) == SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
        CHECK(f.host.filterTableWrites == 0);
        CHECK(f.host.storedLoadStates == 0);
    }

    SECTION("connectionless: no reaction")
    {
        const uint8_t open[] = {TPCI_INDIVIDUAL_APCI_3, FILTER_TABLE_OPEN};
        CHECK(send(f, APCI_FILTER_TABLE_OPEN_PDU, open, sizeof(open)) == SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// KNX 03_03_07 3.6.2 Figures 92 and 93: A_FilterTable_Read (03C1h, number, filter_table_address), answered by
// A_FilterTable_Response (03C2h, number, filter_table_address, data); a problem with the number 0 and no data
TEST_CASE("SystemBServices A_FilterTable_Read", "[systemb][services][coupler]")
{
    ServicesFixture f;
    f.host.filterTable[ADDRESS - FILTER_TABLE_START] = VALUE_0;
    f.host.filterTable[ADDRESS - FILTER_TABLE_START + 1] = VALUE_1;

    SECTION("the octets of the table, read without asking the host")
    {
        const uint8_t read[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, TWO_OCTETS, ADDRESS_HIGH, ADDRESS_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, read, sizeof(read)) == SystemBServiceResult::Response);
        const uint8_t expected[] = {RESPONSE_APCI_3, FILTER_TABLE_RESPONSE, TWO_OCTETS, ADDRESS_HIGH, ADDRESS_LOW,
                                    VALUE_0,         VALUE_1};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("the first and the last octet of the table")
    {
        f.host.filterTable[0] = VALUE_1;
        const uint8_t first[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, 1, FIRST_HIGH, FIRST_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, first, sizeof(first)) == SystemBServiceResult::Response);
        const uint8_t firstExpected[] = {RESPONSE_APCI_3, FILTER_TABLE_RESPONSE, 1, FIRST_HIGH, FIRST_LOW, VALUE_1};
        REQUIRE(f.responseLength == lengthOf(sizeof(firstExpected)));
        CHECK(memcmp(f.response, firstExpected, sizeof(firstExpected)) == 0);

        f.host.filterTable[FILTER_TABLE_SIZE - 1] = VALUE_0;
        const uint8_t last[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, 1, LAST_HIGH, LAST_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, last, sizeof(last)) == SystemBServiceResult::Response);
        const uint8_t lastExpected[] = {RESPONSE_APCI_3, FILTER_TABLE_RESPONSE, 1, LAST_HIGH, LAST_LOW, VALUE_0};
        REQUIRE(f.responseLength == lengthOf(sizeof(lastExpected)));
        CHECK(memcmp(f.response, lastExpected, sizeof(lastExpected)) == 0);
    }

    SECTION("outside of the table: the number 0")
    {
        const uint8_t inFront[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, 1, IN_FRONT_HIGH, IN_FRONT_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, inFront, sizeof(inFront)) == SystemBServiceResult::Response);
        requireNumberZero(f, IN_FRONT_HIGH, IN_FRONT_LOW);

        const uint8_t behind[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, 1, BEHIND_HIGH, BEHIND_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, behind, sizeof(behind)) == SystemBServiceResult::Response);
        requireNumberZero(f, BEHIND_HIGH, BEHIND_LOW);

        // only a part in the table is a problem as well (3.6.2 Error handling)
        const uint8_t overEnd[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, TWO_OCTETS, LAST_HIGH, LAST_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, overEnd, sizeof(overEnd)) == SystemBServiceResult::Response);
        requireNumberZero(f, LAST_HIGH, LAST_LOW);
    }

    SECTION("an illegal number: the number 0")
    {
        const uint8_t none[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, 0, ADDRESS_HIGH, ADDRESS_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, none, sizeof(none)) == SystemBServiceResult::Response);
        requireNumberZero(f, ADDRESS_HIGH, ADDRESS_LOW);

        const uint8_t tooMany[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, MAX_NUMBER + 1, ADDRESS_HIGH,
                                   ADDRESS_LOW};
        REQUIRE(send(f, APCI_FILTER_TABLE_READ_PDU, tooMany, sizeof(tooMany)) == SystemBServiceResult::Response);
        requireNumberZero(f, ADDRESS_HIGH, ADDRESS_LOW);
    }

    SECTION("connectionless: no reaction")
    {
        const uint8_t read[] = {TPCI_INDIVIDUAL_APCI_3, FILTER_TABLE_READ, TWO_OCTETS, ADDRESS_HIGH, ADDRESS_LOW};
        CHECK(send(f, APCI_FILTER_TABLE_READ_PDU, read, sizeof(read)) == SystemBServiceResult::NoResponse);
    }

    SECTION("without the low octet of the address: ignored")
    {
        const uint8_t read[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_READ, TWO_OCTETS, ADDRESS_HIGH};
        CHECK(send(f, APCI_FILTER_TABLE_READ_PDU, read, sizeof(read)) == SystemBServiceResult::NoResponse);
    }
}

// KNX 03_03_07 3.6.3 Figure 94: A_FilterTable_Write (03C3h, number, filter_table_address, data); in verify mode
// (03_05_01 4.2.14) answered by A_FilterTable_Response with the octets read back, a problem with the number 0; without
// verify no response
TEST_CASE("SystemBServices A_FilterTable_Write", "[systemb][services][coupler]")
{
    ServicesFixture f;
    const uint8_t write[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_WRITE, TWO_OCTETS, ADDRESS_HIGH, ADDRESS_LOW,
                             VALUE_0,               VALUE_1};
    f.setVerifyMode();

    SECTION("allowed: written and read back")
    {
        REQUIRE(send(f, APCI_FILTER_TABLE_WRITE_PDU, write, sizeof(write)) == SystemBServiceResult::Response);
        const uint8_t expected[] = {RESPONSE_APCI_3, FILTER_TABLE_RESPONSE, TWO_OCTETS, ADDRESS_HIGH, ADDRESS_LOW,
                                    VALUE_0,         VALUE_1};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.filterTable[ADDRESS - FILTER_TABLE_START] == VALUE_0);
        CHECK(f.host.filterTable[ADDRESS - FILTER_TABLE_START + 1] == VALUE_1);
        CHECK(f.host.writeQuestions == 1);
        CHECK(f.host.filterTableWrites == 1);
    }

    SECTION("allowed without verify: written, no response")
    {
        f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = 0;
        CHECK(send(f, APCI_FILTER_TABLE_WRITE_PDU, write, sizeof(write)) == SystemBServiceResult::NoResponse);
        CHECK(f.host.filterTable[ADDRESS - FILTER_TABLE_START] == VALUE_0);
        CHECK(f.host.writeQuestions == 1);
        CHECK(f.host.filterTableWrites == 1);
    }

    SECTION("refused: the number 0, nothing is written")
    {
        f.host.writesAllowed = false;
        REQUIRE(send(f, APCI_FILTER_TABLE_WRITE_PDU, write, sizeof(write)) == SystemBServiceResult::Response);
        requireNumberZero(f, ADDRESS_HIGH, ADDRESS_LOW);
        CHECK(tableUnchanged(f));
        CHECK(f.host.writeQuestions == 1);
        CHECK(f.host.filterTableWrites == 0);
    }

    SECTION("refused without verify: no response, nothing is written")
    {
        f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = 0;
        f.host.writesAllowed = false;
        CHECK(send(f, APCI_FILTER_TABLE_WRITE_PDU, write, sizeof(write)) == SystemBServiceResult::NoResponse);
        CHECK(tableUnchanged(f));
        CHECK(f.host.writeQuestions == 1);
        CHECK(f.host.filterTableWrites == 0);
    }

    SECTION("the host can't write: the number 0")
    {
        f.host.rejectWrites = true;
        REQUIRE(send(f, APCI_FILTER_TABLE_WRITE_PDU, write, sizeof(write)) == SystemBServiceResult::Response);
        requireNumberZero(f, ADDRESS_HIGH, ADDRESS_LOW);
        CHECK(f.host.writeQuestions == 1);
        CHECK(f.host.filterTableWrites == 1);
    }

    SECTION("partly behind the table: the number 0, the host is not asked")
    {
        const uint8_t overEnd[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_WRITE, TWO_OCTETS, LAST_HIGH, LAST_LOW,
                                   VALUE_0,               VALUE_1};
        REQUIRE(send(f, APCI_FILTER_TABLE_WRITE_PDU, overEnd, sizeof(overEnd)) == SystemBServiceResult::Response);
        requireNumberZero(f, LAST_HIGH, LAST_LOW);
        CHECK(f.host.filterTable[FILTER_TABLE_SIZE - 1] == 0);
        CHECK(f.host.writeQuestions == 0);
        CHECK(f.host.filterTableWrites == 0);
    }

    SECTION("a response that doesn't fit: the number 0, nothing is written")
    {
        // a request from another caller than the transport, longer than the Maximum APDU Length
        uint8_t tooMany[FILTER_TABLE_DATA_INDEX + MAX_NUMBER + 1] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_WRITE,
                                                                     MAX_NUMBER + 1, ADDRESS_HIGH, ADDRESS_LOW};
        memset(tooMany + FILTER_TABLE_DATA_INDEX, VALUE_0, MAX_NUMBER + 1);
        REQUIRE(send(f, APCI_FILTER_TABLE_WRITE_PDU, tooMany, sizeof(tooMany)) == SystemBServiceResult::Response);
        requireNumberZero(f, ADDRESS_HIGH, ADDRESS_LOW);
        CHECK(tableUnchanged(f));
        CHECK(f.host.writeQuestions == 0);
        CHECK(f.host.filterTableWrites == 0);
    }

    SECTION("a number that doesn't match the data: ignored, the host is not asked")
    {
        const uint8_t mismatch[] = {TPCI_CONNECTED_APCI_3, FILTER_TABLE_WRITE, TWO_OCTETS + 1, ADDRESS_HIGH,
                                    ADDRESS_LOW,           VALUE_0,            VALUE_1};
        CHECK(send(f, APCI_FILTER_TABLE_WRITE_PDU, mismatch, sizeof(mismatch)) == SystemBServiceResult::NoResponse);
        CHECK(tableUnchanged(f));
        CHECK(f.host.writeQuestions == 0);
        CHECK(f.host.filterTableWrites == 0);
    }

    SECTION("connectionless: no reaction, the host is not asked")
    {
        const uint8_t individual[] = {TPCI_INDIVIDUAL_APCI_3, FILTER_TABLE_WRITE, TWO_OCTETS, ADDRESS_HIGH,
                                      ADDRESS_LOW,            VALUE_0,            VALUE_1};
        CHECK(send(f, APCI_FILTER_TABLE_WRITE_PDU, individual, sizeof(individual)) ==
              SystemBServiceResult::NoResponse);
        CHECK(tableUnchanged(f));
        CHECK(f.host.writeQuestions == 0);
        CHECK(f.host.filterTableWrites == 0);
    }
}

namespace
{
    // A_NetworkParameter_Read and _Response (KNX 03_03_07 3.2.6 Figures 15 and 16, APCI 03DAh and 03DBh) of
    // PID_OBJECT_TYPE (PID 1) of the router object (object type 0006h), test_info 00h (03_05_01 4.5.2.2); the
    // test_result is the property value, the object type 0006h
    constexpr uint8_t NETWORK_PARAMETER_READ = 0xDA;
    constexpr uint8_t NETWORK_PARAMETER_RESPONSE = 0xDB;
    constexpr uint8_t TPCI_BROADCAST_APCI_3 = 0x03; //!< T_Data_Broadcast (03_03_04 Figure 3), APCI bits 9 and 8
    constexpr uint8_t ROUTER_TYPE_HIGH = 0x00;
    constexpr uint8_t ROUTER_TYPE_LOW = 0x06;
    constexpr uint8_t DEVICE_TYPE_LOW = 0x00; //!< the device object (object type 0000h, 03_07_03 2.2)
    constexpr uint8_t PID_OBJECT_TYPE_ID = 1;
    constexpr uint8_t PID_LOAD_STATE_CONTROL_ID = 5; //!< a property of the router object (03_05_01 4.5.3)
    constexpr uint8_t TEST_INFO = 0x00;
    constexpr uint8_t OTHER_TEST_INFO = 0x01;
} // namespace

// KNX 03_05_01 4.5.2.2 p. 90: the coupler answers A_NetworkParameter_Read of the object type of the router object with
// the same service parameters and the object type as the test_result; anything else has no reaction
TEST_CASE("SystemBServices A_NetworkParameter_Read of the router object", "[systemb][services][coupler]")
{
    RouterServicesFixture f;

    SECTION("PID_OBJECT_TYPE with the test_info 00h: the object type")
    {
        const uint8_t read[] = {TPCI_BROADCAST_APCI_3, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                                PID_OBJECT_TYPE_ID,    TEST_INFO};
        REQUIRE(f.broadcast(APCI_NETWORKPARAMETER_READ_PDU, read, lengthOf(sizeof(read))) ==
                SystemBServiceResult::Response);
        const uint8_t expected[] = {RESPONSE_APCI_3,    NETWORK_PARAMETER_RESPONSE, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                                    PID_OBJECT_TYPE_ID, TEST_INFO,                  ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
    }

    SECTION("another test_info: no reaction")
    {
        const uint8_t read[] = {TPCI_BROADCAST_APCI_3, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                                PID_OBJECT_TYPE_ID,    OTHER_TEST_INFO};
        CHECK(f.broadcast(APCI_NETWORKPARAMETER_READ_PDU, read, lengthOf(sizeof(read))) ==
              SystemBServiceResult::NoResponse);
    }

    SECTION("another PID: no reaction")
    {
        const uint8_t read[] = {TPCI_BROADCAST_APCI_3,     NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                                PID_LOAD_STATE_CONTROL_ID, TEST_INFO};
        CHECK(f.broadcast(APCI_NETWORKPARAMETER_READ_PDU, read, lengthOf(sizeof(read))) ==
              SystemBServiceResult::NoResponse);
    }

    SECTION("another object type: no reaction")
    {
        const uint8_t read[] = {TPCI_BROADCAST_APCI_3, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, DEVICE_TYPE_LOW,
                                PID_OBJECT_TYPE_ID,    TEST_INFO};
        CHECK(f.broadcast(APCI_NETWORKPARAMETER_READ_PDU, read, lengthOf(sizeof(read))) ==
              SystemBServiceResult::NoResponse);
    }

    SECTION("without the test_info or with a longer one: no reaction")
    {
        const uint8_t shorter[] = {TPCI_BROADCAST_APCI_3, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                                   PID_OBJECT_TYPE_ID};
        CHECK(f.broadcast(APCI_NETWORKPARAMETER_READ_PDU, shorter, lengthOf(sizeof(shorter))) ==
              SystemBServiceResult::NoResponse);
        const uint8_t longer[] = {TPCI_BROADCAST_APCI_3, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                                  PID_OBJECT_TYPE_ID,    TEST_INFO,              TEST_INFO};
        CHECK(f.broadcast(APCI_NETWORKPARAMETER_READ_PDU, longer, lengthOf(sizeof(longer))) ==
              SystemBServiceResult::NoResponse);
    }
}

// KNX 03_05_01 4.5.2.2: only a coupler answers, that is a device whose list holds the router object
TEST_CASE("SystemBServices A_NetworkParameter_Read without the router object", "[systemb][services][coupler]")
{
    ServicesFixture f;
    const uint8_t read[] = {TPCI_BROADCAST_APCI_3, NETWORK_PARAMETER_READ, ROUTER_TYPE_HIGH, ROUTER_TYPE_LOW,
                            PID_OBJECT_TYPE_ID,    TEST_INFO};
    CHECK(f.services.processBroadcast(APCI_NETWORKPARAMETER_READ_PDU, read, lengthOf(sizeof(read)), f.response,
                                      f.responseLength) == SystemBServiceResult::NoResponse);
}

namespace
{
    // A_Restart with a Master Reset (03_03_07 3.4.2.2 Figure 40: APCI 0381h, Erase Code, Channel Number) and the
    // Erase Codes 01h Confirmed Restart, 02h Factory Reset, 07h Factory Reset without IA (03_05_02 v02.01.02
    // 3.7.1.2.3.1 Table 4); the Error Code of A_Restart_Response (Figure 41) and the default IA (Table 6, 2.18)
    constexpr uint8_t MASTER_RESET = 0x81;
    constexpr uint8_t CONFIRMED_RESTART = 0x01;
    constexpr uint8_t FACTORY_RESET = 0x02;
    constexpr uint8_t FACTORY_RESET_WITHOUT_IA = 0x07;
    constexpr uint8_t CHANNEL_NUMBER = 0x00;
    constexpr uint8_t RESTART_ERROR_CODE_OCTET = 2;
    constexpr uint8_t RESTART_NO_ERROR = 0x00;
    constexpr uint8_t RESTART_ACCESS_DENIED = 0x01;
    constexpr uint16_t OLD_ADDRESS = 0x1101;
    constexpr uint16_t DEFAULT_ADDRESS = 0xFFFF;

    /// The Master Reset with @p eraseCode to the services of @p f, @return the Error Code of its response
    uint8_t masterReset(ServicesFixture& f, const uint8_t eraseCode)
    {
        const uint8_t reset[] = {TPCI_CONNECTED_APCI_3, MASTER_RESET, eraseCode, CHANNEL_NUMBER};
        REQUIRE(send(f, APCI_MASTER_RESET_PDU, reset, sizeof(reset)) == SystemBServiceResult::Response);
        return f.response[RESTART_ERROR_CODE_OCTET];
    }
} // namespace

// KNX 03_05_02 3.7.1.2.2: the Master Reset takes effect after the response; the Erase Codes 02h and 07h reset the
// device to its ex-factory state (Table 4), which includes what the host keeps, 01h resets nothing
TEST_CASE("SystemBServices Master Reset resets the host", "[systemb][services][coupler]")
{
    ServicesFixture f;
    f.host.ownAddress = OLD_ADDRESS;
    REQUIRE(f.store.setLoadState(APPLICATION_PROGRAM_1, LOAD_STATE_LOADED));

    SECTION("02h: once after the response, after the core and before the default address")
    {
        REQUIRE(masterReset(f, FACTORY_RESET) == RESTART_NO_ERROR);
        CHECK(f.host.hostResets == 0);
        f.services.afterResponseSent();
        CHECK(f.host.hostResets == 1);
        CHECK(f.host.resetEraseCode == FACTORY_RESET);
        CHECK(f.host.applicationStateAtReset == LOAD_STATE_UNLOADED);
        CHECK(f.host.addressAtReset == OLD_ADDRESS);
        CHECK(f.host.ownAddress == DEFAULT_ADDRESS);

        f.services.afterResponseSent(); // the reset is done, a second call doesn't repeat it
        CHECK(f.host.hostResets == 1);
    }

    SECTION("07h: once after the response, the address stays")
    {
        REQUIRE(masterReset(f, FACTORY_RESET_WITHOUT_IA) == RESTART_NO_ERROR);
        CHECK(f.host.hostResets == 0);
        f.services.afterResponseSent();
        CHECK(f.host.hostResets == 1);
        CHECK(f.host.resetEraseCode == FACTORY_RESET_WITHOUT_IA);
        CHECK(f.host.applicationStateAtReset == LOAD_STATE_UNLOADED);
        CHECK(f.host.ownAddress == OLD_ADDRESS);
    }

    SECTION("01h: no reset of the host")
    {
        REQUIRE(masterReset(f, CONFIRMED_RESTART) == RESTART_NO_ERROR);
        f.services.afterResponseSent();
        CHECK(f.host.hostResets == 0);
    }

    SECTION("02h refused by the write guard: no reset of the host")
    {
        f.host.writesAllowed = false;
        REQUIRE(masterReset(f, FACTORY_RESET) == RESTART_ACCESS_DENIED);
        f.services.afterResponseSent();
        CHECK(f.host.hostResets == 0);
        CHECK(f.host.writeQuestions == 1);
    }
}
