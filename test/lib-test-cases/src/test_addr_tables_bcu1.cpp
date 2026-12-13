/*
 * Tests for the BCU1 address table (addr_tablesBCU1.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <cstdint>
#include <iap_emu.h>
#include <sblib/eib/addr_tablesBCU1.h>
#include <sblib/eib/userEepromBCU1.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /// Backing of the fixture, beyond the real 256 byte EEPROM
    constexpr uint32_t PaddedEepromSize = 0x240;

    /// The checksum of the BCU1 EEPROM is at 0x1ff (userEepromBCU1.h, checksumOffset), the byte in front of it
    constexpr uint32_t LastByteInFrontOfChecksum = 0xfe;

    /// Largest value of the 1 octet count of the address table
    constexpr int LargestCount = 0xff;

    /// BCU1 user EEPROM with a mirror beyond the real 256 bytes: a read past the table is observable without UB
    class PaddedUserEepromBCU1 final : public UserEepromBCU1
    {
    public:
        PaddedUserEepromBCU1()
        {
            delete[] userEepromData;
            userEepromData = new uint8_t[PaddedEepromSize]();
        }

        ~PaddedUserEepromBCU1() override
        {
            delete[] userEepromData;
        }
    };

    struct AddressFixture
    {
        PaddedUserEepromBCU1 userEeprom;
        AddrTablesBCU1 table;

        AddressFixture() : table(&userEeprom)
        {
            REQUIRE(userEeprom.setOwnAddressInAddrTable(0x1165));
        }

        void address(const int index, const int value)
        {
            uint8_t* entry = &userEeprom.mirror()[UserEepromBCU1::addrTabOffset + 2 * index];
            entry[0] = value >> 8;
            entry[1] = value & 255;
        }
    };
}

TEST_CASE("BCU1 address table count includes the individual address", "[addr_tables_bcu1]")
{
    IAP_Init_Flash(0xff);
    AddressFixture fixture;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.3.3.1), none of them has an index. The bus accepts
    // them in Bus::handleTelegram()
    SECTION("count zero has no index")
    {
        fixture.userEeprom.setUInt8(fixture.userEeprom.startAddr() + UserEepromBCU1::addrTabSizeOffset, 0);
        fixture.address(1, 0x1401);
        CHECK(fixture.table.indexOfAddr(0x1165) == -1);
        CHECK(fixture.table.indexOfAddr(0x1401) == -1);
    }

    SECTION("count one holds only the individual address")
    {
        fixture.userEeprom.setUInt8(fixture.userEeprom.startAddr() + UserEepromBCU1::addrTabSizeOffset, 1);
        fixture.address(1, 0x1401);
        CHECK(fixture.table.indexOfAddr(0x1165) == -1);
        CHECK(fixture.table.indexOfAddr(0x1401) == -1);
    }

    SECTION("entry behind the counted table is not found")
    {
        fixture.userEeprom.setUInt8(fixture.userEeprom.startAddr() + UserEepromBCU1::addrTabSizeOffset, 2);
        fixture.address(1, 0x0064);
        fixture.address(2, 0x1401);
        CHECK(fixture.table.indexOfAddr(0x0064) == 1);
        CHECK(fixture.table.indexOfAddr(0x1401) == -1);
        CHECK(fixture.table.indexOfAddr(0x1165) == -1);
        CHECK(fixture.table.indexOfAddr(0x2222) == -1);
    }

    SECTION("maximum count of the 256 byte BCU1 EEPROM")
    {
        // The count is at offset 0x16, the addresses start at 0x17. 116 entries end at 0xfe, 0xff is the checksum.
        constexpr int entryCount = 116;
        fixture.userEeprom.setUInt8(fixture.userEeprom.startAddr() + UserEepromBCU1::addrTabSizeOffset, entryCount);
        for (int i = 1; i < entryCount; ++i)
        {
            fixture.address(i, 0x2000 + i);
        }
        fixture.address(entryCount, 0xa55a); // checksum bytes, never a table member
        CHECK(fixture.table.indexOfAddr(0x2001) == 1);
        CHECK(fixture.table.indexOfAddr(0x2000 + entryCount - 1) == entryCount - 1);
        CHECK(fixture.table.indexOfAddr(0xa55a) == -1);
        CHECK(fixture.table.indexOfAddr(0x3333) == -1);
    }

    SECTION("117 entries run into the checksum and find nothing")
    {
        // Entry 116 would cover the checksum at 0xff (userEepromBCU1.h, checksumOffset)
        constexpr int entryCount = 117;
        fixture.userEeprom.setUInt8(fixture.userEeprom.startAddr() + UserEepromBCU1::addrTabSizeOffset, entryCount);
        for (int i = 1; i < entryCount; ++i)
        {
            fixture.address(i, 0x2000 + i);
        }
        CHECK(fixture.table.indexOfAddr(0x2001) == -1);
        CHECK(fixture.table.indexOfAddr(0x2000 + entryCount - 2) == -1);
        uint8_t checksum = 0;
        CHECK_FALSE(fixture.table.readAddrTable(1 + 2 * (entryCount - 1), &checksum, 1));
    }
}

namespace
{
    constexpr int BeyondIndex = 200; // entry 200 ends behind the 256 bytes of the BCU1 EEPROM
    constexpr uint32_t BeyondOffset = 1 + 2 * BeyondIndex;
}

TEST_CASE("BCU1 address table reads stop in front of the checksum of the EEPROM", "[addr_tables_bcu1]")
{
    IAP_Init_Flash(0xff);
    AddressFixture fixture;
    fixture.userEeprom.setUInt8(fixture.userEeprom.startAddr() + UserEepromBCU1::addrTabSizeOffset, LargestCount);
    fixture.address(BeyondIndex, 0x55aa);
    fixture.userEeprom.mirror()[LastByteInFrontOfChecksum] = 0x42;

    uint16_t length = 0;
    REQUIRE(fixture.table.tableLength(length));
    CHECK(length == LargestCount);

    constexpr uint32_t LastOffset = LastByteInFrontOfChecksum - UserEepromBCU1::addrTableOffset();
    uint8_t buffer[2] = {0x11, 0x22};
    REQUIRE(fixture.table.readAddrTable(LastOffset, buffer, 1));
    CHECK(buffer[0] == 0x42);

    buffer[0] = 0x11;
    CHECK_FALSE(fixture.table.readAddrTable(LastOffset, buffer, 2)); // the second byte is the checksum
    CHECK_FALSE(fixture.table.readAddrTable(LastOffset + 1, buffer, 1));
    CHECK_FALSE(fixture.table.readAddrTable(BeyondOffset, buffer, 2));
    CHECK(buffer[0] == 0x11);
    CHECK(buffer[1] == 0x22);
}
