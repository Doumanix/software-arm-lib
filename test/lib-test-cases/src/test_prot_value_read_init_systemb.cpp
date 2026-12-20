/*
 * Protocol tests of "Value Read on initialisation" of SYSTEM B (mask version 07B0h): a group object with the flag in
 * its descriptor (bit 13, KNX Spec 03_05_01 4.18.6.2.4.1.1 Table 87) sends an A_GroupValue_Read to its group address
 * after the reset of the application (03_05_01 4.18.6.2.4.1.3).
 *
 * Current behaviour, the spec leaves it open: 03_05_01 4.18.6.2.4.1.3 (p. 271) only says that the value shall be
 * updated after the reset. The library sends the read once after the start if the application is running, one telegram
 * per loop through the normal send queue. Communication enable and transmit enable of the object are conditions, like
 * for every other transmission. A change to loaded without a reset does not trigger a read. The test cases that rely
 * on this have the tag [interpretation].
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/typesSYSTEMB.h>
#include "prot_systemb_telegrams.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

#define MANUFACTURER (0x0004)
#define DEVICE       (0x2060)
#define VERSION      (0x01)

#define OWN_KNX_ADDRESS (0xA000) // own address 10.0.0

namespace
{
    constexpr uint16_t ADDR_TABLE_ADDRESS = 0x3400;
    constexpr uint16_t ASSOC_TABLE_ADDRESS = 0x3800;
    constexpr uint16_t OBJECT_TABLE_ADDRESS = 0x3900;

    // group addresses 1/0/1 and 1/0/2, the objects 1 and 2 (objno 0 and 1) are associated with them
    constexpr uint16_t GROUP_ADDRESS1 = 0x0801;
    constexpr uint16_t GROUP_ADDRESS2 = 0x0802;

    constexpr uint8_t ENABLED = COMCONF_TRANS | COMCONF_COMM | COMCONF_WRITE | COMCONF_PRIO_LOW;
    constexpr uint8_t VALUE_READ = COMCONF_SYSTEMB_VALUE_READ_INIT;

    // the descriptors (upper octet) of the two objects and the load state of the group object table (object 3)
    struct Scenario
    {
        uint8_t config1;
        uint8_t config2;
        uint8_t loadStateGroupObjectTable;
    };
    Scenario scenario = {ENABLED, ENABLED, LS_LOADED};

    uint8_t* memory(const uint16_t address)
    {
        return &bcuUnderTest->userEeprom->userEepromData[address - bcuUnderTest->userEeprom->startAddr()];
    }

    void putWord(uint8_t* ptr, const int value)
    {
        ptr[0] = value >> 8;
        ptr[1] = value & 255;
    }

    // the application is running (run state 1 after begin) with the loaded tables
    void eepromSetup()
    {
        auto* userEeprom = static_cast<SYSTEMB*>(bcuUnderTest)->userEeprom;
        REQUIRE(userEeprom->setAddrTabAddr(ADDR_TABLE_ADDRESS));
        REQUIRE(userEeprom->setAssocTabAddr(ASSOC_TABLE_ADDRESS));
        userEeprom->setCommsTabAddr(OBJECT_TABLE_ADDRESS);

        putWord(memory(ADDR_TABLE_ADDRESS), 2);
        putWord(memory(ADDR_TABLE_ADDRESS) + 2, GROUP_ADDRESS1);
        putWord(memory(ADDR_TABLE_ADDRESS) + 4, GROUP_ADDRESS2);

        putWord(memory(ASSOC_TABLE_ADDRESS), 2);
        putWord(memory(ASSOC_TABLE_ADDRESS) + 2, 1);
        putWord(memory(ASSOC_TABLE_ADDRESS) + 4, 1);
        putWord(memory(ASSOC_TABLE_ADDRESS) + 6, 2);
        putWord(memory(ASSOC_TABLE_ADDRESS) + 8, 2);

        uint8_t* objects = memory(OBJECT_TABLE_ADDRESS);
        putWord(objects, 2);
        objects[2] = scenario.config1;
        objects[3] = BYTE_1;
        objects[4] = scenario.config2;
        objects[5] = BYTE_1;

        REQUIRE(userEeprom->setLoadState(1, LS_LOADED));
        REQUIRE(userEeprom->setLoadState(2, LS_LOADED));
        REQUIRE(userEeprom->setLoadState(3, scenario.loadStateGroupObjectTable));
        REQUIRE(userEeprom->setLoadState(4, LS_LOADED));
    }
}

static void tc_setup(Telegram* tel, uint16_t telCount)
{
    bcuUnderTest->setOwnAddress(OWN_KNX_ADDRESS);
    telegramPreparation(bcuUnderTest, tel, telCount);
}

// A_GroupValue_Read to the group address, low priority, hop count 6, source is the own address
#define TEL_GROUP_READ_TX(ga) \
    {TEL_TX, 8, 0, 0, nullptr, {0xBC, 0xA0, 0x00, (ga) >> 8, (ga) & 0xFF, 0xE1, 0x00, 0x00}}

// the group telegrams are limited to 28 per second, a pause of 100 ms lets one pass
#define TEL_PAUSE {TIMER_TICK, 100, 0, 0, nullptr, {0}}
#define TEL_PAUSE_LONG {TIMER_TICK, 2000, 0, 0, nullptr, {0}}
#define TEL_LOOP {LOOP, 0, 1, 0, nullptr, {0}}
#define TEL_NO_TELEGRAM {CHECK_TX_BUFFER, 0, 0, 0, nullptr, {0}}

// the first read starts with the first loop, the second one only after the next send pause and no read follows later
#define TEL_NOTHING_MORE \
    TEL_PAUSE, TEL_LOOP, TEL_LOOP, TEL_NO_TELEGRAM, TEL_PAUSE_LONG, TEL_LOOP, TEL_LOOP, TEL_NO_TELEGRAM

static Telegram oneObjectTelegrams[] =
{
    TEL_PAUSE, TEL_LOOP, TEL_GROUP_READ_TX(GROUP_ADDRESS1),
    TEL_NOTHING_MORE,
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram twoObjectsTelegrams[] =
{
    TEL_PAUSE, TEL_LOOP, TEL_GROUP_READ_TX(GROUP_ADDRESS1),
    TEL_PAUSE, TEL_LOOP, TEL_GROUP_READ_TX(GROUP_ADDRESS2),
    TEL_NOTHING_MORE,
    {END, 0, 0, 0, nullptr, {0}}
};

static Telegram noTelegramTelegrams[] =
{
    TEL_NOTHING_MORE,
    {END, 0, 0, 0, nullptr, {0}}
};

// the group object table becomes loaded while the application runs, without a new begin()
static void loadGroupObjectTable([[maybe_unused]] void* state, [[maybe_unused]] unsigned int variable)
{
    auto* userEeprom = static_cast<SYSTEMB*>(bcuUnderTest)->userEeprom;
    REQUIRE(userEeprom->setLoadState(3, LS_LOADED));
}

// the start with the group object table not loaded reads nothing and the later change to loaded does not read either
static Telegram loadedLaterTelegrams[] =
{
    TEL_PAUSE, TEL_LOOP, TEL_LOOP, TEL_LOOP, TEL_NO_TELEGRAM,
    {LOOP, 0, 1, 0, loadGroupObjectTable, {0}},
    TEL_NOTHING_MORE,
    {END, 0, 0, 0, nullptr, {0}}
};

#define READ_INIT_TEST_CASE(NAME, TITLE, TELEGRAMS) \
    static Test_Case NAME = \
        {TITLE, MANUFACTURER, DEVICE, VERSION, 0, eepromSetup, tc_setup, nullptr, nullptr, nullptr, TELEGRAMS}
READ_INIT_TEST_CASE(testCaseReadInit, "SYSTEM B value read on initialisation", oneObjectTelegrams);
READ_INIT_TEST_CASE(testCaseReadInitTwo, "SYSTEM B value read on initialisation of two objects", twoObjectsTelegrams);
READ_INIT_TEST_CASE(testCaseNoRead, "SYSTEM B no value read on initialisation", noTelegramTelegrams);
READ_INIT_TEST_CASE(testCaseLoadedLater, "SYSTEM B no value read after a later change to loaded", loadedLaterTelegrams);

TEST_CASE("SYSTEM B value read on initialisation sends one read",
          "[protocol][value-read-init][systemB][interpretation]")
{
    // object 1 with the flag, object 2 without
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), ENABLED, LS_LOADED};
    executeTest(BCU_07B0, &testCaseReadInit);
}

TEST_CASE("SYSTEM B value read on initialisation of two objects",
          "[protocol][value-read-init][systemB][interpretation]")
{
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), static_cast<uint8_t>(ENABLED | VALUE_READ), LS_LOADED};
    executeTest(BCU_07B0, &testCaseReadInitTwo);
}

TEST_CASE("SYSTEM B no value read without the flag", "[protocol][value-read-init]")
{
    scenario = {ENABLED, ENABLED, LS_LOADED};
    executeTest(BCU_07B0, &testCaseNoRead);
}

TEST_CASE("SYSTEM B no value read without communication or transmit enable",
          "[protocol][value-read-init][systemB][interpretation]")
{
    // the objects have the flag, but the common send path needs communication enable and transmit enable
    const uint8_t noCommunication = ENABLED & ~COMCONF_COMM;
    const uint8_t noTransmit = ENABLED & ~COMCONF_TRANS;
    scenario = {static_cast<uint8_t>(noCommunication | VALUE_READ), static_cast<uint8_t>(noTransmit | VALUE_READ),
                LS_LOADED};
    executeTest(BCU_07B0, &testCaseNoRead);
}

TEST_CASE("SYSTEM B no value read if the application is not loaded",
          "[protocol][value-read-init][systemB][interpretation]")
{
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), static_cast<uint8_t>(ENABLED | VALUE_READ), LS_UNLOADED};
    executeTest(BCU_07B0, &testCaseNoRead);
}

TEST_CASE("SYSTEM B no value read if the application is loaded later without a reset",
          "[protocol][value-read-init][systemB][interpretation]")
{
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), static_cast<uint8_t>(ENABLED | VALUE_READ), LS_UNLOADED};
    executeTest(BCU_07B0, &testCaseLoadedLater);
}
