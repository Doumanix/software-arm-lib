/*
 * BCU1 table boundary regression tests
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>
#include "padded_user_eeprom.h"

namespace
{
    // Padding exposes logical EEPROM overreads without crossing the host allocation.
    class PaddedBcu1 final : public BCU1
    {
    public:
        PaddedBcu1() :
            PaddedBcu1(new PaddedEepromBCU1(1024))
        {}

    private:
        explicit PaddedBcu1(UserEepromBCU1* eeprom) :
            BCU1(new UserRamBCU1(), eeprom, new ComObjectsBCU1(this), new AddrTablesBCU1(eeprom))
        {
            bus->setAddressTable(addrTables);
        }
    };

    struct TableFixture
    {
        PaddedBcu1 bcu;

        TableFixture()
        {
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

TEST_CASE("BCU1 oversized address count cannot find bytes beyond EEPROM", "[table_bounds]")
{
    IAP_Init_Flash(0xff);
    TableFixture f;
    uint8_t* eeprom = f.bcu.userEeprom->userEepromData;
    eeprom[0x16] = 0xff;
    eeprom[0x17 + 2 * 200] = 0x55;
    eeprom[0x18 + 2 * 200] = 0xaa;
    CHECK(f.bcu.addrTables->indexOfAddr(0x55aa) == -1);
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

TEST_CASE("BCU1 address table reads stop at the end of the EEPROM", "[table_bounds]")
{
    IAP_Init_Flash(0xff);
    TableFixture f;
    uint8_t* eeprom = f.bcu.userEeprom->userEepromData;
    eeprom[AddrTableOffset] = 0xff;
    plantBeyond(eeprom);
    eeprom[0xff] = 0x42; // last byte of the EEPROM

    CHECK(f.bcu.addrTables->addrCount() == 0xff);

    constexpr uint32_t LastOffset = 0xff - AddrTableOffset;
    uint8_t buffer[2] = {0x11, 0x22};
    REQUIRE(f.bcu.addrTables->readAddrTable(LastOffset, buffer, 1));
    CHECK(buffer[0] == 0x42);

    buffer[0] = 0x11;
    CHECK_FALSE(f.bcu.addrTables->readAddrTable(LastOffset, buffer, 2));
    CHECK_FALSE(f.bcu.addrTables->readAddrTable(BeyondOffset, buffer, 2));
    CHECK(buffer[0] == 0x11);
    CHECK(buffer[1] == 0x22);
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
