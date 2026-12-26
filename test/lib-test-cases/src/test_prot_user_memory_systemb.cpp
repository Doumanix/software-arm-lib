/*
 * Protocol tests of A_UserMemory_Read and A_UserMemory_Write (KNX 03_03_07 v02.01.01 3.5.6.2 and 3.5.6.3) at SYSTEM B
 * (mask version 07B0h), mandatory for System B as DMA on User Memory (06 Profiles 4.2 row 2, p. 37). The user memory
 * is the allocation range of the user EEPROM from 3700h (UserEepromSYSTEMB::ALLOCATION_START up to ALLOCATION_END),
 * with the address extension 0. Table 1 (p. 9) allows the services only with T_Data_Connected.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"
#include <sblib/eib/userEepromSYSTEMB.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    // first and last address of the user memory, high and low octet
    constexpr int FIRST_HIGH = 0x37;
    constexpr int FIRST_LOW = 0x00;
    constexpr int OCTET_VALUES = 256;
    constexpr int LAST_ADDRESS = UserEepromSYSTEMB::ALLOCATION_END - 1;
    constexpr int LAST_HIGH = LAST_ADDRESS / OCTET_VALUES;
    constexpr int LAST_LOW = LAST_ADDRESS % OCTET_VALUES;
    // the address behind the user memory
    constexpr int BEHIND_HIGH = UserEepromSYSTEMB::ALLOCATION_END / OCTET_VALUES;
    constexpr int BEHIND_LOW = UserEepromSYSTEMB::ALLOCATION_END % OCTET_VALUES;
    constexpr int IN_FRONT_HIGH = 0x36; //!< 36FFh, the address in front of the user memory
    constexpr int IN_FRONT_LOW = 0xFF;

    constexpr int EXTENSION_Pos = 4;
    constexpr int EXTENSION_MAX = 0x0F;
    /// 3.5.6.2 Error handling: Maximum APDU Length - 4 with the APDU of a standard frame (15 octets behind the TPCI),
    /// the largest number of every build; test_systemb_services_user_memory.cpp checks the number above it
    constexpr int MAX_NUMBER = 11;

    /** The extension and number octet of a request */
    constexpr int extNumber(const int extension, const int number)
    {
        return (extension << EXTENSION_Pos) | number;
    }

    const std::vector<int> ELEVEN_OCTETS = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B};

    // the last octet of the head of the user EEPROM (36FFh) and the first one of the user memory, set by headSetup()
    constexpr uint8_t HEAD_OCTET = 0x3C;
    constexpr uint8_t FIRST_OCTET = 0xC3;
    /// 36FFh as the BCU1 address 04FFh of A_Memory_Read, which telegramPreparation() moves to the user EEPROM start
    constexpr int IN_FRONT_BCU1_HIGH = 0x04;

    /** systemBSetupVerifyMode() with HEAD_OCTET and FIRST_OCTET, written through the Memory API of the user EEPROM */
    void headSetup(Telegram* tel, const uint16_t telCount)
    {
        systemBSetupVerifyMode(tel, telCount);
        UserEeprom& eeprom = *bcuUnderTest->userEeprom;
        REQUIRE(eeprom.setUInt8(UserEepromSYSTEMB::ALLOCATION_START - 1, HEAD_OCTET));
        REQUIRE(eeprom.setUInt8(UserEepromSYSTEMB::ALLOCATION_START, FIRST_OCTET));
    }
} // namespace

// In verify mode: the largest number at the first address and one octet at the last address are written and read
// back; behind and in front of the user memory, the number 0 and an address beyond FFFFh with the extension Fh are
// answered with the number 0 (Error handling of 3.5.6.2 and 3.5.6.3).
static Telegrams verifyTelegrams = telegrams(
    telConnect(),
    telUserMemoryRequest(0, USER_MEMORY_WRITE_APCI, extNumber(0, MAX_NUMBER), FIRST_HIGH, FIRST_LOW, ELEVEN_OCTETS),
    telUserMemoryResponse(0, 0, FIRST_HIGH, FIRST_LOW, ELEVEN_OCTETS),
    telUserMemoryRequest(1, USER_MEMORY_READ_APCI, extNumber(0, MAX_NUMBER), FIRST_HIGH, FIRST_LOW, {}),
    telUserMemoryResponse(1, 0, FIRST_HIGH, FIRST_LOW, ELEVEN_OCTETS),
    telUserMemoryRequest(2, USER_MEMORY_WRITE_APCI, extNumber(0, 1), LAST_HIGH, LAST_LOW, {0xA5}),
    telUserMemoryResponse(2, 0, LAST_HIGH, LAST_LOW, {0xA5}),
    telUserMemoryRequest(3, USER_MEMORY_READ_APCI, extNumber(0, 1), LAST_HIGH, LAST_LOW, {}),
    telUserMemoryResponse(3, 0, LAST_HIGH, LAST_LOW, {0xA5}),
    telUserMemoryRequest(4, USER_MEMORY_READ_APCI, extNumber(0, 1), BEHIND_HIGH, BEHIND_LOW, {}),
    telUserMemoryResponse(4, 0, BEHIND_HIGH, BEHIND_LOW, {}),
    telUserMemoryRequest(5, USER_MEMORY_READ_APCI, extNumber(0, 1), IN_FRONT_HIGH, IN_FRONT_LOW, {}),
    telUserMemoryResponse(5, 0, IN_FRONT_HIGH, IN_FRONT_LOW, {}),
    telUserMemoryRequest(6, USER_MEMORY_WRITE_APCI, extNumber(0, 1), BEHIND_HIGH, BEHIND_LOW, {0xA5}),
    telUserMemoryResponse(6, 0, BEHIND_HIGH, BEHIND_LOW, {}),
    telUserMemoryRequest(7, USER_MEMORY_READ_APCI, extNumber(0, 0), FIRST_HIGH, FIRST_LOW, {}),
    telUserMemoryResponse(7, 0, FIRST_HIGH, FIRST_LOW, {}),
    telUserMemoryRequest(8, USER_MEMORY_READ_APCI, extNumber(EXTENSION_MAX, 2), 0xFF, 0xFF, {}),
    telUserMemoryResponse(8, EXTENSION_MAX, 0xFF, 0xFF, {}),
    tel(END, 0, 0, 0, nullptr, {0}));

