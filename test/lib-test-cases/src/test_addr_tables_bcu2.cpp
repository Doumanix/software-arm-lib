/*
 * Tests for the BCU2 address table (addr_tablesBCU2.h)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "addr_table_entries.h"

#include <protocol.h>

#include <cstdint>
#include <sblib/eib/addr_tablesBCU2.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using addrTableEntries::putAddress;

namespace
{
    /// Largest value of the 1 octet count of the address table
    constexpr int LargestCount = 255;

    /// End of the user EEPROM of a MASK0701, which starts at 0x3f00 (userEepromMASK0701.h)
    constexpr uint32_t UserEepromEnd = 0x3f00 + UserEepromMASK0701::SIZE;

    /// 40 bytes before the end of the user EEPROM
    constexpr uint16_t NearEnd = UserEepromEnd - 40;

    /// Neither in the user EEPROM nor in the user RAM
    constexpr uint16_t OutsideUserMemory = 0xF000;

    /**
     * BCU2 table format in the user EEPROM of a MASK0701, AddrTablesBCU2 reads it through the Memory API.
     * The EEPROM behind the counted table makes a read past it observable.
     */
    struct TestAddrTablesBCU2
    {
        static constexpr uint16_t TableAddress = 0x4000; // start of the application area (userEepromMASK0701.h)

        MASK0701 bcu;
        uint8_t* rawAddressTableData;

        TestAddrTablesBCU2()
        {
            IAP_Init_Flash(0xff);
            REQUIRE(bcu.userEeprom->setAddrTabAddr(TableAddress));
            rawAddressTableData = &bcu.userEeprom->userEepromData[TableAddress - bcu.userEeprom->startAddr()];
        }

        int indexOfAddr(const int addr) { return bcu.addrTables->indexOfAddr(addr); }

        uint16_t tableLength()
        {
            uint16_t length = 0;
            REQUIRE(bcu.addrTables->tableLength(length));
            return length;
        }
    };
}

TEST_CASE("BCU2 address table count includes the individual address", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    TestAddrTablesBCU2 table;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.3.3.1), none of them has an index. The bus accepts
    // them in Bus::handleTelegram()
    SECTION("count zero has no index")
    {
        table.rawAddressTableData[0] = 0;
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    SECTION("count one holds only the individual address")
    {
        table.rawAddressTableData[0] = 1;
        putAddress(table.rawAddressTableData + 1, 0, 0x1165);
        putAddress(table.rawAddressTableData + 3, 0, 0x1401);
        CHECK(table.indexOfAddr(0x1165) == -1);
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    SECTION("entry behind the counted table is not found")
    {
        table.rawAddressTableData[0] = 2;
        putAddress(table.rawAddressTableData + 1, 0, 0x1165);
        putAddress(table.rawAddressTableData + 3, 0, 0x0064);
        putAddress(table.rawAddressTableData + 5, 0, 0x1401);
        CHECK(table.indexOfAddr(0x0064) == 1);
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    SECTION("maximum count")
    {
        constexpr int entryCount = LargestCount;
        table.rawAddressTableData[0] = entryCount;
        putAddress(table.rawAddressTableData + 1, 0, 0x1165);
        for (int i = 1; i < entryCount; ++i)
        {
            putAddress(table.rawAddressTableData + 1, i, 0x2000 + i);
        }
        putAddress(table.rawAddressTableData + 1, entryCount, 0xa55a);
        CHECK(table.indexOfAddr(0x2000 + entryCount - 1) == entryCount - 1);
        CHECK(table.indexOfAddr(0xa55a) == -1);
    }

    SECTION("table over the end of the user memory finds nothing, also in the first chunk")
    {
        // The table at NearEnd: the first chunk of 16 entries fits into the user EEPROM
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NearEnd));
        uint8_t* nearEndTable = &table.bcu.userEeprom->userEepromData[NearEnd - table.bcu.userEeprom->startAddr()];
        putAddress(nearEndTable + 1, 0, 0x1165);
        putAddress(nearEndTable + 1, 1, 0x0064);
        nearEndTable[0] = 3;
        CHECK(table.indexOfAddr(0x0064) == 1);
        nearEndTable[0] = LargestCount;
        CHECK(table.indexOfAddr(0x0064) == -1);
    }

    SECTION("the RAM copy of the group addresses drops a table over the end of the user memory as a whole")
    {
        // Same table as above, through the copy of an SPI backend (enabled directly, the bcu keeps the mirror)
        auto* tables = static_cast<AddrTablesBCU2*>(table.bcu.addrTables);
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NearEnd));
        uint8_t* nearEndTable = &table.bcu.userEeprom->userEepromData[NearEnd - table.bcu.userEeprom->startAddr()];
        putAddress(nearEndTable + 1, 0, 0x1165);
        putAddress(nearEndTable + 1, 1, 0x0064);
        nearEndTable[0] = 3;
        tables->enableGroupAddressCache();
        CHECK(table.indexOfAddr(0x0064) == 1);
        nearEndTable[0] = LargestCount;
        CHECK(table.indexOfAddr(0x0064) == 1); // the copy changes only on a refresh
        tables->refreshGroupAddresses();
        CHECK(table.indexOfAddr(0x0064) == -1);
        nearEndTable[0] = 0;
        tables->refreshGroupAddresses();
        CHECK(table.indexOfAddr(0x0064) == -1);
        nearEndTable[0] = 3;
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
    constexpr int entryCount = LargestCount;
    table.rawAddressTableData[0] = entryCount;
    putAddress(table.rawAddressTableData + 1, 0, 0x1165);
    for (int i = 1; i < entryCount; ++i)
    {
        putAddress(table.rawAddressTableData + 1, i, 0x2000 + i);
    }

    SECTION("without the RAM copy")
    {
        for (int i = 1; i < entryCount; ++i)
        {
            CHECK(table.indexOfAddr(0x2000 + i) == i);
        }
    }

    SECTION("with the RAM copy")
    {
        tables->enableGroupAddressCache();
        for (int i = 1; i < entryCount; ++i)
        {
            CHECK(table.indexOfAddr(0x2000 + i) == i);
        }
    }
}

