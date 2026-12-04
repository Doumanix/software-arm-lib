/*
 * Tests for the SYSTEMB address table (addr_tablesSYSTEMB.h)
 */

#include "addr_table_entries.h"

#include <protocol.h>

#include <cstdint>
#include <sblib/eib/addr_tablesSYSTEMB.h>

using addrTableEntries::putAddress;

namespace
{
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
} // namespace

TEST_CASE("SYSTEMB address table count excludes the individual address", "[addr_tables_systemb]")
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
