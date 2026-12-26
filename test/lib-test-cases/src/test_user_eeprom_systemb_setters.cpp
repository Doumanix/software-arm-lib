/*
 * Tests for the table address and MCB setters of the SYSTEM B user EEPROM.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include <sblib/eib/userEepromBCU2.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <iap_emu.h>
#include <cstdint>
#include <catch.hpp>

namespace
{
    // Layout of the user EEPROM of SYSTEM B the library chose (userEepromSYSTEMB.h), the spec leaves it to the device:
    // the address of the address table at 3321h..3322h and of the association table at 3323h..3324h, low octet first
    // (addrTabAddrOffset, assocTabAddrOffset), and the range of the data relative allocation (KNX 03_05_03 3.5.1.2)
    // from 3700h up to ALLOCATION_END (ALLOCATION_START, ALLOCATION_END)
    constexpr uint32_t ADDR_TAB_ADDR_LOW = 0x3321;
    constexpr uint32_t ADDR_TAB_ADDR_HIGH = 0x3322;
    constexpr uint32_t ASSOC_TAB_ADDR_LOW = 0x3323;
    constexpr uint32_t ASSOC_TAB_ADDR_HIGH = 0x3324;
    constexpr uint32_t ALLOCATION_RANGE_START = 0x3700;
    constexpr uint32_t ALLOCATION_RANGE_END = UserEepromSYSTEMB::ALLOCATION_END; //!< behind the last octet

    constexpr uint32_t FIRST_ELEMENT = 1; //!< element 1 of an MCB, like the start index of PID_MCB_TABLE
    constexpr uint32_t NO_TABLE = 5;      //!< a table index >= 5 makes the store ignore no table
} // namespace

TEST_CASE("SYSTEM B writes the table addresses at its own offsets", "[systemb][eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    UserEeprom& base = eeprom;

    REQUIRE(static_cast<UserEepromBCU2&>(eeprom).setAddrTabAddr(0x3A00));
    REQUIRE(static_cast<UserEepromBCU2&>(eeprom).setAssocTabAddr(0x3B12));

    CHECK(base[ADDR_TAB_ADDR_LOW] == 0x00);
    CHECK(base[ADDR_TAB_ADDR_HIGH] == 0x3A);
    CHECK(base[ASSOC_TAB_ADDR_LOW] == 0x12);
    CHECK(base[ASSOC_TAB_ADDR_HIGH] == 0x3B);
    CHECK(eeprom.addrTabAddr() == 0x3A00);
    CHECK(eeprom.assocTabAddr() == 0x3B12);
    CHECK(eeprom.isModified());
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B writes size and CRC of the five MCBs", "[systemb][eeprom-setters]")
{
    // element 1 of the MCBs in the MCB field (KNX 03_05_01 Table 12): size in the octets 0..3, CRC in 6..7
    const uint32_t mcbStart[] = {0x3390, 0x3398, 0x33A0, 0x33A8, 0x33C0};

    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        REQUIRE(eeprom.store().setMcbSize(idx, 0x01020304 + idx, FIRST_ELEMENT));
        REQUIRE(eeprom.store().setMcbCrc(idx, 0xA500 + idx, FIRST_ELEMENT));

        CHECK(eeprom[mcbStart[idx] + 0] == 0x01);
        CHECK(eeprom[mcbStart[idx] + 1] == 0x02);
        CHECK(eeprom[mcbStart[idx] + 2] == 0x03);
        CHECK(eeprom[mcbStart[idx] + 3] == 0x04 + idx);
        CHECK(eeprom[mcbStart[idx] + 4] == 0x00); // untouched
        CHECK(eeprom[mcbStart[idx] + 5] == 0x00);
        CHECK(eeprom[mcbStart[idx] + 6] == 0xA5);
        CHECK(eeprom[mcbStart[idx] + 7] == idx);
        CHECK(eeprom.store().mcbSize(idx, FIRST_ELEMENT) == 0x01020304 + idx);
        CHECK(eeprom.store().mcbCrc(idx, FIRST_ELEMENT) == 0xA500 + idx);
    }

    CHECK_FALSE(eeprom.store().setMcbSize(5, 1, FIRST_ELEMENT));
    CHECK_FALSE(eeprom.store().setMcbCrc(5, 1, FIRST_ELEMENT));
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B allocation area lies behind the reserved heads", "[systemb][eeprom-setters]")
{
    // own head 0x3300-0x337F and inherited BCU2 head 0x3670-0x36D5 are not part of the area
    static_assert(UserEepromSYSTEMB::ALLOCATION_START > 0x36D5, "the area starts behind the BCU2 head");

    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    CHECK(eeprom.startAddr() == UserEepromSYSTEMB::USER_EEPROM_START);
    CHECK(eeprom.size() == UserEepromSYSTEMB::USER_EEPROM_SIZE);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B reads back the MCB size and the table address by index", "[systemb][eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        CHECK(eeprom.store().mcbSize(idx, FIRST_ELEMENT) == 0);
        CHECK(eeprom.store().tableAddr(idx) == 0);
        REQUIRE(eeprom.store().setMcbSize(idx, 0x01020304 + idx, FIRST_ELEMENT));
        REQUIRE(eeprom.store().setTableAddr(idx, 0x3700 + 0x10 * idx));
        CHECK(eeprom.store().mcbSize(idx, FIRST_ELEMENT) == 0x01020304 + idx);
        CHECK(eeprom.store().tableAddr(idx) == 0x3700 + 0x10 * idx);
    }

    CHECK(eeprom.addrTabAddr() == 0x3700);
    CHECK(eeprom.commsSeg0Addr() == 0x3740);
    CHECK(eeprom.store().mcbSize(5, FIRST_ELEMENT) == 0);
    CHECK(eeprom.store().tableAddr(5) == 0);
    CHECK_FALSE(eeprom.store().setTableAddr(5, 1));
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B determines the end of the allocated segments", "[systemb][eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    // nothing allocated: the area starts at its beginning
    CHECK(eeprom.store().allocatedEnd(NO_TABLE) == ALLOCATION_RANGE_START);
    CHECK(eeprom.store().nextSegmentStart(ALLOCATION_RANGE_START, NO_TABLE) == ALLOCATION_RANGE_END);

    // table 3 at 0x3700+0x40, table 2 at 0x3740+0x20, a table with size 0 does not occupy anything
    REQUIRE(eeprom.store().setTableAddr(3, 0x3700));
    REQUIRE(eeprom.store().setAllocationSize(3, 0x40));
    REQUIRE(eeprom.store().setTableAddr(2, 0x3740));
    REQUIRE(eeprom.store().setAllocationSize(2, 0x20));
    REQUIRE(eeprom.store().setTableAddr(0, 0x3780));
    CHECK(eeprom.store().allocatedEnd(NO_TABLE) == 0x3760);
    CHECK(eeprom.store().allocatedEnd(2) == 0x3740);
    CHECK(eeprom.store().allocatedEnd(3) == 0x3760);
    CHECK(eeprom.store().allocatedEnd(7) == 0x3760);

    CHECK(eeprom.store().nextSegmentStart(0x3700, NO_TABLE) == 0x3700);
    CHECK(eeprom.store().nextSegmentStart(0x3700, 3) == 0x3740);
    CHECK(eeprom.store().nextSegmentStart(0x3741, NO_TABLE) == ALLOCATION_RANGE_END);

    // a segment at the end of the 16 bit address space with a huge size does not wrap around
    REQUIRE(eeprom.store().setTableAddr(1, 0xFFFF));
    REQUIRE(eeprom.store().setAllocationSize(1, 0xFFFFFFFF));
    CHECK(eeprom.store().allocatedEnd(NO_TABLE) == 0xFFFFFFFF);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B MCB field lies between the error codes and the BCU2 head", "[systemb][eeprom-setters][mcb]")
{
    // KNX 03_05_01 4.2.27 Table 12: 8 octets per element; elements 1, 1, 1, 3, 1 one behind the other
    static_assert(UserEepromSYSTEMB::MCB_ELEMENT_SIZE == 8, "an element of PID_MCB_TABLE has 8 octets");
    static_assert(UserEepromSYSTEMB::MCB_FIELD_START > 0x3384, "the field lies behind the error codes");
    static_assert(UserEepromSYSTEMB::MCB_FIELD_END < 0x3670, "the field ends in front of the BCU2 head at 0x3670");
    static_assert(UserEepromSYSTEMB::MCB_FIELD_END <= UserEepromSYSTEMB::ALLOCATION_START,
                  "the field ends in front of the allocation range");

    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    const uint32_t elements[] = {1, 1, 1, 3, 1};
    const uint32_t first[] = {0x3390, 0x3398, 0x33A0, 0x33A8, 0x33C0};
    uint32_t total = 0;
    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        CHECK(eeprom.store().mcbElements(idx) == elements[idx]);
        CHECK(eeprom.store().mcbElementAddress(idx, 1) == first[idx]);
        total += eeprom.store().mcbElements(idx);
    }
    CHECK(UserEepromSYSTEMB::MCB_FIELD_START + total * UserEepromSYSTEMB::MCB_ELEMENT_SIZE ==
          UserEepromSYSTEMB::MCB_FIELD_END);
    CHECK(eeprom.store().mcbElementAddress(3, 2) == 0x33B0);
    CHECK(eeprom.store().mcbElementAddress(3, 3) == 0x33B8);
    CHECK(eeprom.store().mcbElementAddress(4, 1) + UserEepromSYSTEMB::MCB_ELEMENT_SIZE ==
          UserEepromSYSTEMB::MCB_FIELD_END);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B MCB element keeps the byte order of Table 12", "[systemb][eeprom-setters][mcb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    // segment size 4 octets, CRC control byte, read access bit 7..4 and write access bit 3..0, CRC 2 octets
    const uint8_t element[8] = {0x12, 0x34, 0x56, 0x78, 0x01, 0x32, 0xAB, 0xCD};
    REQUIRE(eeprom.write(0x33B0, element, 8)); // element 2 of the application program 1
    CHECK(eeprom.store().mcbSize(3, 2) == 0x12345678);
    CHECK(eeprom.store().mcbCrcControl(3, 2) == 0x01);
    CHECK(eeprom.store().mcbAccess(3, 2) == 0x32);
    CHECK(eeprom.store().mcbCrc(3, 2) == 0xABCD);

    // the neighbours are not touched
    CHECK(eeprom.store().mcbSize(3, 1) == 0);
    CHECK(eeprom.store().mcbSize(3, 3) == 0);
    CHECK(eeprom.store().mcbCrc(3, 1) == 0);

    // the setters write big endian into the octets 0..3 and 6..7 of the element and keep the octets 4 and 5
    REQUIRE(eeprom.store().setMcbSize(3, 0x00000124, 2));
    REQUIRE(eeprom.store().setMcbCrc(3, 0x0102, 2));
    CHECK(eeprom[0x33B0] == 0x00);
    CHECK(eeprom[0x33B1] == 0x00);
    CHECK(eeprom[0x33B2] == 0x01);
    CHECK(eeprom[0x33B3] == 0x24);
    CHECK(eeprom[0x33B4] == 0x01);
    CHECK(eeprom[0x33B5] == 0x32);
    CHECK(eeprom[0x33B6] == 0x01);
    CHECK(eeprom[0x33B7] == 0x02);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B MCB elements are limited per table", "[systemb][eeprom-setters][mcb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        const uint32_t last = eeprom.store().mcbElements(idx);
        REQUIRE(eeprom.store().setMcbSize(idx, 0x100 + idx, last));
        CHECK(eeprom.store().mcbSize(idx, last) == 0x100 + idx);

        // element 0 and the element behind the last one do not exist
        CHECK(eeprom.store().mcbElementAddress(idx, 0) == 0);
        CHECK(eeprom.store().mcbElementAddress(idx, last + 1) == 0);
        CHECK_FALSE(eeprom.store().setMcbSize(idx, 1, 0));
        CHECK_FALSE(eeprom.store().setMcbSize(idx, 1, last + 1));
        CHECK_FALSE(eeprom.store().setMcbCrc(idx, 1, last + 1));
        CHECK(eeprom.store().mcbSize(idx, last + 1) == 0);
        CHECK(eeprom.store().mcbCrc(idx, 0) == 0);
    }

    // the last element of a table is followed by the first one of the next table
    CHECK(eeprom.store().mcbSize(3, 3) == 0x103);
    CHECK(eeprom.store().mcbSize(4, 1) == 0x104);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B MCB rejects an invalid table index", "[systemb][eeprom-setters][mcb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    const uint8_t before = eeprom[0x33C8];

    CHECK(eeprom.store().mcbElements(5) == 0);
    CHECK(eeprom.store().mcbElementAddress(5, 1) == 0);
    CHECK_FALSE(eeprom.store().setMcbSize(5, 1, FIRST_ELEMENT));
    CHECK_FALSE(eeprom.store().setMcbCrc(5, 1, FIRST_ELEMENT));
    CHECK(eeprom.store().mcbSize(5, FIRST_ELEMENT) == 0);
    CHECK(eeprom.store().mcbCrcControl(5, FIRST_ELEMENT) == 0);
    CHECK(eeprom.store().mcbAccess(5, FIRST_ELEMENT) == 0);
    CHECK(eeprom.store().mcbCrc(5, FIRST_ELEMENT) == 0);
    CHECK(eeprom.store().errorCode(5) == 0);
    CHECK(eeprom[0x33C8] == before); // nothing written behind the field
    CHECK_FALSE(eeprom.isModified());
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B allocation sizes lie behind the MCB field", "[systemb][eeprom-setters][mcb]")
{
    // one size of 4 octets per table from 0x33C8 (checked below at the addresses), the range up to 0x366F stays free
    // in front of the BCU2 head
    static_assert(UserEepromSYSTEMB::ALLOCATION_SIZE_FIELD_START >= UserEepromSYSTEMB::MCB_FIELD_END,
                  "the sizes do not overlap the MCB field");
    static_assert(UserEepromSYSTEMB::ALLOCATION_SIZE_FIELD_END < 0x3670, "the sizes end in front of the BCU2 head");

    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        CHECK(eeprom.allocationSize(idx) == 0);
        REQUIRE(eeprom.store().setAllocationSize(idx, 0x01020300 + idx));
        CHECK(eeprom.allocationSize(idx) == 0x01020300 + idx);

        // big endian, the MCB is not touched
        const uint32_t address = 0x33C8 + 4 * idx;
        CHECK(eeprom.getUInt8(address) == 0x01);
        CHECK(eeprom.getUInt8(address + 3) == idx);
        CHECK(eeprom.store().mcbSize(idx, FIRST_ELEMENT) == 0);
    }

    const uint8_t behind = eeprom.getUInt8(0x33DC);
    CHECK(eeprom.allocationSize(5) == 0);
    CHECK_FALSE(eeprom.store().setAllocationSize(5, 1));
    CHECK(eeprom.getUInt8(0x33DC) == behind);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B allocation ignores the size in the MCB element 1", "[systemb][eeprom-setters][mcb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    // the application program 1 at 0x3700 with a segment of 0x20 octets, the ETS wrote the subsegment size 0x0A
    REQUIRE(eeprom.store().setTableAddr(3, 0x3700));
    REQUIRE(eeprom.store().setAllocationSize(3, 0x20));
    REQUIRE(eeprom.store().setMcbSize(3, 0x0A, FIRST_ELEMENT));
    CHECK(eeprom.store().allocatedEnd(NO_TABLE) == 0x3720);
    CHECK(eeprom.store().nextSegmentStart(0x3701, NO_TABLE) == ALLOCATION_RANGE_END);
    CHECK(eeprom.store().lowestFreeAddress(2, 0x10) == 0x3720);

    // an MCB size without an allocation size does not occupy anything
    REQUIRE(eeprom.store().setTableAddr(2, 0x3780));
    REQUIRE(eeprom.store().setMcbSize(2, 0x40, FIRST_ELEMENT));
    CHECK(eeprom.store().allocatedEnd(NO_TABLE) == 0x3720);
    CHECK(eeprom.store().lowestFreeAddress(4, 0x08) == 0x3720);
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B clearMcb clears all elements of a table", "[systemb][eeprom-setters][mcb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    uint8_t pattern[UserEepromSYSTEMB::MCB_FIELD_END - UserEepromSYSTEMB::MCB_FIELD_START];
    for (uint32_t i = 0; i < sizeof(pattern); i++)
    {
        pattern[i] = static_cast<uint8_t>(0x80 + i);
    }
    REQUIRE(eeprom.write(UserEepromSYSTEMB::MCB_FIELD_START, pattern, sizeof(pattern)));
    REQUIRE(eeprom.store().setAllocationSize(3, 0x20));

    // the three elements of the application program 1, its neighbours and the allocation size stay
    REQUIRE(eeprom.store().clearMcb(3));
    uint8_t field[sizeof(pattern)] = {};
    REQUIRE(eeprom.read(UserEepromSYSTEMB::MCB_FIELD_START, field, sizeof(field)));
    const uint32_t first = eeprom.store().mcbElementAddress(3, 1) - UserEepromSYSTEMB::MCB_FIELD_START;
    for (uint32_t i = 0; i < sizeof(field); i++)
    {
        INFO("octet " << i);
        if ((i >= first) && (i < first + 3 * UserEepromSYSTEMB::MCB_ELEMENT_SIZE))
        {
            CHECK(field[i] == 0);
        }
        else
        {
            CHECK(field[i] == pattern[i]);
        }
    }
    CHECK(eeprom.allocationSize(3) == 0x20);

    REQUIRE(eeprom.store().clearMcb(4));
    CHECK(eeprom.store().mcbSize(4, FIRST_ELEMENT) == 0);
    CHECK(eeprom.store().mcbCrc(4, FIRST_ELEMENT) == 0);
    CHECK_FALSE(eeprom.store().clearMcb(5));
    delete[] eeprom.mirror();
}

TEST_CASE("SYSTEM B MCB of the tables 0 to 2 gets the lowest access level", "[systemb][eeprom-setters][mcb]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    // read level 3 in bit 7..4, write level 3 in bit 3..0 (KNX 03_05_01 4.16.8.2.6, 4.17.5.2.6, 4.18.6.2.5)
    static_assert(UserEepromSYSTEMB::MCB_ACCESS_LOWEST_LEVEL == 0x33, "read level 3 and write level 3");
    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        REQUIRE(eeprom.store().setMcbSize(idx, 0x10, FIRST_ELEMENT));
        REQUIRE(eeprom.store().setMcbCrc(idx, 0xABCD, FIRST_ELEMENT));
        REQUIRE(eeprom.store().setMcbAccess(idx, 0x21, FIRST_ELEMENT));
        REQUIRE(eeprom.store().setDefaultMcbAccess(idx));
        if (idx < 3)
        {
            CHECK(eeprom.store().mcbAccess(idx, FIRST_ELEMENT) == 0x33);
        }
        else
        {
            CHECK(eeprom.store().mcbAccess(idx, FIRST_ELEMENT) == 0x21); // the application programs keep the access
        }
        CHECK(eeprom.store().mcbSize(idx, FIRST_ELEMENT) == 0x10);
        CHECK(eeprom.store().mcbCrc(idx, FIRST_ELEMENT) == 0xABCD);
    }

    CHECK_FALSE(eeprom.store().setDefaultMcbAccess(5));
    CHECK_FALSE(eeprom.store().setMcbAccess(5, 0x33, FIRST_ELEMENT));
    CHECK_FALSE(eeprom.store().setMcbAccess(3, 0x33, 4));
    delete[] eeprom.mirror();
}