TEST_CASE("BCU2 RAM copy of the group addresses holds the length of the table", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    TestAddrTablesBCU2 table;
    auto* tables = static_cast<AddrTablesBCU2*>(table.bcu.addrTables);
    putAddress(table.rawAddressTableData + 1, 0, 0x1165);
    putAddress(table.rawAddressTableData + 1, 1, 0x0064);
    uint8_t length = 0xff;

    SECTION("tableLength() gives the length of the last refresh, readAddrTable() the user EEPROM")
    {
        table.rawAddressTableData[0] = 0;
        tables->enableGroupAddressCache();
        REQUIRE(tables->readAddrTable(0, &length, 1));
        CHECK(length == 0);
        CHECK(table.tableLength() == 0);
        CHECK(table.indexOfAddr(0x0064) == -1);

        table.rawAddressTableData[0] = 2;
        CHECK(table.tableLength() == 0); // the copy changes only on a refresh
        REQUIRE(tables->readAddrTable(0, &length, 1)); // the user EEPROM, also for the length alone
        CHECK(length == 2);
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 2);
        CHECK(table.indexOfAddr(0x0064) == 1);

        table.rawAddressTableData[0] = 1;
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == 1);
        CHECK(table.indexOfAddr(0x0064) == -1);

        table.rawAddressTableData[0] = LargestCount;
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == LargestCount);
    }

    SECTION("a table whose length can't be read has no length, also after a table of length 0")
    {
        table.rawAddressTableData[0] = 0;
        tables->enableGroupAddressCache();
        REQUIRE(table.tableLength() == 0);
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(OutsideUserMemory));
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
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NearEnd));
        uint8_t* nearEndTable = &table.bcu.userEeprom->userEepromData[NearEnd - table.bcu.userEeprom->startAddr()];
        putAddress(nearEndTable + 1, 0, 0x1165);
        putAddress(nearEndTable + 1, 1, 0x0064);
        nearEndTable[0] = 0;
        tables->enableGroupAddressCache();
        REQUIRE(table.tableLength() == 0);
        nearEndTable[0] = LargestCount;
        tables->refreshGroupAddresses();
        CHECK(table.tableLength() == LargestCount);
        CHECK(table.indexOfAddr(0x0064) == -1);
    }
}

TEST_CASE("BCU2 address count is the first byte of the table", "[addr_tables_bcu2][no_eeprom_pointer]")
{
    TestAddrTablesBCU2 table;

    SECTION("individual address with high byte zero")
    {
        table.rawAddressTableData[0] = 3;
        putAddress(table.rawAddressTableData + 1, 0, 0x0065);
        CHECK(table.tableLength() == 3);
    }

    SECTION("individual address with high byte not zero")
    {
        table.rawAddressTableData[0] = 3;
        putAddress(table.rawAddressTableData + 1, 0, 0x1165);
        CHECK(table.tableLength() == 3);
    }

    SECTION("maximum count")
    {
        table.rawAddressTableData[0] = LargestCount;
        putAddress(table.rawAddressTableData + 1, 0, 0xffff);
        CHECK(table.tableLength() == LargestCount);
    }
}

TEST_CASE("BCU2 address table count beyond the user memory finds nothing", "[addr_tables_bcu2]")
{
    IAP_Init_Flash(0xff);
    BCU2 bcu;
    constexpr uint16_t LastAddress = 0x04f0; // 16 bytes before the end of the UserEeprom 0x0100..0x04ff
    REQUIRE(bcu.userEeprom->setAddrTabAddr(LastAddress));
    uint8_t* table = &bcu.userEeprom->userEepromData[LastAddress - bcu.userEeprom->startAddr()];
    const uint8_t content[] = {0x03, 0x11, 0x65, 0x00, 0x64, 0x00, 0x65};
    for (unsigned int i = 0; i < sizeof(content); ++i)
    {
        table[i] = content[i];
    }

    SECTION("count inside the memory")
    {
        CHECK(bcu.addrTables->indexOfAddr(0x0064) == 1);
        CHECK(bcu.addrTables->indexOfAddr(0x0065) == 2);
    }

    SECTION("count whose entries end behind the memory")
    {
        table[0] = 0xff;
        CHECK(bcu.addrTables->indexOfAddr(0x0064) == -1);
        CHECK(bcu.addrTables->indexOfAddr(0x0065) == -1);
    }
}
