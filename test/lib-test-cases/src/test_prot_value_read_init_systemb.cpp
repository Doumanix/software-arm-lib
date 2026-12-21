/*
 * Protocol tests of "Value Read on initialisation" of SYSTEM B (mask version 07B0h): a group object with the flag in
 * its descriptor (bit 13, KNX Spec 03_05_01 4.18.6.2.4.1.1 Table 87) sends an A_GroupValue_Read to its group address
 * after the reset of the application (03_05_01 4.18.6.2.4.1.3).
 *
 * 03_05_01 4.18.6.2.4.1.3 (p. 271): "the RAM-flags of the Group Object shall be set after reset of the application and
 * consequently an A_GroupValue_Read shall be issued". The library sets them once after the start if the application
 * is running and sends one telegram per loop through the normal send queue, so communication enable and transmit
 * enable of the object are conditions like for every other transmission. A change to loaded without a reset is no
 * reset of the application and does not trigger a read.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include <sblib/eib/typesSYSTEMB.h>
#include "prot_systemb_telegrams.h"

#include <initializer_list>

#include <catch.hpp> // If possible, include catch.hpp as last header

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
        return &bcuUnderTest->userEeprom->mirror()[address - bcuUnderTest->userEeprom->startAddr()];
    }

    /** Writes the 2 octets @p value high octet first at @p ptr and returns the place behind them */
    uint8_t* putWord(uint8_t* ptr, const int value)
    {
        ptr[0] = value >> 8;
        ptr[1] = value & 255;
        return ptr + sizeof(uint16_t);
    }

    /** Association (KNX 03_05_01 4.17.5.2.5, format 1): TSAP (index of the group address) and ASAP (group object) */
    struct Association
    {
        uint16_t tsap;
        uint16_t asap;
    };

    /** Descriptor of a group object of SYSTEM B (KNX 03_05_01 4.18.6.2.4.1.1): config octet and type octet */
    struct GroupObject
    {
        uint8_t config;
        uint8_t type;
    };

    /** Address table (KNX 03_05_01 4.16.8.2.4): the number of group addresses, then the group addresses */
    void putAddressTable(const uint16_t address, const std::initializer_list<uint16_t> groupAddresses)
    {
        uint8_t* next = putWord(memory(address), static_cast<int>(groupAddresses.size()));
        for (const uint16_t groupAddress: groupAddresses)
        {
            next = putWord(next, groupAddress);
        }
    }

    /** Association table in format 1 (KNX 03_05_01 4.17.5.2.5): the number of associations, then the associations */
    void putAssociationTable(const uint16_t address, const std::initializer_list<Association> associations)
    {
        uint8_t* next = putWord(memory(address), static_cast<int>(associations.size()));
        for (const Association& association: associations)
        {
            next = putWord(next, association.tsap);
            next = putWord(next, association.asap);
        }
    }

    /** Group object table of SYSTEM B: the number of group objects, then their descriptors */
    void putGroupObjectTable(const uint16_t address, const std::initializer_list<GroupObject> objects)
    {
        uint8_t* next = putWord(memory(address), static_cast<int>(objects.size()));
        for (const GroupObject& object: objects)
        {
            *next++ = object.config;
            *next++ = object.type;
        }
    }

    // the application is running (run state 1 after begin) with the loaded tables
    void eepromSetup()
    {
        auto* userEeprom = static_cast<SYSTEMB*>(bcuUnderTest)->userEeprom;
        REQUIRE(userEeprom->setAddrTabAddr(ADDR_TABLE_ADDRESS));
        REQUIRE(userEeprom->setAssocTabAddr(ASSOC_TABLE_ADDRESS));
        userEeprom->setCommsTabAddr(OBJECT_TABLE_ADDRESS);

        putAddressTable(ADDR_TABLE_ADDRESS, {GROUP_ADDRESS1, GROUP_ADDRESS2});
        // the group address with the index 1 to the object 1, the index 2 to the object 2
        putAssociationTable(ASSOC_TABLE_ADDRESS, {{1, 1}, {2, 2}});
        putGroupObjectTable(OBJECT_TABLE_ADDRESS, {{scenario.config1, BYTE_1}, {scenario.config2, BYTE_1}});

        REQUIRE(userEeprom->setLoadState(1, LS_LOADED));
        REQUIRE(userEeprom->setLoadState(2, LS_LOADED));
        REQUIRE(userEeprom->setLoadState(3, scenario.loadStateGroupObjectTable));
        REQUIRE(userEeprom->setLoadState(4, LS_LOADED));
    }
}

// A_GroupValue_Read to the group address, low priority, hop count 6, source is the own address
static Telegrams telGroupReadTx(const int ga)
{
    return telegrams(
        tel(TEL_TX, 8, 0, 0, nullptr, {0xBC, 0xA0, 0x00, (ga) >> 8, (ga) & 0xFF, 0xE1, 0x00, 0x00}));
}

