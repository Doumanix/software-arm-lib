/*
 * Tests of the write guard of SystemBServices (build option SBLIB_SYSTEMB_WRITE_GUARD): a request that would change
 * the device asks SystemBHost::writeAllowed() once, right before its effect; a refused one changes nothing and fails
 * like one without access. A faulty request and a read never ask. The requests and responses are APDUs from the TPCI
 * octet on (KNX 03_03_07 v02.01.01, the figures are named at each case); the lengths count the octets behind the TPCI
 * octet. Runs in the host test of the core with the option (systemb-write-guard-test_x64).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_services_fixture.h"
#include <sblib/eib/apci.h>
#include <sblib/eib/serial_number.h>
#include <sblib/eib/systemb/services.h>
#include <sblib/eib/systemb/store.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace systemBServicesFixture;

namespace
{
    // TPCI octet with the APCI bits 9 and 8 set (03xxh): T_Data_Individual, T_Data_Connected with the sequence number 0
    // (KNX 03_03_04 v01.02.03 Figure 3)
    constexpr uint8_t TPCI_INDIVIDUAL_APCI_3 = 0x03;
    constexpr uint8_t TPCI_CONNECTED_APCI_3 = 0x43;
    // T_Data_Connected with the sequence number 0 and the APCI bits 9 and 8 of A_UserMemory (02C0h, Table 1)
    constexpr uint8_t TPCI_CONNECTED_APCI_2 = 0x42;

    // the APDU octet of the Error Code of A_Restart_Response (03_03_07 3.4.2.2 Figure 41) and its values (03_05_02
    // v02.01.02 3.7.1.2.3.1 Table 5)
    constexpr uint8_t RESTART_ERROR_CODE_OCTET = 2;
    constexpr uint8_t RESTART_UNSUPPORTED_ERASE_CODE = 0x02;

    // the way into the Selfbus bootloader: Erase Code 07h with Channel Number FFh (checkApciForMagicWord(),
    // sblib/src/internal/bootloader_commands.cpp)
    constexpr uint8_t BOOTLOADER_ERASE_CODE = 0x07;
    constexpr uint8_t BOOTLOADER_CHANNEL = 0xFF;

    // A_Key_Write: the level 2 with a key (03_03_07 3.5.8 Figure 88), the level FFh of the response for a level that
    // has no key
    constexpr uint8_t KEY_LEVEL = 2;
    constexpr uint32_t KEY = 0xA1B2C3D4;
    constexpr uint8_t KEY_OCTET_LEVEL = 2;
    constexpr uint8_t KEY_LEVEL_FAILED = 0xFF;

    // the memory of the fake host: 2 octets at 0110h (HOST_MEMORY_START + MEMORY_OFFSET)
    constexpr uint8_t MEMORY_OFFSET = 0x10;
    constexpr uint8_t MEMORY_VALUE_0 = 0xA5;
    constexpr uint8_t MEMORY_VALUE_1 = 0x5A;

    // 2 octets at the start of the user memory (ALLOCATION_START 1200h)
    constexpr uint8_t USER_MEMORY_VALUE_0 = 0x11;
    constexpr uint8_t USER_MEMORY_VALUE_1 = 0x22;
    constexpr uint8_t USER_MEMORY_SIZE = 2;

    // the individual address of the device before a write or a Master Reset, the written one and the one after the
    // Factory Reset
    constexpr uint16_t OLD_ADDRESS = 0x1101;
    constexpr uint16_t NEW_ADDRESS = 0x1105;
    constexpr uint16_t DEFAULT_ADDRESS = 0xFFFF; //!< after the Factory Reset 02h (03_05_02 Table 6)

    // the serial number of the device (PID_SERIAL_NUMBER of the device object) and another one
    constexpr uint8_t OWN_SERIAL_NUMBER[KNX_SERIAL_NUMBER_LENGTH] = {0x00, 0x4C, 0x11, 0x22, 0x33, 0x44};
    constexpr uint8_t OTHER_SERIAL_NUMBER_LAST = 0x45;
    /// the reserved octets at the end of A_IndividualAddressSerialNumber_Write (03_03_07 3.2.5 Figure 14)
    constexpr size_t SERIAL_NUMBER_WRITE_RESERVED_OCTETS = 4;

    /// The broadcast request @p apdu of @p size octets to the services of @p f
    SystemBServiceResult broadcast(ServicesFixture& f, const ApciCommand apciCmd, const uint8_t* apdu,
                                   const size_t size)
    {
        return f.services.processBroadcast(apciCmd, apdu, lengthOf(size), f.response, f.responseLength);
    }
} // namespace

// KNX 03_03_07 3.5.4 Figure 76: A_Memory_Write (0280h | number, address, data); in verify mode (03_05_01 4.2.14)
// answered by A_Memory_Response (0240h | number, address, data read back), a failed write with the number 0
TEST_CASE("SystemBServices write guard A_Memory_Write", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    const uint8_t write[] = {0x02, 0x82, 0x01, MEMORY_OFFSET, MEMORY_VALUE_0, MEMORY_VALUE_1};
    f.setVerifyMode();

    SECTION("refused: the number 0, nothing is written")
    {
        f.host.writesAllowed = false;
        REQUIRE(f.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x02, 0x40, 0x01, MEMORY_OFFSET};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.memory[MEMORY_OFFSET] == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused without verify: no response, nothing is written")
    {
        f.host.ram[static_cast<uint8_t>(SystemBRamValue::DeviceControl)] = 0;
        f.host.writesAllowed = false;
        CHECK(f.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::NoResponse);
        CHECK(f.host.memory[MEMORY_OFFSET] == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: written and read back")
    {
        REQUIRE(f.request(APCI_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x02, 0x42, 0x01, MEMORY_OFFSET, MEMORY_VALUE_0, MEMORY_VALUE_1};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("a number that doesn't match the data: ignored, the host is not asked")
    {
        const uint8_t mismatch[] = {0x02, 0x83, 0x01, MEMORY_OFFSET, MEMORY_VALUE_0, MEMORY_VALUE_1};
        CHECK(f.request(APCI_MEMORY_WRITE_PDU, mismatch, lengthOf(sizeof(mismatch))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// KNX 03_03_07 3.5.6.3 Figure 81: A_UserMemory_Write (02C2h, extension and number, address, data), T_Data_Connected
// only; in verify mode answered by A_UserMemory_Response (02C1h), a failed write with the number 0 (Error handling)
TEST_CASE("SystemBServices write guard A_UserMemory_Write", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    const uint8_t write[] = {TPCI_CONNECTED_APCI_2, 0xC2, USER_MEMORY_SIZE, 0x12, 0x00, USER_MEMORY_VALUE_0,
                             USER_MEMORY_VALUE_1};
    f.setVerifyMode();
    uint8_t stored[USER_MEMORY_SIZE] = {};

    SECTION("refused: the number 0, nothing is written")
    {
        f.host.writesAllowed = false;
        REQUIRE(f.request(APCI_USER_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) ==
                SystemBServiceResult::Response);
        const uint8_t expected[] = {0x02, 0xC1, 0x00, 0x12, 0x00};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        REQUIRE(f.store.read(ALLOCATION_START, stored, sizeof(stored)));
        const uint8_t unchanged[USER_MEMORY_SIZE] = {};
        CHECK(memcmp(stored, unchanged, sizeof(stored)) == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: written and read back")
    {
        REQUIRE(f.request(APCI_USER_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write))) ==
                SystemBServiceResult::Response);
        const uint8_t expected[] = {0x02, 0xC1, USER_MEMORY_SIZE, 0x12, 0x00, USER_MEMORY_VALUE_0, USER_MEMORY_VALUE_1};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("behind the user memory: the number 0, the host is not asked")
    {
        const uint8_t outside[] = {TPCI_CONNECTED_APCI_2, 0xC2, USER_MEMORY_SIZE, 0x13, 0x00, USER_MEMORY_VALUE_0,
                                   USER_MEMORY_VALUE_1};
        REQUIRE(f.request(APCI_USER_MEMORY_WRITE_PDU, outside, lengthOf(sizeof(outside))) ==
                SystemBServiceResult::Response);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a number that doesn't match the data: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_USER_MEMORY_WRITE_PDU, write, lengthOf(sizeof(write)) - 1) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// KNX 03_03_07 3.4.4.2 Figure 48: A_PropertyValue_Write (03D7h, object index, property id, nr_of_elem and start index,
// data) is answered by A_PropertyValue_Response (03D6h); a failed write with nr_of_elem 0 and the start index
// unchanged. PID_PROGMODE (36h) of the device object is writable, PID_SERIAL_NUMBER (0Bh) read only (06 Profiles
// A.2.3).
TEST_CASE("SystemBServices write guard A_PropertyValue_Write", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    const uint8_t write[] = {0x03, 0xD7, 0x00, 0x36, 0x10, 0x01, 0x01};

    SECTION("refused: nr_of_elem 0, the programming mode stays off")
    {
        f.host.writesAllowed = false;
        REQUIRE(f.request(APCI_PROPERTY_VALUE_WRITE_PDU, write, lengthOf(sizeof(write))) ==
                SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xD6, 0x00, 0x36, 0x00, 0x01};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK_FALSE(f.host.programming);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: written and read back")
    {
        REQUIRE(f.request(APCI_PROPERTY_VALUE_WRITE_PDU, write, lengthOf(sizeof(write))) ==
                SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xD6, 0x00, 0x36, 0x10, 0x01, 0x01};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.host.programming);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("a read only property: nr_of_elem 0, the host is not asked")
    {
        const uint8_t readOnly[] = {0x03, 0xD7, 0x00, 0x0B, 0x10, 0x01, 0, 0, 0, 0, 0, 0};
        REQUIRE(f.request(APCI_PROPERTY_VALUE_WRITE_PDU, readOnly, lengthOf(sizeof(readOnly))) ==
                SystemBServiceResult::Response);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the start index: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_PROPERTY_VALUE_WRITE_PDU, write, lengthOf(sizeof(write)) - 2) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// KNX 03_03_07 3.5.8 Figure 88: A_Key_Write (03D3h, level, key), T_Data_Connected only, is answered by A_Key_Response
// (03D4h, level); the level 3 has no key and gets FFh
TEST_CASE("SystemBServices write guard A_Key_Write", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    const uint8_t keyWrite[] = {TPCI_CONNECTED_APCI_3, 0xD3, KEY_LEVEL, 0xA1, 0xB2, 0xC3, 0xD4};

    SECTION("refused: no response, the key stays")
    {
        f.host.writesAllowed = false;
        CHECK(f.request(APCI_KEY_WRITE_PDU, keyWrite, lengthOf(sizeof(keyWrite))) == SystemBServiceResult::NoResponse);
        CHECK(f.store.accessKey(KEY_LEVEL) == SystemBStore::KEY_INVALID);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: the key is stored")
    {
        REQUIRE(f.request(APCI_KEY_WRITE_PDU, keyWrite, lengthOf(sizeof(keyWrite))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xD4, KEY_LEVEL};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        CHECK(f.store.accessKey(KEY_LEVEL) == KEY);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("the level 3 without a key: FFh, the host is not asked")
    {
        const uint8_t level3[] = {TPCI_CONNECTED_APCI_3, 0xD3, 0x03, 0xA1, 0xB2, 0xC3, 0xD4};
        REQUIRE(f.request(APCI_KEY_WRITE_PDU, level3, lengthOf(sizeof(level3))) == SystemBServiceResult::Response);
        CHECK(f.response[KEY_OCTET_LEVEL] == KEY_LEVEL_FAILED);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a connectionless request: ignored, the host is not asked")
    {
        const uint8_t individual[] = {TPCI_INDIVIDUAL_APCI_3, 0xD3, KEY_LEVEL, 0xA1, 0xB2, 0xC3, 0xD4};
        CHECK(f.request(APCI_KEY_WRITE_PDU, individual, lengthOf(sizeof(individual))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }
}

// KNX 03_03_07 3.4.2.2 Figure 39: the basic restart (0380h) has no response
TEST_CASE("SystemBServices write guard A_Restart basic restart", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    const uint8_t restart[] = {0x03, 0x80};

    SECTION("refused: no restart")
    {
        f.host.writesAllowed = false;
        CHECK(f.request(APCI_BASIC_RESTART_PDU, restart, lengthOf(sizeof(restart))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.restarts == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: the device restarts")
    {
        CHECK(f.request(APCI_BASIC_RESTART_PDU, restart, lengthOf(sizeof(restart))) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.restartType == RestartType::Basic);
        CHECK(f.host.writeQuestions == 1);
    }
}

// KNX 03_03_07 3.4.2.2 Figures 40 and 41, 03_05_02 3.7.1.2: the Master Reset (0381h, Erase Code, Channel Number) is
// confirmed with the Error Code and the process time (03A1h); a refused one with the Error Code 01h Access denied and
// the process time 0 (Table 5, 3.7.1.2.2), the Resources are not reset
TEST_CASE("SystemBServices write guard A_Restart Master Reset", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    f.host.ownAddress = OLD_ADDRESS;
    const uint8_t reset[] = {0x03, 0x81, 0x02, 0x00};

    SECTION("refused: Access denied, nothing is reset")
    {
        f.host.writesAllowed = false;
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xA1, 0x01, 0x00, 0x00};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        f.services.afterResponseSent();
        CHECK(f.host.restarts == 0);
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: confirmed and reset after the response")
    {
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset))) == SystemBServiceResult::Response);
        const uint8_t expected[] = {0x03, 0xA1, 0x00, 0x00, 0x01};
        REQUIRE(f.responseLength == lengthOf(sizeof(expected)));
        CHECK(memcmp(f.response, expected, sizeof(expected)) == 0);
        f.services.afterResponseSent();
        CHECK(f.host.restartType == RestartType::Master);
        CHECK(f.host.ownAddress == DEFAULT_ADDRESS);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("refused: the way into the bootloader is Access denied")
    {
        f.host.writesAllowed = false;
        const uint8_t bootloader[] = {0x03, 0x81, BOOTLOADER_ERASE_CODE, BOOTLOADER_CHANNEL};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, bootloader, lengthOf(sizeof(bootloader))) ==
                SystemBServiceResult::Response);
        CHECK(f.response[RESTART_ERROR_CODE_OCTET] == T_RESTART_ACCESS_DENIED);
        CHECK(f.host.restarts == 0);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("an unsupported Erase Code: Error Code 02h, the host is not asked")
    {
        const uint8_t unsupported[] = {0x03, 0x81, 0x03, 0x00};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, unsupported, lengthOf(sizeof(unsupported))) ==
                SystemBServiceResult::Response);
        CHECK(f.response[RESTART_ERROR_CODE_OCTET] == RESTART_UNSUPPORTED_ERASE_CODE);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("a request without the Channel Number: ignored, the host is not asked")
    {
        CHECK(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset)) - 1) == SystemBServiceResult::NoResponse);
        CHECK(f.host.writeQuestions == 0);
    }

    // a refused request changes nothing: the Factory Reset that is confirmed already is executed after the response
    SECTION("refused after an allowed Factory Reset: the first reset is executed")
    {
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, reset, lengthOf(sizeof(reset))) == SystemBServiceResult::Response);
        REQUIRE(f.response[RESTART_ERROR_CODE_OCTET] == T_RESTART_NO_ERROR);

        f.host.writesAllowed = false;
        const uint8_t confirmedRestart[] = {0x03, 0x81, 0x01, 0x00};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, confirmedRestart, lengthOf(sizeof(confirmedRestart))) ==
                SystemBServiceResult::Response);
        CHECK(f.response[RESTART_ERROR_CODE_OCTET] == T_RESTART_ACCESS_DENIED);
        const uint8_t bootloader[] = {0x03, 0x81, BOOTLOADER_ERASE_CODE, BOOTLOADER_CHANNEL};
        REQUIRE(f.request(APCI_MASTER_RESET_PDU, bootloader, lengthOf(sizeof(bootloader))) ==
                SystemBServiceResult::Response);
        CHECK(f.response[RESTART_ERROR_CODE_OCTET] == T_RESTART_ACCESS_DENIED);

        f.services.afterResponseSent();
        CHECK(f.host.ownAddress == DEFAULT_ADDRESS);
        CHECK(f.host.restarts == 1);
        CHECK(f.host.restartType == RestartType::Master);
        CHECK(f.host.writeQuestions == 3);
    }
}

// KNX 03_03_07 3.2.2: A_IndividualAddress_Write (00C0h, new address) is a broadcast that only a device in programming
// mode serves; it has no response
TEST_CASE("SystemBServices write guard A_IndividualAddress_Write", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    f.host.ownAddress = OLD_ADDRESS;
    f.host.programming = true;
    const uint8_t write[] = {0x00, 0xC0, 0x11, 0x05};

    SECTION("refused: the address stays")
    {
        f.host.writesAllowed = false;
        CHECK(broadcast(f, APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, write, sizeof(write)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: the host gets the new address")
    {
        CHECK(broadcast(f, APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, write, sizeof(write)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.ownAddress == NEW_ADDRESS);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("not in programming mode: ignored, the host is not asked")
    {
        f.host.programming = false;
        broadcast(f, APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, write, sizeof(write));
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("too short for the new address: ignored, the host is not asked")
    {
        broadcast(f, APCI_INDIVIDUAL_ADDRESS_WRITE_PDU, write, sizeof(write) - 1);
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 0);
    }
}

// KNX 03_03_07 3.2.5 Figure 14: A_IndividualAddressSerialNumber_Write (03DEh, serial number, new address, 4 reserved
// octets) is served only by the device with the serial number; it has no response
TEST_CASE("SystemBServices write guard A_IndividualAddressSerialNumber_Write", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    f.host.ownAddress = OLD_ADDRESS;
    REQUIRE(f.store.write(START + SERIAL_NUMBER_OFFSET, OWN_SERIAL_NUMBER, sizeof(OWN_SERIAL_NUMBER)));
    uint8_t write[] = {0x03, 0xDE, 0x00, 0x4C, 0x11, 0x22, 0x33, 0x44, 0x11, 0x05, 0x00, 0x00, 0x00, 0x00};

    SECTION("refused: the address stays")
    {
        f.host.writesAllowed = false;
        CHECK(broadcast(f, APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, write, sizeof(write)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("allowed: the host gets the new address")
    {
        CHECK(broadcast(f, APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, write, sizeof(write)) ==
              SystemBServiceResult::NoResponse);
        CHECK(f.host.ownAddress == NEW_ADDRESS);
        CHECK(f.host.writeQuestions == 1);
    }

    SECTION("another serial number: ignored, the host is not asked")
    {
        write[APCI_FIRST_DATA_OFFSET + KNX_SERIAL_NUMBER_LENGTH - 1] = OTHER_SERIAL_NUMBER_LAST;
        broadcast(f, APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, write, sizeof(write));
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("too short for the new address: ignored, the host is not asked")
    {
        // without the 4 reserved octets and the low octet of the new address (Figure 14)
        broadcast(f, APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, write,
                  sizeof(write) - SERIAL_NUMBER_WRITE_RESERVED_OCTETS - 1);
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 0);
    }

    SECTION("the link is not idle: ignored, the host is not asked")
    {
        f.host.idle = false;
        broadcast(f, APCI_INDIVIDUALADDRESS_SERIALNUMBER_WRITE_PDU, write, sizeof(write));
        CHECK(f.host.ownAddress == OLD_ADDRESS);
        CHECK(f.host.writeQuestions == 0);
    }
}

// The reads never ask: A_Memory_Read (3.5.3), A_UserMemory_Read (3.5.6.2), A_PropertyValue_Read (3.4.4.1)
TEST_CASE("SystemBServices write guard leaves the reads alone", "[systemb][services][write-guard]")
{
    ServicesFixture f;
    f.host.writesAllowed = false;
    const uint8_t memoryRead[] = {0x02, 0x02, 0x01, MEMORY_OFFSET};
    const uint8_t userMemoryRead[] = {TPCI_CONNECTED_APCI_2, 0xC0, USER_MEMORY_SIZE, 0x12, 0x00};
    const uint8_t propertyRead[] = {0x03, 0xD5, 0x00, 0x36, 0x10, 0x01};

    CHECK(f.request(APCI_MEMORY_READ_PDU, memoryRead, lengthOf(sizeof(memoryRead))) == SystemBServiceResult::Response);
    CHECK(f.request(APCI_USER_MEMORY_READ_PDU, userMemoryRead, lengthOf(sizeof(userMemoryRead))) ==
          SystemBServiceResult::Response);
    CHECK(f.request(APCI_PROPERTY_VALUE_READ_PDU, propertyRead, lengthOf(sizeof(propertyRead))) ==
          SystemBServiceResult::Response);
    CHECK(f.host.writeQuestions == 0);
}