// In verify mode a write in front of the user memory, into the head of the user EEPROM, and one that starts there and
// ends in the user memory are answered with the number 0 (3.5.6.3 Error handling); A_Memory_Read (3.5.3) shows both
// octets unchanged.
static Telegrams headTelegrams = telegrams(
    telConnect(),
    telUserMemoryRequest(0, USER_MEMORY_WRITE_APCI, extNumber(0, 1), IN_FRONT_HIGH, IN_FRONT_LOW, {0xA5}),
    telUserMemoryResponse(0, 0, IN_FRONT_HIGH, IN_FRONT_LOW, {}),
    telUserMemoryRequest(1, USER_MEMORY_WRITE_APCI, extNumber(0, 2), IN_FRONT_HIGH, IN_FRONT_LOW, {0xA5, 0x5A}),
    telUserMemoryResponse(1, 0, IN_FRONT_HIGH, IN_FRONT_LOW, {}),
    telMemoryRead2(2, IN_FRONT_BCU1_HIGH, IN_FRONT_LOW, HEAD_OCTET, FIRST_OCTET),
    tel(END, 0, 0, 0, nullptr, {0}));

// Without verify mode a write has no response (3.5.6.3); the read gets the first response of the device, so its
// sequence number is 0
static Telegrams writeTelegrams = telegrams(
    telConnect(),
    telUserMemoryRequest(0, USER_MEMORY_WRITE_APCI, extNumber(0, 2), FIRST_HIGH, FIRST_LOW, {0xA5, 0x5A}),
    tel(CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}),
    telUserMemoryRequest(1, USER_MEMORY_READ_APCI, extNumber(0, 2), FIRST_HIGH, FIRST_LOW, {}),
    telUserMemoryResponse(0, 0, FIRST_HIGH, FIRST_LOW, {0xA5, 0x5A}),
    tel(END, 0, 0, 0, nullptr, {0}));

// Table 1: a T_Data_Individual (TPCI 00h with the APCI bits 10b) is ignored, there is no response
static Telegrams connectionlessTelegrams = telegrams(
    tel(TEL_RX, 11, 0, 0, nullptr,
        {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x64, 0x02, USER_MEMORY_READ_APCI, extNumber(0, 1), FIRST_HIGH, FIRST_LOW}),
    tel(CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseVerify = makeSystemBTestCase("SYSTEM B A_UserMemory_Read and _Write in verify mode",
                                                      verifyTelegrams.data(), systemBSetupVerifyMode, nullptr);
static Test_Case testCaseHead = makeSystemBTestCase("SYSTEM B A_UserMemory_Write into the head of the user EEPROM",
                                                    headTelegrams.data(), headSetup, nullptr);
static Test_Case testCaseWrite = makeSystemBTestCase("SYSTEM B A_UserMemory_Write without verify mode",
                                                     writeTelegrams.data(), systemBSetup, nullptr);
static Test_Case testCaseConnectionless = makeSystemBTestCase("SYSTEM B A_UserMemory_Read connectionless",
                                                              connectionlessTelegrams.data(), systemBSetup, nullptr);

// KNX 03_03_07 3.5.6.2, 3.5.6.3, Figures 79 to 81
TEST_CASE("SYSTEM B A_UserMemory_Read and _Write at the bounds of the user memory", "[protocol][user-data][systemb]")
{
    executeTest(BCU_07B0, &testCaseVerify);
}

// KNX 03_03_07 3.5.6.3 Error handling
TEST_CASE("SYSTEM B A_UserMemory_Write into the head of the user EEPROM", "[protocol][user-data][systemb]")
{
    executeTest(BCU_07B0, &testCaseHead);
}

// KNX 03_03_07 3.5.6.3
TEST_CASE("SYSTEM B A_UserMemory_Write without verify mode", "[protocol][user-data][systemb]")
{
    executeTest(BCU_07B0, &testCaseWrite);
}

// KNX 03_03_07 Table 1 (p. 9): only T_Data_Connected
TEST_CASE("SYSTEM B ignores a connectionless A_UserMemory_Read", "[protocol][user-data][systemb]")
{
    executeTest(BCU_07B0, &testCaseConnectionless);
}
