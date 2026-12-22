/*
 * Characterization tests of the address and association table of a MASK0705
 *
 * Holds the current behavior of the tables after a download with A_Memory_Write: table pointers (little endian in the
 * mirror), indexOfAddr(), tableLength(), firstObjectAddr(), the com object table, the table end and the area of the
 * tables behind the load states at 0x3F70-0x3FD5. The tests document the current behavior, even where it looks wrong.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <protocol.h> // grants access to private and protected members of the bcu classes
#include "mask0705_fixture.h"

#include <catch.hpp> // If possible, include catch.hpp as last header

using F = Mask0705Fixture;
using Data = std::vector<uint8_t>;

TEST_CASE("MASK0705 tables after a download", "[tables][mask0705]")
{
    F f;
    f.downloadTables();
    ComObjects* com = f.bcu->comObjects;
    AddrTables* tables = f.bcu->addrTables;

    SECTION("table pointers are stored little endian in the mirror")
    {
        REQUIRE(f.memoryRead(F::ADDR_TAB_ADDR, 2).data == Data {lowByte(F::ADDR_TABLE), HIGH_BYTE(F::ADDR_TABLE)});
        REQUIRE(f.memoryRead(F::ASSOC_TAB_ADDR, 2).data == Data {lowByte(F::ASSOC_TABLE), HIGH_BYTE(F::ASSOC_TABLE)});
        REQUIRE(f.memoryRead(F::COMMS_TAB_ADDR, 2).data == Data {lowByte(F::COM_TABLE), HIGH_BYTE(F::COM_TABLE)});
        REQUIRE(f.bcu->userEeprom->addrTabAddr() == F::ADDR_TABLE);
    }

    SECTION("tables are read at their addresses")
    {
        uint8_t first = 0;
        REQUIRE(tables->readAddrTable(0, &first, 1));
        REQUIRE(first == f.mirrorByte(F::ADDR_TABLE));
        REQUIRE(tables->readAssocTable(0, &first, 1));
        REQUIRE(first == f.mirrorByte(F::ASSOC_TABLE));
        REQUIRE(com->objectConfigTable() == &f.bcu->userEeprom->userEepromData[F::COM_TABLE - F::USER_EEPROM_FIRST]);
    }

    SECTION("group addresses are big endian, position 1 is the first group address")
    {
        REQUIRE(tables->indexOfAddr(F::GROUP_ADDRESS_1) == 1);
        REQUIRE(tables->indexOfAddr(F::GROUP_ADDRESS_2) == 2);
        REQUIRE(tables->indexOfAddr(0x1234) == -1);
        REQUIRE(tables->indexOfAddr(0x0108) == -1); // GROUP_ADDRESS_1 in little endian
    }

    SECTION("indexOfAddr() stops at the last group address, the count includes the physical address")
    {
        REQUIRE(tables->indexOfAddr(F::PHANTOM_GROUP_ADDRESS) == -1);
    }

    SECTION("tableLength() reads the count byte only")
    {
        uint16_t length = 0;
        REQUIRE(tables->tableLength(length));
        REQUIRE(length == 3);
    }

    SECTION("the table end is the count byte: a table with the count 1 has no group address")
    {
        f.memoryWrite(F::ADDR_TABLE, {1});
        uint16_t length = 0;
        REQUIRE(tables->tableLength(length));
        REQUIRE(length == 1);
        REQUIRE(tables->indexOfAddr(F::GROUP_ADDRESS_1) == -1);
        REQUIRE(tables->indexOfAddr(F::OWN_ADDRESS) == -1);
    }

    SECTION("firstObjectAddr() uses the association table")
    {
        REQUIRE(com->firstObjectAddr(1) == F::GROUP_ADDRESS_1);
        REQUIRE(com->firstObjectAddr(2) == F::GROUP_ADDRESS_2);
        REQUIRE(com->firstObjectAddr(3) == F::GROUP_ADDRESS_1);
        REQUIRE(com->firstObjectAddr(0) == 0); // no association
    }

    SECTION("firstObjectAddr() skips associations behind the address table and scans on")
    {
        f.memoryWrite(F::ASSOC_TABLE + 1, {3, 1, 2, 2, 2, 1});
        REQUIRE(com->firstObjectAddr(1) == F::GROUP_ADDRESS_2);
        f.memoryWrite(F::ASSOC_TABLE + 5, {1, 3});
        REQUIRE(com->firstObjectAddr(1) == 0); // the phantom address behind the table is not returned
    }

    SECTION("com object configuration")
    {
        REQUIRE(com->objectCount() == 4);
        REQUIRE(com->objectConfig(2).type == BYTE_2);
        REQUIRE((com->objectConfig(2).config & COMCONF_COMM) == COMCONF_COMM);
        REQUIRE(com->objectType(0) == BIT_1);
        REQUIRE(com->objectSize(0) == 1);
        REQUIRE(com->objectSize(2) == 2);
    }

    SECTION("le_ptr is fixed to big endian, flags and value pointers are read high byte first")
    {
        REQUIRE(com->le_ptr == BIG_ENDIAN);
        REQUIRE(com->objectFlagsTable() == &f.bcu->userRam->userRamData[F::FLAGS_TABLE - F::RAM_START]);
        REQUIRE(com->objectValuePtr(1) == &f.bcu->userRam->userRamData[F::OBJECT_RAM + 1 - F::RAM_START]);
    }

    SECTION("a group write ends in the RAM value, the configuration is read from the mirror")
    {
        uint8_t telegram[] = {0xBC, 0x11, 0x01, 0x08, 0x02, 0xE3, 0x00, 0x80, 0x12, 0x34};
        com->processGroupTelegram(F::GROUP_ADDRESS_2, APCI_GROUP_VALUE_WRITE_PDU, telegram);
        REQUIRE(com->objectRead(2) == 0x1234);
        REQUIRE(com->nextUpdatedObject() == 2);
        REQUIRE(com->nextUpdatedObject() == INVALID_OBJECT_NUMBER);
    }
}

TEST_CASE("MASK0705 tables are written to the user EEPROM only", "[tables][mask0705]")
{
    F f;
    f.downloadTables();
    f.bcu->userEeprom->modified(false);

    SECTION("a table byte is written to the mirror and marks it as modified")
    {
        f.memoryWrite(F::ADDR_TABLE + 3, {0x08, 0x05});
        REQUIRE(f.bcu->userEeprom->isModified());
        REQUIRE(f.mirrorByte(F::ADDR_TABLE + 3) == 0x08);
        REQUIRE(f.bcu->addrTables->indexOfAddr(0x0805) == 1);
    }

    SECTION("a table pointer changed with A_Memory_Write is used at once")
    {
        f.memoryWrite(F::ADDR_TAB_ADDR, {0x30, 0x40});
        REQUIRE(f.bcu->userEeprom->addrTabAddr() == 0x4030);
        f.memoryWrite(0x4030, {0x5A});
        uint8_t first = 0;
        REQUIRE(f.bcu->addrTables->readAddrTable(0, &first, 1));
        REQUIRE(first == 0x5A);
    }
}

TEST_CASE("MASK0705 load states below the table area (issue #112)", "[tables][mask0705]")
{
    F f;

    SECTION("system bytes are at 0x3f70-0x3fd5, below the area ETS uses for tables")
    {
        REQUIRE(F::LOAD_STATE == 0x3F70);
        REQUIRE(F::COMMS_TAB_ADDR == 0x3F7C);
        REQUIRE(f.bcu->userEeprom->setLoadState(OT_ADDR_TABLE, 0x5A));
        REQUIRE(f.mirrorByte(F::LOAD_STATE + OT_ADDR_TABLE) == 0x5A);
    }

    SECTION("a table with 240 group addresses and its association table keep load states and pointers")
    {
        f.downloadTables();

        const Data table(1 + 2 * 240, 0xA5);
        f.memoryWriteChunked(0x41E3, table);

        REQUIRE(f.bcu->userEeprom->loadState(OT_ADDR_TABLE) == LS_LOADED);
        REQUIRE(f.bcu->userEeprom->addrTabAddr() == F::ADDR_TABLE);
        uint8_t length = 0;
        REQUIRE(f.bcu->addrTables->readAddrTable(0, &length, 1));
        REQUIRE(f.bcu->applicationRunning());
    }
}
