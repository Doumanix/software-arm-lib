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

#include <catch.hpp> // If possible, include catch.hpp as last header

namespace
{
    /// The user EEPROM of the applications starts at 0x4000, in most cases with the address table
    /// (userEepromMASK0701.h and userEepromMASK0705.h, "starts with the group address table")
    constexpr uint16_t TableAddress = 0x4000;

    /// Start of the user EEPROM of a BCU2 (userEepromBCU2.h), not mapped by the masks
    constexpr uint16_t Bcu2EepromStart = 0x0100;

    template<typename Bcu>
    struct TableFixture
    {
        Bcu bcu;

        TableFixture() { REQUIRE(bcu.userEeprom->setAddrTabAddr(TableAddress)); }

        /// The table in the data of the user EEPROM. Written through the data member, not through operator[] or
        /// userMemoryPtr(): x64_nomirror fails those two, so in that preset the case checks the table without them.
        uint8_t* table() { return &bcu.userEeprom->userEepromData[TableAddress - bcu.userEeprom->startAddr()]; }
    };
} // namespace

TEMPLATE_TEST_CASE("MASK07xx address table lies in the user EEPROM of the mask", "[addr_tables_mask07xx]", MASK0701,
                   MASK0705)
{
    IAP_Init_Flash(0xff);
    TableFixture<TestType> fixture;

    SECTION("table is mapped into the UserEeprom")
    {
        fixture.table()[0] = 0x5A;
        uint8_t first = 0;
        REQUIRE(fixture.bcu.addrTables->readAddrTable(0, &first, 1));
        CHECK(first == 0x5A);
    }

    SECTION("address count is the first byte of the table")
    {
        fixture.table()[0] = 2;
        uint16_t length = 0;
        REQUIRE(fixture.bcu.addrTables->tableLength(length));
        CHECK(length == 2);
    }

    SECTION("table address outside of the user memory finds nothing")
    {
        REQUIRE(fixture.bcu.userEeprom->setAddrTabAddr(Bcu2EepromStart));
        uint8_t length = 0;
        CHECK_FALSE(fixture.bcu.addrTables->readAddrTable(0, &length, 1));
        CHECK(fixture.bcu.addrTables->indexOfAddr(0x1401) == -1);
    }
}
