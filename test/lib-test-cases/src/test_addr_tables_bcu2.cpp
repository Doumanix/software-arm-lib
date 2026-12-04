/*
 * Tests for the BCU2 and SYSTEMB address tables (addr_tablesBCU2.h, addr_tablesSYSTEMB.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h>

#include <cstdint>
#include <sblib/eib/addr_tablesBCU2.h>
#include <sblib/eib/addr_tablesSYSTEMB.h>

namespace
{
    /**
     * BCU2 table format in the user EEPROM of a MASK0701, AddrTablesBCU2 reads it through the Memory API.
     * The EEPROM behind the counted table makes a read past it observable.
     */
    struct TestAddrTablesBCU2
    {
        static constexpr uint16_t TableAddress = 0x4000;

        MASK0701 bcu;
        uint8_t* bytes;

        TestAddrTablesBCU2()
        {
            IAP_Init_Flash(0xff);
            REQUIRE(bcu.userEeprom->setAddrTabAddr(TableAddress));
            bytes = &bcu.userEeprom->userEepromData[TableAddress - bcu.userEeprom->startAddr()];
        }

        int indexOfAddr(const int addr) { return bcu.addrTables->indexOfAddr(addr); }

        uint16_t tableLength()
        {
            uint16_t length = 0;
            REQUIRE(bcu.addrTables->tableLength(length));
            return length;
        }
    };

    /**
     * SYSTEMB table format in the user EEPROM 0x3300..0x3eff of a SYSTEMB (userEepromSYSTEMB.h), AddrTablesSYSTEMB
     * reads it through the Memory API.
     */
    struct TestAddrTablesSYSTEMB
    {
        static constexpr uint16_t TableAddress = 0x3400;

        SYSTEMB bcu;
        uint8_t* bytes = nullptr;

        TestAddrTablesSYSTEMB()
        {
            IAP_Init_Flash(0xff);
            place(TableAddress);
        }

        void place(const uint16_t address)
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(address));
            bytes = &bcu.userEeprom->userEepromData[address - bcu.userEeprom->startAddr()];
        }

        int indexOfAddr(const int addr) { return bcu.addrTables->indexOfAddr(addr); }

        uint16_t tableLength()
        {
            uint16_t length = 0;
            REQUIRE(bcu.addrTables->tableLength(length));
            return length;
        }
    };

    void putAddress(uint8_t* ptr, const int index, const int value)
    {
        ptr[index * 2] = value >> 8;
        ptr[index * 2 + 1] = value & 255;
    }
}

TEST_CASE("BCU2 address table count includes the individual address", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    TestAddrTablesBCU2 table;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.3.3.1), none of them has an index. The bus accepts
    // them, see test/rp2350-host/src/test_bus_t9.cpp:1359
    SECTION("count zero has no index")
    {
        table.bytes[0] = 0;
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    SECTION("count one holds only the individual address")
    {
        table.bytes[0] = 1;
        putAddress(table.bytes + 1, 0, 0x1165);
        putAddress(table.bytes + 3, 0, 0x1401);
        CHECK(table.indexOfAddr(0x1165) == -1);
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    SECTION("entry behind the counted table is not found")
    {
        table.bytes[0] = 2;
        putAddress(table.bytes + 1, 0, 0x1165);
        putAddress(table.bytes + 3, 0, 0x0064);
        putAddress(table.bytes + 5, 0, 0x1401);
        CHECK(table.indexOfAddr(0x0064) == 1);
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    SECTION("maximum count")
    {
        constexpr int n = 255;
        table.bytes[0] = n;
        putAddress(table.bytes + 1, 0, 0x1165);
        for (int i = 1; i < n; ++i)
        {
            putAddress(table.bytes + 1, i, 0x2000 + i);
        }
        putAddress(table.bytes + 1, n, 0xa55a);
        CHECK(table.indexOfAddr(0x2000 + n - 1) == n - 1);
        CHECK(table.indexOfAddr(0xa55a) == -1);
    }

    SECTION("table over the end of the user memory finds nothing, also in the first chunk")
    {
        // 40 bytes before the end of the UserEeprom 0x3f00..0x4aff, the first chunk of 16 entries fits
        constexpr uint16_t NearEnd = 0x4b00 - 40;
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NearEnd));
        uint8_t* bytes = &table.bcu.userEeprom->userEepromData[NearEnd - table.bcu.userEeprom->startAddr()];
        putAddress(bytes + 1, 0, 0x1165);
        putAddress(bytes + 1, 1, 0x0064);
        bytes[0] = 3;
        CHECK(table.indexOfAddr(0x0064) == 1);
        bytes[0] = 255;
        CHECK(table.indexOfAddr(0x0064) == -1);
    }

    SECTION("the RAM copy of the group addresses drops a table over the end of the user memory as a whole")
    {
        // Same table as above, through the copy of an SPI backend (enabled directly, the bcu keeps the mirror)
        auto* tables = static_cast<AddrTablesBCU2*>(table.bcu.addrTables);
        constexpr uint16_t NearEnd = 0x4b00 - 40;
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NearEnd));
        uint8_t* bytes = &table.bcu.userEeprom->userEepromData[NearEnd - table.bcu.userEeprom->startAddr()];
        putAddress(bytes + 1, 0, 0x1165);
        putAddress(bytes + 1, 1, 0x0064);
        bytes[0] = 3;
        tables->enableGroupAddressCache();
        CHECK(table.indexOfAddr(0x0064) == 1);
        bytes[0] = 255;
        CHECK(table.indexOfAddr(0x0064) == 1); // the copy changes only on a refresh
        tables->refreshGroupAddresses();
        CHECK(table.indexOfAddr(0x0064) == -1);
        bytes[0] = 0;
        tables->refreshGroupAddresses();
        CHECK(table.indexOfAddr(0x0064) == -1);
        bytes[0] = 3;
        tables->refreshGroupAddresses();
        CHECK(table.indexOfAddr(0x0064) == 1);
    }
}

