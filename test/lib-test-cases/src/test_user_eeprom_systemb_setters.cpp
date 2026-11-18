/*
 * Tests for the table address and MCB setters of the SYSTEM B user EEPROM.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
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

TEST_CASE("SYSTEM B writes the table addresses at its own offsets", "[eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    UserEeprom& base = eeprom;

    REQUIRE(static_cast<UserEepromBCU2&>(eeprom).setAddrTabAddr(0x3A00));
    REQUIRE(static_cast<UserEepromBCU2&>(eeprom).setAssocTabAddr(0x3B12));

    CHECK(base[0x3321] == 0x00);
    CHECK(base[0x3322] == 0x3A);
    CHECK(base[0x3323] == 0x12);
    CHECK(base[0x3324] == 0x3B);
    CHECK(eeprom.addrTabAddr() == 0x3A00);
    CHECK(eeprom.assocTabAddr() == 0x3B12);
    CHECK(eeprom.isModified());
    delete[] eeprom.userEepromData;
}

TEST_CASE("BCU2 writes the table addresses at the BCU2 offsets", "[eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromBCU2 eeprom;

    REQUIRE(eeprom.setAddrTabAddr(0x1234));
    REQUIRE(eeprom.setAssocTabAddr(0x5678));

    CHECK(eeprom[0x478] == 0x34);
    CHECK(eeprom[0x479] == 0x12);
    CHECK(eeprom[0x47A] == 0x78);
    CHECK(eeprom[0x47B] == 0x56);
    CHECK(eeprom.addrTabAddr() == 0x1234);
    CHECK(eeprom.assocTabAddr() == 0x5678);
    delete[] eeprom.userEepromData;
}

TEST_CASE("SYSTEM B writes size and CRC of the five MCBs", "[eeprom-setters]")
{
    // element 1 of the MCBs in the MCB field (KNX 03_05_01 Table 12): size in the octets 0..3, CRC in 6..7
    const uint32_t mcbStart[] = {0x3390, 0x3398, 0x33A0, 0x33A8, 0x33C0};

    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        REQUIRE(eeprom.setMcbSize(idx, 0x01020304 + idx));
        REQUIRE(eeprom.setMcbCrc(idx, 0xA500 + idx));

        CHECK(eeprom[mcbStart[idx] + 0] == 0x01);
        CHECK(eeprom[mcbStart[idx] + 1] == 0x02);
        CHECK(eeprom[mcbStart[idx] + 2] == 0x03);
        CHECK(eeprom[mcbStart[idx] + 3] == 0x04 + idx);
        CHECK(eeprom[mcbStart[idx] + 4] == 0x00); // untouched
        CHECK(eeprom[mcbStart[idx] + 5] == 0x00);
        CHECK(eeprom[mcbStart[idx] + 6] == 0xA5);
        CHECK(eeprom[mcbStart[idx] + 7] == idx);
        CHECK(eeprom.mcbSize(idx) == 0x01020304 + idx);
        CHECK(eeprom.mcbCrc(idx) == 0xA500 + idx);
    }

    CHECK_FALSE(eeprom.setMcbSize(5, 1));
    CHECK_FALSE(eeprom.setMcbCrc(5, 1));
    delete[] eeprom.userEepromData;
}

TEST_CASE("SYSTEM B allocation area lies behind the reserved heads", "[eeprom-setters]")
{
    // own head 0x3300-0x337F and inherited BCU2 head 0x3670-0x36D5 are not part of the area
    CHECK(UserEepromSYSTEMB::allocationStart == 0x3700);
    CHECK(UserEepromSYSTEMB::allocationEnd == 0x3F00);
    CHECK(UserEepromSYSTEMB::allocationStart > 0x36D5);
    CHECK(UserEepromSYSTEMB::allocationEnd == UserEepromSYSTEMB::eepromStart + UserEepromSYSTEMB::eepromSize);

    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;
    CHECK(eeprom.startAddr() == UserEepromSYSTEMB::eepromStart);
    CHECK(eeprom.size() == UserEepromSYSTEMB::eepromSize);
    delete[] eeprom.userEepromData;
}

TEST_CASE("SYSTEM B reads back the MCB size and the table address by index", "[eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    for (uint32_t idx = 0; idx < 5; idx++)
    {
        INFO("table " << idx);
        CHECK(eeprom.mcbSize(idx) == 0);
        CHECK(eeprom.tableAddr(idx) == 0);
        REQUIRE(eeprom.setMcbSize(idx, 0x01020304 + idx));
        REQUIRE(eeprom.setTableAddr(idx, 0x3700 + 0x10 * idx));
        CHECK(eeprom.mcbSize(idx) == 0x01020304 + idx);
        CHECK(eeprom.tableAddr(idx) == 0x3700 + 0x10 * idx);
    }

    CHECK(eeprom.addrTabAddr() == 0x3700);
    CHECK(eeprom.commsSeg0Addr() == 0x3740);
    CHECK(eeprom.mcbSize(5) == 0);
    CHECK(eeprom.tableAddr(5) == 0);
    CHECK_FALSE(eeprom.setTableAddr(5, 1));
    delete[] eeprom.userEepromData;
}

TEST_CASE("SYSTEM B determines the end of the allocated segments", "[eeprom-setters]")
{
    IAP_Init_Flash(0xff);
    UserEepromSYSTEMB eeprom;

    // nothing allocated: the area starts at its beginning
    CHECK(eeprom.allocatedEnd() == 0x3700);
    CHECK(eeprom.nextSegmentStart(0x3700) == 0x3F00);

    // table 3 at 0x3700+0x40, table 2 at 0x3740+0x20, a table with size 0 does not occupy anything
    REQUIRE(eeprom.setTableAddr(3, 0x3700));
    REQUIRE(eeprom.setMcbSize(3, 0x40));
    REQUIRE(eeprom.setTableAddr(2, 0x3740));
    REQUIRE(eeprom.setMcbSize(2, 0x20));
    REQUIRE(eeprom.setTableAddr(0, 0x3780));
    CHECK(eeprom.allocatedEnd() == 0x3760);
    CHECK(eeprom.allocatedEnd(2) == 0x3740);
    CHECK(eeprom.allocatedEnd(3) == 0x3760);
    CHECK(eeprom.allocatedEnd(7) == 0x3760);

    CHECK(eeprom.nextSegmentStart(0x3700) == 0x3700);
    CHECK(eeprom.nextSegmentStart(0x3700, 3) == 0x3740);
    CHECK(eeprom.nextSegmentStart(0x3741) == 0x3F00);

    // a segment at the end of the 16 bit address space with a huge size does not wrap around
    REQUIRE(eeprom.setTableAddr(1, 0xFFFF));
    REQUIRE(eeprom.setMcbSize(1, 0xFFFFFFFF));
    CHECK(eeprom.allocatedEnd() == 0xFFFFFFFF);
    delete[] eeprom.userEepromData;
}
