/*
 * Tests for the MASK0701 and MASK0705 address tables (addr_tablesMASK0701.h, addr_tablesMASK0705.h)
 *
 * Both are AddrTablesBCU2 without changes. test_addr_tables_bcu2.cpp tests the search on a MASK0701, here
 * only the instance of each mask and the place of its table in the user EEPROM.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <protocol.h>

namespace
{
    /// The user EEPROM of the applications starts at 0x4000, mostly with the address table (userEepromMASK0701.h)
    constexpr uint16_t TableAddress = 0x4000;

    template<typename Bcu>
    struct TableFixture
    {
        Bcu bcu;

        TableFixture() { REQUIRE(bcu.userEeprom->setAddrTabAddr(TableAddress)); }

        uint8_t* table() { return &bcu.userEeprom->userEepromData[TableAddress - bcu.userEeprom->startAddr()]; }

        void putAddress(const int index, const int value)
        {
            uint8_t* ptr = table() + 1 + index * 2;
            ptr[0] = value >> 8;
            ptr[1] = value & 255;
        }
    };
} // namespace

TEMPLATE_TEST_CASE("MASK07xx address table count includes the individual address", "[addr_tables_mask07xx]", MASK0701,
                   MASK0705)
{
    IAP_Init_Flash(0xff);
    TableFixture<TestType> f;

    SECTION("table is mapped into the UserEeprom")
    {
        f.table()[0] = 0x5A;
        uint8_t first = 0;
        REQUIRE(f.bcu.addrTables->readAddrTable(0, &first, 1));
        CHECK(first == 0x5A);
    }

    SECTION("address count is the first byte of the table")
    {
        f.table()[0] = 2;
        f.putAddress(0, 0x1165);
        f.putAddress(1, 0x0064);
        uint16_t length = 0;
        REQUIRE(f.bcu.addrTables->tableLength(length));
        CHECK(length == 2);
    }

    SECTION("table address outside of the user memory finds nothing")
    {
        REQUIRE(f.bcu.userEeprom->setAddrTabAddr(0x0100)); // BCU2 EEPROM, not mapped by the mask
        uint8_t length = 0;
        CHECK_FALSE(f.bcu.addrTables->readAddrTable(0, &length, 1));
        CHECK(f.bcu.addrTables->indexOfAddr(0x1401) == -1);
    }
}
