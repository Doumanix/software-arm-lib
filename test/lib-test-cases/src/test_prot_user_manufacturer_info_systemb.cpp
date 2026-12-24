/*
 * Protocol tests of A_UserManufacturerInfo_Read (KNX 03_03_07 v02.01.01 3.5.6.5) at SYSTEM B (mask version 07B0h),
 * mandatory for System B as Identification of Application (06 Profiles 4.3 row 8, p. 42). The response holds the low
 * octet of the manufacturer of the device (PID_MANUFACTURER_ID, BcuDefault::begin()) and the manufacturing data of
 * the user EEPROM (the octets 1 and 2 of the BCU memory map, userEepromBCU1.h). Table 1 (p. 9) allows the service only
 * with T_Data_Connected.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    constexpr int MANUFACTURER_ID = SYSTEMB_MANUFACTURER; //!< 0004h, fits into the one octet of the response
    constexpr uint8_t MANUFACTURING_DATA_HIGH = 0xA5;
    constexpr uint8_t MANUFACTURING_DATA_LOW = 0x5A;

    /** systemBSetup() with the manufacturing data in the user EEPROM, written through its Memory API */
    void manufacturingDataSetup(Telegram* tel, const uint16_t telCount)
    {
        systemBSetup(tel, telCount);
        UserEeprom& eeprom = *bcuUnderTest->userEeprom;
        REQUIRE(eeprom.setUInt8(eeprom.startAddr() + UserEepromBCU1::manuDataHOffset, MANUFACTURING_DATA_HIGH));
        REQUIRE(eeprom.setUInt8(eeprom.startAddr() + UserEepromBCU1::manuDataLOffset, MANUFACTURING_DATA_LOW));
    }
} // namespace

static Telegrams connectedTelegrams = telegrams(
    telConnect(),
    telUserManufacturerInfo(0, MANUFACTURER_ID, MANUFACTURING_DATA_HIGH, MANUFACTURING_DATA_LOW),
    tel(END, 0, 0, 0, nullptr, {0}));

// a T_Data_Individual is ignored, there is no response
static Telegrams connectionlessTelegrams = telegrams(
    tel(TEL_RX, 8, 0, 0, nullptr, {0xB0, 0xA0, 0x01, 0xA0, 0x00, 0x61, 0x02, 0xC5}),
    tel(CHECK_TX_BUFFER, 0, 0, 0, nullptr, {}),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseConnected = makeSystemBTestCase("SYSTEM B A_UserManufacturerInfo_Read",
                                                         connectedTelegrams.data(), manufacturingDataSetup, nullptr);
static Test_Case testCaseConnectionless = makeSystemBTestCase("SYSTEM B A_UserManufacturerInfo_Read connectionless",
                                                              connectionlessTelegrams.data(), systemBSetup, nullptr);

// KNX 03_03_07 3.5.6.5 Figures 84 and 85
TEST_CASE("SYSTEM B A_UserManufacturerInfo_Read", "[protocol][user-data][systemb]")
{
    executeTest(BCU_07B0, &testCaseConnected);
}

// KNX 03_03_07 Table 1 (p. 9): only T_Data_Connected
TEST_CASE("SYSTEM B ignores a connectionless A_UserManufacturerInfo_Read", "[protocol][user-data][systemb]")
{
    executeTest(BCU_07B0, &testCaseConnectionless);
}
