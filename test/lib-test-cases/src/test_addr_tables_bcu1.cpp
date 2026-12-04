/*
 * Tests for the BCU1 address table (addr_tablesBCU1.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <catch.hpp> // If possible, include catch.hpp as last header

#include <cstdint>
#include <iap_emu.h>
#include <sblib/eib/addr_tablesBCU1.h>
#include <sblib/eib/userEepromBCU1.h>

namespace
{
    struct AddressFixture
    {
        UserEepromBCU1 eeprom;
        AddrTablesBCU1 table;

        AddressFixture() : table(&eeprom)
        {
            // Backing beyond the real 256 byte EEPROM makes a read past the table observable without UB
            delete[] eeprom.userEepromData;
            eeprom.userEepromData = new uint8_t[0x240]();
            REQUIRE(eeprom.setOwnAddressInAddrTable(0x1165));
        }

        ~AddressFixture()
        {
            delete[] eeprom.userEepromData;
        }

        void address(const int index, const int value)
        {
            uint8_t* p = eeprom.addrTab() + 2 * index;
            p[0] = value >> 8;
            p[1] = value & 255;
        }
    };
}

TEST_CASE("BCU1 address table count includes the individual address", "[addr_tables_bcu1]")
{
    IAP_Init_Flash(0xff);
    AddressFixture f;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.3.3.1), none of them has an index. The bus accepts
    // them, see test/rp2350-host/src/test_bus_t9.cpp:1359
    SECTION("count zero has no index")
    {
        f.eeprom.setAddrTabSize(0);
        f.address(1, 0x1401);
        CHECK(f.table.indexOfAddr(0x1165) == -1);
        CHECK(f.table.indexOfAddr(0x1401) == -1);
    }

    SECTION("count one holds only the individual address")
    {
        f.eeprom.setAddrTabSize(1);
        f.address(1, 0x1401);
        CHECK(f.table.indexOfAddr(0x1165) == -1);
        CHECK(f.table.indexOfAddr(0x1401) == -1);
    }

    SECTION("entry behind the counted table is not found")
    {
        f.eeprom.setAddrTabSize(2);
        f.address(1, 0x0064);
        f.address(2, 0x1401);
        CHECK(f.table.indexOfAddr(0x0064) == 1);
        CHECK(f.table.indexOfAddr(0x1401) == -1);
        CHECK(f.table.indexOfAddr(0x1165) == -1);
        CHECK(f.table.indexOfAddr(0x2222) == -1);
    }

    SECTION("maximum count of the 256 byte BCU1 EEPROM")
    {
        // The count is at offset 0x16, the addresses start at 0x17. 116 entries end at 0xfe, 0xff is the checksum.
        constexpr int n = 116;
        f.eeprom.setAddrTabSize(n);
        for (int i = 1; i < n; ++i)
        {
            f.address(i, 0x2000 + i);
        }
        f.address(n, 0xa55a); // checksum bytes, never a table member
        CHECK(f.table.indexOfAddr(0x2001) == 1);
        CHECK(f.table.indexOfAddr(0x2000 + n - 1) == n - 1);
        CHECK(f.table.indexOfAddr(0xa55a) == -1);
        CHECK(f.table.indexOfAddr(0x3333) == -1);
    }

    SECTION("117 entries run into the checksum and find nothing")
    {
        // Entry 116 would cover the checksum at 0xff (userEepromBCU1.h, checksumOffset)
        constexpr int n = 117;
        f.eeprom.setAddrTabSize(n);
        for (int i = 1; i < n; ++i)
        {
            f.address(i, 0x2000 + i);
        }
        CHECK(f.table.indexOfAddr(0x2001) == -1);
        CHECK(f.table.indexOfAddr(0x2000 + n - 2) == -1);
        uint8_t checksum = 0;
        CHECK_FALSE(f.table.readAddrTable(1 + 2 * (n - 1), &checksum, 1));
    }

    SECTION("maximum encoded count in synthetic extended backing")
    {
        // 255 cannot fit in BCU1 EEPROM and must be rejected before scanning.
        constexpr int n = 255;
        f.eeprom.setAddrTabSize(n);
        for (int i = 1; i < n; ++i)
        {
            f.address(i, 0x3000 + i);
        }
        f.address(n, 0xb66b);
        CHECK(f.table.indexOfAddr(0x3000 + n - 1) == -1);
        CHECK(f.table.indexOfAddr(0xb66b) == -1);
    }
}