TEST_CASE("BCU2 address table search finds every entry of the largest table", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    // Length 255 is the largest of the 1 octet length field. The search and the RAM copy read chunks of
    // AddrTables::TableReadChunk entries, every position checks also the chunk borders (16/17, 32/33, ...).
    TestAddrTablesBCU2 table;
    auto* tables = static_cast<AddrTablesBCU2*>(table.bcu.addrTables);
    constexpr int n = 255;
    table.bytes[0] = n;
    putAddress(table.bytes + 1, 0, 0x1165);
    for (int i = 1; i < n; ++i)
    {
        putAddress(table.bytes + 1, i, 0x2000 + i);
    }

    SECTION("without the RAM copy")
    {
        for (int i = 1; i < n; ++i)
        {
            CHECK(table.indexOfAddr(0x2000 + i) == i);
        }
    }

    SECTION("with the RAM copy")
    {
        tables->enableGroupAddressCache();
        for (int i = 1; i < n; ++i)
        {
            CHECK(table.indexOfAddr(0x2000 + i) == i);
        }
    }
}

TEST_CASE("BCU2 RAM copy of the group addresses holds the length of the table", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    TestAddrTablesBCU2 table;
    auto* tables = static_cast<AddrTablesBCU2*>(table.bcu.addrTables);
    putAddress(table.bytes + 1, 0, 0x1165);
    putAddress(table.bytes + 1, 1, 0x0064);
    uint8_t length = 0xff;

    SECTION("tableLength() gives the length of the last refresh, readAddrTable() the user EEPROM")
    {
        table.bytes[0] = 0;
        tables->enableGroupAddressCache();
        REQUIRE(tables->readAddrTable(0, &length, 1));
        CHECK(length == 0);
        CHECK(table.tableLength() == 0);
        CHECK(table.indexOfAddr(0x0064) == -1);

        table.bytes[0] = 2;
        CHECK(table.tableLength() == 0); // the copy changes only on a refresh
        REQUIRE(tables->readAddrTable(0, &length, 1)); // the user EEPROM, also for the length alone
        CHECK(length == 2);
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 2);
        CHECK(table.indexOfAddr(0x0064) == 1);

        table.bytes[0] = 1;
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 1);
        CHECK(table.indexOfAddr(0x0064) == -1);

        table.bytes[0] = 255;
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 255);
    }

    SECTION("a table whose length can't be read has no length, also after a table of length 0")
    {
        table.bytes[0] = 0;
        tables->enableGroupAddressCache();
        REQUIRE(table.tableLength() == 0);
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(0xF000)); // neither in the user EEPROM nor in the user RAM
        tables->refreshGroupAddresses();
        uint16_t copied = 0;
        CHECK_FALSE(tables->tableLength(copied));
        CHECK(table.indexOfAddr(0x0064) == -1);
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(TestAddrTablesBCU2::TableAddress));
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 0);
    }

    SECTION("a table read only in part keeps its length, it is no table of length 0")
    {
        // 40 bytes before the end of the UserEeprom 0x3f00..0x4aff, like above
        constexpr uint16_t NearEnd = 0x4b00 - 40;
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NearEnd));
        uint8_t* bytes = &table.bcu.userEeprom->userEepromData[NearEnd - table.bcu.userEeprom->startAddr()];
        putAddress(bytes + 1, 0, 0x1165);
        putAddress(bytes + 1, 1, 0x0064);
        bytes[0] = 0;
        tables->enableGroupAddressCache();
        REQUIRE(table.tableLength() == 0);
        bytes[0] = 255;
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 255);
        CHECK(table.indexOfAddr(0x0064) == -1);
    }
}

