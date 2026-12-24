/*
 * Tests for the store of the SYSTEM B user EEPROM: the fields keep their addresses and the writes of the store go
 * through the user EEPROM.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "systemb_test_constants.h"
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/systemb/store.h>
#include <iap_emu.h>
#include <cstdint>
#include <catch.hpp>

namespace
{
    // Addresses of the fields in the user EEPROM of SYSTEM B (from 3300h, the layout the library chose; the spec
    // leaves it to the device), as they were before the store: the head of UserEepromSYSTEMB (the table addresses,
    // the error codes, MCB_FIELD_START, ALLOCATION_SIZE_FIELD_START, KEY_TABLE_START) and the head inherited from
    // BCU2 at 3670h with the offsets of UserEepromBCU2.
    constexpr uint32_t ADDR_TAB_ADDR = 0x3321;         //!< 2 octets, low octet first
    constexpr uint32_t ERROR_CODE_TABLE_4 = 0x3384;    //!< error codes of the tables 0 to 4 from 3380h
    constexpr uint32_t MCB_TABLE_3_ELEMENT_3 = 0x33B8; //!< MCB field from 3390h with 1, 1, 1 and 3 elements of 8 octets
    constexpr uint32_t ALLOCATION_SIZE_TABLE_4 = 0x33D8; //!< segment sizes of the tables 0 to 4 from 33C8h, 4 octets
    constexpr uint32_t KEY_LEVEL_2 = 0x33E4;             //!< keys of the levels 0 to 2 from 33DCh, 4 octets, inverted
    constexpr uint32_t LOAD_STATE_0 = 0x3670;            //!< load states from 3670h
    constexpr uint32_t COMMS_TAB_ADDR = 0x367C;          //!< 2 octets, low octet first
    constexpr uint32_t COMMS_SEG0_ADDR = 0x367E;         //!< 2 octets, low octet first
    constexpr uint32_t EIB_OBJ_ADDR = 0x3682;            //!< 2 octets, low octet first

    constexpr uint32_t ADDR_TABLE = 0;
    constexpr uint32_t COMMS_TABLE = 2;
    constexpr uint32_t APPLICATION_1 = 3;
    constexpr uint32_t APPLICATION_2 = 4;
} // namespace

TEST_CASE("The store of SYSTEM B keeps the fields at the former addresses", "[eeprom-store][systemb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    SystemBStore& store = eeprom.store();

    REQUIRE(store.setTableAddr(ADDR_TABLE, 0x3A12));
    REQUIRE(store.setErrorCode(APPLICATION_2, 0x07));
    REQUIRE(store.setMcbSize(APPLICATION_1, 0x01020304, 3));
    REQUIRE(store.setAllocationSize(APPLICATION_2, 0x0A0B0C0D));
    REQUIRE(store.setAccessKey(2, 0x11223344));
    REQUIRE(store.setLoadState(1, LOAD_STATE_LOADING));

    CHECK(eeprom.getUInt8(ADDR_TAB_ADDR) == 0x12);
    CHECK(eeprom.getUInt8(ADDR_TAB_ADDR + 1) == 0x3A);
    CHECK(eeprom.getUInt8(ERROR_CODE_TABLE_4) == 0x07);
    CHECK(eeprom.getUInt32(MCB_TABLE_3_ELEMENT_3) == 0x01020304);
    CHECK(eeprom.getUInt32(ALLOCATION_SIZE_TABLE_4) == 0x0A0B0C0D);
    CHECK(eeprom.getUInt32(KEY_LEVEL_2) == ~0x11223344u);
    CHECK(eeprom.getUInt8(LOAD_STATE_0 + 1) == LOAD_STATE_LOADING);
    delete[] eeprom.mirror();
}

TEST_CASE("The store of SYSTEM B and the user EEPROM read the same head", "[eeprom-store][systemb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    const SystemBStore& store = eeprom.store();

    REQUIRE(eeprom.setCommsTabAddr(0x3B00));
    REQUIRE(eeprom.setEibObjAddr(0x3C00));
    REQUIRE(eeprom.setCommsSeg0Addr(0x3D00));
    REQUIRE(eeprom.setLoadState(APPLICATION_1, LOAD_STATE_LOADING));

    CHECK(store.tableAddr(COMMS_TABLE) == 0x3B00);
    CHECK(store.tableAddr(APPLICATION_1) == 0x3C00);
    CHECK(store.tableAddr(APPLICATION_2) == 0x3D00);
    CHECK(store.loadState(APPLICATION_1) == LOAD_STATE_LOADING);
    CHECK(eeprom.getUInt8(COMMS_TAB_ADDR + 1) == 0x3B);
    CHECK(eeprom.getUInt8(EIB_OBJ_ADDR + 1) == 0x3C);
    CHECK(eeprom.getUInt8(COMMS_SEG0_ADDR + 1) == 0x3D);
    delete[] eeprom.mirror();
}

TEST_CASE("The writes of the store of SYSTEM B are flushed with the user EEPROM", "[eeprom-store][systemb]")
{
    constexpr uint8_t VALUE = 0x5A;
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    SystemBStore& store = eeprom.store();
    REQUIRE_FALSE(eeprom.isModified());

    REQUIRE(store.write(UserEepromSYSTEMB::ALLOCATION_START, &VALUE, 1));
    CHECK(eeprom.isModified());
    CHECK(store.modified());

    REQUIRE(store.flush());
    CHECK_FALSE(eeprom.isModified());
    CHECK_FALSE(store.modified());
    delete[] eeprom.mirror();

    UserEepromSYSTEMB restarted; // reads the flash copy
    CHECK(restarted.getUInt8(UserEepromSYSTEMB::ALLOCATION_START) == VALUE);
    delete[] restarted.mirror();
}
