/*
 * BCU1 table boundary regression tests
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>

namespace
{
    struct TableFixture
    {
        BCU1 bcu;

        TableFixture()
        {
            // Padding exposes logical EEPROM overreads without crossing the host allocation.
            delete[] bcu.userEeprom->userEepromData;
            bcu.userEeprom->userEepromData = new uint8_t[1024]();
            uint8_t* eeprom = bcu.userEeprom->userEepromData;
            eeprom[0x16] = 2;
            eeprom[0x19] = 0;
            eeprom[0x1a] = 100;
            static_cast<UserEepromBCU1*>(bcu.userEeprom)->setCommsTabPtr(0x20);
            eeprom[0x20] = 1;
            eeprom[0x21] = 0xc0;
            eeprom[0x22] = 0xd0;
            eeprom[0x23] = COMCONF_COMM | COMCONF_WRITE;
            eeprom[0x24] = BIT_1;
        }
    };
}

TEST_CASE("BCU1 valid table entries remain accessible", "[table_bounds]")
{
    IAP_Init_Flash(0xff);
    TableFixture f;
    auto* objects = static_cast<ComObjectsBCU1*>(f.bcu.comObjects);
    CHECK(f.bcu.addrTables->indexOfAddr(100) == 1);
    REQUIRE(objects->objectConfigBCU1(0) != nullptr);
    CHECK(objects->objectConfig(0).config == (COMCONF_COMM | COMCONF_WRITE));
    CHECK(objects->objectValuePtr(0) != nullptr);
}

TEST_CASE("BCU1 object indices stay within count and EEPROM", "[table_bounds]")
{
    IAP_Init_Flash(0xff);
    TableFixture f;
    auto* objects = static_cast<ComObjectsBCU1*>(f.bcu.comObjects);
    CHECK(objects->objectConfigBCU1(-1) == nullptr);
    CHECK(objects->objectConfigBCU1(1) == nullptr);
    CHECK(objects->objectConfigBCU1(255) == nullptr);
    static_cast<UserEepromBCU1*>(f.bcu.userEeprom)->setCommsTabPtr(0xfe);
    f.bcu.userEeprom->userEepromData[0xfe] = 1;
    CHECK(objects->objectConfigBCU1(0) == nullptr);
}

TEST_CASE("BCU1 absent object table returns disabled configuration", "[table_null]")
{
    IAP_Init_Flash(0xff);
    TableFixture f;
    static_cast<UserEepromBCU1*>(f.bcu.userEeprom)->setCommsTabPtr(0);
    auto* objects = static_cast<ComObjectsBCU1*>(f.bcu.comObjects);
    CHECK(objects->objectConfigBCU1(0) == nullptr);
    CHECK(objects->objectValuePtr(0) == nullptr);
    CHECK(objects->objectConfig(0).config == 0);
}

namespace
{
    /// Makes the protected firstObjectAddr() callable, on the tables of the fixture
    struct ObjectsProbe : ComObjectsBCU1
    {
        explicit ObjectsProbe(BcuDefault* bcuInstance) : ComObjectsBCU1(bcuInstance) {}
        using ComObjectsBCU1::firstObjectAddr;
    };

    constexpr uint32_t AddrTableOffset = 0x16;      // the BCU1 address table starts with its size at 0x0116
    constexpr uint32_t BeyondIndex = 200;            // entry 200 ends behind the 256 bytes of the BCU1 EEPROM
    constexpr uint32_t BeyondOffset = 1 + 2 * BeyondIndex;

    /// Plants an address behind the end of the EEPROM, inside the padding of the fixture
    void plantBeyond(uint8_t* eeprom)
    {
        eeprom[AddrTableOffset + BeyondOffset] = 0x55;
        eeprom[AddrTableOffset + BeyondOffset + 1] = 0xaa;
    }
}

TEST_CASE("BCU1 group address of an object is not taken from behind the EEPROM", "[table_bounds]")
{
    IAP_Init_Flash(0xff);
    TableFixture f;
    uint8_t* eeprom = f.bcu.userEeprom->userEepromData;
    REQUIRE(static_cast<UserEepromBCU1*>(f.bcu.userEeprom)->setAssocTabPtr(0x30));
    eeprom[0x30] = 1; // one association: address table index, object number
    eeprom[0x32] = 0;
    ObjectsProbe objects(&f.bcu);

    SECTION("an entry inside the EEPROM is found")
    {
        eeprom[0x31] = 1;
        CHECK(objects.firstObjectAddr(0) == 100);
    }

    SECTION("an entry behind the EEPROM gives no address")
    {
        eeprom[AddrTableOffset] = 0xff;
        plantBeyond(eeprom);
        eeprom[0x31] = BeyondIndex;
        CHECK(objects.firstObjectAddr(0) == 0);
    }
}