TEST_CASE("BCU2 address count is the first byte of the table", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    TestAddrTablesBCU2 table;

    SECTION("individual address with high byte zero")
    {
        table.bytes[0] = 3;
        putAddress(table.bytes + 1, 0, 0x0065);
        CHECK(table.tableLength() == 3);
    }

    SECTION("individual address with high byte not zero")
    {
        table.bytes[0] = 3;
        putAddress(table.bytes + 1, 0, 0x1165);
        CHECK(table.tableLength() == 3);
    }

    SECTION("maximum count")
    {
        table.bytes[0] = 255;
        putAddress(table.bytes + 1, 0, 0xffff);
        CHECK(table.tableLength() == 255);
    }
}

TEST_CASE("SYSTEMB address table count excludes the individual address", "[addr_tables_bcu2]")
{
    TestAddrTablesSYSTEMB table;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.3.3.1), none of them has an index, as for BCU1 and BCU2.
    // The bus accepts them, see test/rp2350-host/src/test_bus_t9.cpp:1359
    SECTION("count zero has no index")
    {
        table.bytes[0] = 0;
        table.bytes[1] = 0;
        putAddress(table.bytes + 2, 0, 0x1401);
        CHECK(table.indexOfAddr(0x1401) == -1);
        CHECK(table.indexOfAddr(0x0064) == -1);
    }

    SECTION("count one holds one group address")
    {
        table.bytes[0] = 0;
        table.bytes[1] = 1;
        putAddress(table.bytes + 2, 0, 0x0064);
        putAddress(table.bytes + 2, 1, 0x1401);
        CHECK(table.indexOfAddr(0x0064) == 1);
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    // The user EEPROM ends at 0x3eff (userEepromSYSTEMB.h): behind the 2 octets count at 0x3e00 there is room for
    // 127 group addresses
    constexpr uint16_t NearEnd = 0x3e00;
    constexpr int MaxCount = 127;

    SECTION("the largest table in the user memory finds its last entry")
    {
        table.place(NearEnd);
        table.bytes[0] = MaxCount >> 8;
        table.bytes[1] = MaxCount & 255;
        for (int i = 0; i < MaxCount; ++i)
        {
            putAddress(table.bytes + 2, i, 0x2000 + i);
        }
        CHECK(table.indexOfAddr(0x2000) == 1);
        CHECK(table.indexOfAddr(0x2000 + MaxCount - 1) == MaxCount);
    }

    SECTION("a table over the end of the user memory finds nothing, also in the first chunk")
    {
        table.place(NearEnd);
        table.bytes[0] = (MaxCount + 1) >> 8;
        table.bytes[1] = (MaxCount + 1) & 255;
        for (int i = 0; i < MaxCount; ++i)
        {
            putAddress(table.bytes + 2, i, 0x2000 + i);
        }
        CHECK(table.indexOfAddr(0x2000) == -1);
        CHECK(table.indexOfAddr(0x2000 + MaxCount - 1) == -1);
    }

    SECTION("address count is the big endian 16 bit value")
    {
        table.bytes[0] = 0x00;
        table.bytes[1] = 0x03;
        CHECK(table.tableLength() == 3);
        table.bytes[0] = 0x01;
        table.bytes[1] = 0x02;
        CHECK(table.tableLength() == 0x0102);
    }
}