// the group telegrams are limited to 28 per second, a pause of 100 ms lets one pass
static Telegrams telPause()
{
    return telegrams(
        tel(TIMER_TICK, 100, 0, 0, nullptr, {0}));
}
static Telegrams telPauseLong()
{
    return telegrams(
        tel(TIMER_TICK, 2000, 0, 0, nullptr, {0}));
}
static Telegrams telLoop()
{
    return telegrams(
        tel(LOOP, 0, 1, 0, nullptr, {0}));
}
static Telegrams telNoTelegram()
{
    return telegrams(
        tel(CHECK_TX_BUFFER, 0, 0, 0, nullptr, {0}));
}

// the first read starts with the first loop, the second one only after the next send pause and no read follows later
static Telegrams telNothingMore()
{
    return telegrams(
        telPause(), telLoop(), telLoop(), telNoTelegram(), telPauseLong(), telLoop(), telLoop(), telNoTelegram());
}

static Telegrams oneObjectTelegrams = telegrams(
    telPause(), telLoop(), telGroupReadTx(GROUP_ADDRESS1),
    telNothingMore(),
    tel(END, 0, 0, 0, nullptr, {0}));

static Telegrams twoObjectsTelegrams = telegrams(
    telPause(), telLoop(), telGroupReadTx(GROUP_ADDRESS1),
    telPause(), telLoop(), telGroupReadTx(GROUP_ADDRESS2),
    telNothingMore(),
    tel(END, 0, 0, 0, nullptr, {0}));

static Telegrams noTelegramTelegrams = telegrams(
    telNothingMore(),
    tel(END, 0, 0, 0, nullptr, {0}));

// the group object table becomes loaded while the application runs, without a new begin()
static void loadGroupObjectTable([[maybe_unused]] void* state, [[maybe_unused]] unsigned int variable)
{
    auto* userEeprom = static_cast<SYSTEMB*>(bcuUnderTest)->userEeprom;
    REQUIRE(userEeprom->setLoadState(3, LS_LOADED));
}

// the start with the group object table not loaded reads nothing and the later change to loaded does not read either
static Telegrams loadedLaterTelegrams = telegrams(
    telPause(), telLoop(), telLoop(), telLoop(), telNoTelegram(),
    tel(LOOP, 0, 1, 0, loadGroupObjectTable, {0}),
    telNothingMore(),
    tel(END, 0, 0, 0, nullptr, {0}));

static Test_Case testCaseReadInit =
    makeSystemBTestCase("SYSTEM B value read on initialisation", oneObjectTelegrams.data(), systemBSetup, eepromSetup);
static Test_Case testCaseReadInitTwo =
    makeSystemBTestCase("SYSTEM B value read on initialisation of two objects",
                        twoObjectsTelegrams.data(), systemBSetup, eepromSetup);
static Test_Case testCaseNoRead =
    makeSystemBTestCase("SYSTEM B no value read on initialisation",
                        noTelegramTelegrams.data(), systemBSetup, eepromSetup);
static Test_Case testCaseLoadedLater =
    makeSystemBTestCase("SYSTEM B no value read after a later change to loaded",
                        loadedLaterTelegrams.data(), systemBSetup, eepromSetup);

TEST_CASE("SYSTEM B value read on initialisation sends one read",
          "[protocol][value-read-init][systemB]")
{
    // object 1 with the flag, object 2 without
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), ENABLED, LS_LOADED};
    executeTest(BCU_07B0, &testCaseReadInit);
}

TEST_CASE("SYSTEM B value read on initialisation of two objects",
          "[protocol][value-read-init][systemB]")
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
          "[protocol][value-read-init][systemB]")
{
    // the objects have the flag, but the common send path needs communication enable and transmit enable
    const uint8_t noCommunication = ENABLED & ~COMCONF_COMM;
    const uint8_t noTransmit = ENABLED & ~COMCONF_TRANS;
    scenario = {static_cast<uint8_t>(noCommunication | VALUE_READ), static_cast<uint8_t>(noTransmit | VALUE_READ),
                LS_LOADED};
    executeTest(BCU_07B0, &testCaseNoRead);
}

TEST_CASE("SYSTEM B no value read if the application is not loaded",
          "[protocol][value-read-init][systemB]")
{
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), static_cast<uint8_t>(ENABLED | VALUE_READ), LS_UNLOADED};
    executeTest(BCU_07B0, &testCaseNoRead);
}

TEST_CASE("SYSTEM B no value read if the application is loaded later without a reset",
          "[protocol][value-read-init][systemB]")
{
    scenario = {static_cast<uint8_t>(ENABLED | VALUE_READ), static_cast<uint8_t>(ENABLED | VALUE_READ), LS_UNLOADED};
    executeTest(BCU_07B0, &testCaseLoadedLater);
}
