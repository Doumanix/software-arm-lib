/*
 * Tests for the SYSTEMB address table (addr_tablesSYSTEMB.h)
 */

#include "addr_table_entries.h"

#include <iap_emu.h>
#include <sblib/eib/systemb.h>

#include <cstdint>
#include <sblib/eib/addr_tablesSYSTEMB.h>
#include <sblib/bits.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <sblib/eib/userEepromSpi.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/mem_mapper.h>
#include <spi_eeprom_emulator.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

using addrTableEntries::putAddress;
using addrTableEntries::putTableCount;

namespace
{
    /**
     * SYSTEMB table format in the user EEPROM of a SYSTEMB (userEepromSYSTEMB.h), AddrTablesSYSTEMB
     * reads it through the Memory API.
     */
    struct TestAddrTablesSYSTEMB
    {
        static constexpr uint16_t TABLE_ADDRESS = 0x3400;

        SYSTEMB bcu;
        uint8_t* rawAddressTableData = nullptr;

        TestAddrTablesSYSTEMB()
        {
            IAP_Init_Flash(0xff);
            place(TABLE_ADDRESS);
        }

        void place(const uint16_t address)
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(address));
            rawAddressTableData = &bcu.userEeprom->mirror()[address - bcu.userEeprom->startAddr()];
        }

        /** Writes the number of group addresses into the head of the table */
        void setCount(const int count) { putTableCount(rawAddressTableData, count); }

        /** Writes @p address as the group address with the index @p index (from 0) behind the head */
        void setAddress(const int index, const int address)
        {
            putAddress(rawAddressTableData + TABLE_LENGTH_FIELD_SIZE, index, address);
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
     * A SYSTEMB with an extension of the user memory in an emulated SPI EEPROM, right behind the end of the user
     * EEPROM (userEepromSYSTEMB.h). The bus interrupt can't read the extension.
     */
    struct SystemBWithSpiExtension
    {
        static constexpr uint32_t EXTENSION_START =
                UserEepromSYSTEMB::USER_EEPROM_START + UserEepromSYSTEMB::USER_EEPROM_SIZE;
        static constexpr uint32_t EXTENSION_SIZE = 256;
        static constexpr uint32_t WRITE_TIME_US = 50; //!< short write cycles keep the tests fast

        SpiEepromEmulator chip{SPI_EEPROM_M95512R, WRITE_TIME_US};
        SpiEeprom eeprom{chip, SPI_EEPROM_M95512R};
        UserEepromSpi backend{eeprom, EXTENSION_SIZE};
        UserMemoryExtension extension{EXTENSION_START, EXTENSION_SIZE, &backend};
        TestAddrTablesSYSTEMB table; //!< destroyed first, the extension has to live as long as the bcu

        /** The extension counts from begin() of the bcu on, set before it if @p beforeBegin, else after it */
        explicit SystemBWithSpiExtension(const bool beforeBegin)
        {
            if (beforeBegin)
            {
                table.bcu.setUserMemoryExtension(&extension);
            }
            table.bcu.begin(0x004c, 0x03f2, 0x10);
            if (!beforeBegin)
            {
                table.bcu.setUserMemoryExtension(&extension);
            }
            table.place(TestAddrTablesSYSTEMB::TABLE_ADDRESS);
            REQUIRE_FALSE(backend.readableInInterrupt());
        }

        /** Writes the group address with index @p index (from 1) of a table at @p tableAddress into the extension */
        void putAddressInExtension(const uint16_t tableAddress, const int index, const uint16_t address)
        {
            const uint8_t entry[2] = {static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address)};
            REQUIRE(extension.write(tableAddress + 2 * index, entry, sizeof(entry)));
        }
    };
} // namespace

TEST_CASE("SYSTEMB address table count excludes the individual address", "[systemb][addr_tables_systemb]")
{
    TestAddrTablesSYSTEMB table;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.8.2.4), none of them has an index, as for BCU1 and BCU2.
    // The bus accepts them in Bus::handleTelegram()
    SECTION("count zero has no index")
    {
        table.setCount(0);
        table.setAddress(0, 0x1401);
        CHECK(table.indexOfAddr(0x1401) == -1);
        CHECK(table.indexOfAddr(0x0064) == -1);
    }

    SECTION("count one holds one group address")
    {
        table.setCount(1);
        table.setAddress(0, 0x0064);
        table.setAddress(1, 0x1401);
        CHECK(table.indexOfAddr(0x0064) == 1);
        CHECK(table.indexOfAddr(0x1401) == -1);
    }

    // The largest table that ends with the user EEPROM (userEepromSYSTEMB.h): the 2 octets count and 127 group
    // addresses
    constexpr int MAX_COUNT = 127;
    constexpr uint16_t LARGEST_TABLE_SIZE = TABLE_LENGTH_FIELD_SIZE + ADDRESS_TABLE_ENTRY_SIZE * MAX_COUNT;
    constexpr uint16_t NEAR_END = SystemBWithSpiExtension::EXTENSION_START - LARGEST_TABLE_SIZE;

    SECTION("the largest table in the user memory finds its last entry")
    {
        table.place(NEAR_END);
        table.setCount(MAX_COUNT);
        for (int i = 0; i < MAX_COUNT; ++i)
        {
            table.setAddress(i, 0x2000 + i);
        }
        CHECK(table.indexOfAddr(0x2000) == 1);
        CHECK(table.indexOfAddr(0x2000 + MAX_COUNT - 1) == MAX_COUNT);
    }

    SECTION("a table over the end of the user memory finds nothing, also in the first chunk")
    {
        table.place(NEAR_END);
        table.setCount(MAX_COUNT + 1);
        for (int i = 0; i < MAX_COUNT; ++i)
        {
            table.setAddress(i, 0x2000 + i);
        }
        CHECK(table.indexOfAddr(0x2000) == -1);
        CHECK(table.indexOfAddr(0x2000 + MAX_COUNT - 1) == -1);
    }

    SECTION("address count is the big endian 16 bit value")
    {
        table.setCount(3);
        CHECK(table.tableLength() == 3);
        table.setCount(0x0102);
        CHECK(table.tableLength() == 0x0102);
    }
}

TEST_CASE("SYSTEMB with an extension the bus interrupt can't read keeps no RAM copy", "[systemb][addr_tables_systemb]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    SystemBWithSpiExtension f(beforeBegin);
    TestAddrTablesSYSTEMB& table = f.table;

    SECTION("a change of the table counts at once, without a refresh")
    {
        table.setCount(1);
        table.setAddress(0, 0x0064);
        REQUIRE(table.indexOfAddr(0x0064) == 1);

        table.setAddress(0, 0x1401);
        table.setCount(2);
        table.setAddress(1, 0x1402);
        CHECK(table.indexOfAddr(0x0064) == -1);
        CHECK(table.indexOfAddr(0x1401) == 1);
        CHECK(table.indexOfAddr(0x1402) == 2);
        CHECK(table.tableLength() == 2);
    }

    SECTION("a new load state of the address table reads nothing, also not a table in the extension")
    {
        // A copy would be read again here (BCU2::storeLoadState(), AddrTablesBCU2::refreshGroupAddresses())
        const uint16_t tableAddress = SystemBWithSpiExtension::EXTENSION_START;
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(tableAddress));
        const uint8_t count[2] = {0, 1};
        REQUIRE(f.extension.write(tableAddress, count, sizeof(count)));
        f.putAddressInExtension(tableAddress, 1, 0x1401);
        REQUIRE(f.extension.flush());
        const auto busBytes = f.chip.busBytes;
        CHECK(table.bcu.storeLoadState(OT_ADDR_TABLE, LS_LOADED) == LS_LOADED);
        CHECK(f.chip.busBytes == busBytes);
    }
}

TEST_CASE("SYSTEMB with an extension the bus interrupt can't read searches only the user EEPROM",
          "[systemb][addr_tables_systemb]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    SystemBWithSpiExtension f(beforeBegin);
    TestAddrTablesSYSTEMB& table = f.table;
    constexpr uint16_t FIRST_ADDRESS = 0x2000;

    SECTION("a table completely in the user EEPROM is found")
    {
        // The largest table: behind the count there is room for 127 group addresses up to the end of the user EEPROM
        constexpr int MAX_COUNT = 127;
        constexpr uint16_t LARGEST_TABLE_SIZE = TABLE_LENGTH_FIELD_SIZE + ADDRESS_TABLE_ENTRY_SIZE * MAX_COUNT;
        table.place(SystemBWithSpiExtension::EXTENSION_START - LARGEST_TABLE_SIZE);
        table.setCount(MAX_COUNT);
        for (int i = 0; i < MAX_COUNT; ++i)
        {
            table.setAddress(i, FIRST_ADDRESS + i);
        }
        const auto busBytes = f.chip.busBytes;
        CHECK(table.indexOfAddr(FIRST_ADDRESS) == 1);
        CHECK(table.indexOfAddr(FIRST_ADDRESS + MAX_COUNT - 1) == MAX_COUNT);
        CHECK(table.indexOfAddr(FIRST_ADDRESS + MAX_COUNT) == -1);
        CHECK(table.tableLength() == MAX_COUNT);
        CHECK(f.chip.busBytes == busBytes);
    }

    SECTION("a table whose last byte is the first byte of the extension finds nothing")
    {
        // COUNT one octet behind the largest table, the last group address takes the last octet of the user EEPROM and
        // the first one of the extension
        constexpr int COUNT = 127;
        constexpr uint16_t TABLE_ADDRESS = SystemBWithSpiExtension::EXTENSION_START - 2 * COUNT - 1;
        constexpr uint16_t LAST_ADDRESS = FIRST_ADDRESS + COUNT - 1;
        table.place(TABLE_ADDRESS);
        table.setCount(COUNT);
        for (int i = 0; i < COUNT - 1; ++i)
        {
            table.setAddress(i, FIRST_ADDRESS + i);
        }
        // the high octet of the last entry
        constexpr int LAST_ENTRY = TABLE_LENGTH_FIELD_SIZE + ADDRESS_TABLE_ENTRY_SIZE * (COUNT - 1);
        table.rawAddressTableData[LAST_ENTRY] = static_cast<uint8_t>(LAST_ADDRESS >> 8);
        const uint8_t lowByte = static_cast<uint8_t>(LAST_ADDRESS);
        REQUIRE(f.extension.write(SystemBWithSpiExtension::EXTENSION_START, &lowByte, 1));
        REQUIRE(f.extension.flush());

        const auto busBytes = f.chip.busBytes;
        CHECK(table.indexOfAddr(FIRST_ADDRESS) == -1);
        CHECK(table.indexOfAddr(LAST_ADDRESS) == -1);
        CHECK(table.tableLength() == COUNT);
        CHECK(f.chip.busBytes == busBytes);
    }

    SECTION("a table that runs into the extension finds nothing and reads nothing from the chip")
    {
        // The first chunk of 16 group addresses ends with the user EEPROM, the second one is in the extension
        constexpr int COUNT = 2 * AddrTables::TableReadChunk;
        constexpr int IN_USER_EEPROM = AddrTables::TableReadChunk;
        constexpr uint16_t TABLE_ADDRESS = SystemBWithSpiExtension::EXTENSION_START - 2 - 2 * IN_USER_EEPROM;
        table.place(TABLE_ADDRESS);
        table.setCount(COUNT);
        for (int i = 0; i < IN_USER_EEPROM; ++i)
        {
            table.setAddress(i, FIRST_ADDRESS + i);
        }
        for (int index = IN_USER_EEPROM + 1; index <= COUNT; ++index)
        {
            f.putAddressInExtension(TABLE_ADDRESS, index, FIRST_ADDRESS + index - 1);
        }
        REQUIRE(f.extension.flush());

        const auto busBytes = f.chip.busBytes;
        CHECK(table.indexOfAddr(FIRST_ADDRESS) == -1);
        CHECK(table.indexOfAddr(FIRST_ADDRESS + IN_USER_EEPROM) == -1);
        CHECK(table.tableLength() == COUNT); // the count is in the user EEPROM
        CHECK(f.chip.busBytes == busBytes);

        // Reading the table outside of the search still reaches the extension
        uint8_t entry[2] = {};
        CHECK(table.bcu.addrTables->readAddrTable(2 * (IN_USER_EEPROM + 1), entry, sizeof(entry)));
        CHECK(makeWord(entry[0], entry[1]) == FIRST_ADDRESS + IN_USER_EEPROM);
        CHECK(f.chip.busBytes > busBytes);
    }

    SECTION("a count in the extension is no table")
    {
        constexpr uint16_t TABLE_ADDRESS = SystemBWithSpiExtension::EXTENSION_START;
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(TABLE_ADDRESS));
        const uint8_t count[2] = {0, 1};
        REQUIRE(f.extension.write(TABLE_ADDRESS, count, sizeof(count)));
        f.putAddressInExtension(TABLE_ADDRESS, 1, FIRST_ADDRESS);
        REQUIRE(f.extension.flush());

        const auto busBytes = f.chip.busBytes;
        uint16_t length = 0;
        CHECK_FALSE(table.bcu.addrTables->tableLength(length));
        CHECK(table.indexOfAddr(FIRST_ADDRESS) == -1);
        CHECK(f.chip.busBytes == busBytes);
    }
}

namespace
{
    /**
     * Writes the association @p entry (from 0) of the association table @p table of SYSTEM B in format 1 (KNX 03_05_01
     * 4.17.5.2.5): the index of the group address in the address table and the object, 2 octets each, high octet first
     */
    void putAssociation(uint8_t* table, const int entry, const int addressIndex, const int objno)
    {
        uint8_t* const association = table + TABLE_LENGTH_FIELD_SIZE + ASSOCIATION_TABLE_ENTRY_SIZE * entry;
        putTableCount(association, addressIndex);
        putTableCount(association + sizeof(uint16_t), objno);
    }
} // namespace

TEST_CASE("SYSTEMB tables are read without pointers in the SYSTEM B layout", "[systemb][addr_tables_systemb]")
{
    constexpr uint16_t ASSOCIATION_TABLE_ADDRESS = 0x3800;
    TestAddrTablesSYSTEMB table;
    REQUIRE(table.bcu.userEeprom->setAssocTabAddr(ASSOCIATION_TABLE_ADDRESS));
    uint8_t* const associations =
            &table.bcu.userEeprom->mirror()[ASSOCIATION_TABLE_ADDRESS - table.bcu.userEeprom->startAddr()];
    // SYSTEMB derives from MASK0701, the reads must reach the SYSTEM B tables also through these base classes
    AddrTables* tables = table.bcu.addrTables;
    auto* tablesBCU2 = static_cast<AddrTablesBCU2*>(table.bcu.addrTables);
    uint8_t buffer[8] = {};

    table.setCount(3);
    table.setAddress(0, 0x0801);
    table.setAddress(1, 0x0802);
    table.setAddress(2, 0x0803);
    table.setAddress(3, 0xa55a); // behind the table
    putTableCount(associations, 2);
    putAssociation(associations, 0, 2, 5);
    putAssociation(associations, 1, 0x0102, 0x0304);
    putAssociation(associations, 2, 3, 6); // behind the table

    SECTION("address table: 2 octets count, then 2 octets per group address")
    {
        REQUIRE(tablesBCU2->readAddrTable(0, buffer, 2));
        CHECK(buffer[0] == 0x00);
        CHECK(buffer[1] == 0x03);
        REQUIRE(tablesBCU2->readAddrTable(2 * 3, buffer, 2));
        CHECK(buffer[0] == 0x08);
        CHECK(buffer[1] == 0x03);
        REQUIRE(tablesBCU2->readAddrTable(2, buffer, 6));
        CHECK(buffer[0] == 0x08);
        CHECK(buffer[5] == 0x03);
    }

    SECTION("association table: 2 octets count, then 4 octets per entry")
    {
        REQUIRE(tables->readAssocTable(0, buffer, 2));
        CHECK(buffer[0] == 0x00);
        CHECK(buffer[1] == 0x02);
        REQUIRE(tables->readAssocTable(2 + 4 * 1, buffer, 4));
        CHECK(buffer[0] == 0x01);
        CHECK(buffer[1] == 0x02);
        CHECK(buffer[2] == 0x03);
        CHECK(buffer[3] == 0x04);
    }

    SECTION("bytes behind the last entry are not read")
    {
        CHECK_FALSE(tablesBCU2->readAddrTable(2 * 4, buffer, 2));
        CHECK_FALSE(tablesBCU2->readAddrTable(2 * 3, buffer, 3));
        CHECK_FALSE(tables->readAssocTable(2 + 4 * 2, buffer, 4));
        CHECK_FALSE(tables->readAssocTable(2 + 4 * 1, buffer, 5));
        CHECK(tables->readAssocTable(2 + 4 * 2, buffer, 0));
    }

    SECTION("256 and more entries use both octets of the count")
    {
        table.setCount(0x0102);
        putTableCount(associations, 0x0304);
        CHECK(tablesBCU2->readAddrTable(2 * 0x0102, buffer, 2));
        CHECK_FALSE(tablesBCU2->readAddrTable(2 * 0x0103, buffer, 2));
        REQUIRE(tables->readAssocTable(0, buffer, 2));
        CHECK(buffer[0] == 0x03);
        CHECK(buffer[1] == 0x04);
    }

    SECTION("table outside of the user memory is not read")
    {
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(0x0100));
        REQUIRE(table.bcu.userEeprom->setAssocTabAddr(0x0100));
        CHECK_FALSE(tablesBCU2->readAddrTable(0, buffer, 2));
        CHECK_FALSE(tables->readAssocTable(0, buffer, 2));
    }
}

TEST_CASE("SYSTEMB address table with the table address 0 has no table", "[addr_tables_systemb][systemb]")
{
    // The table address 0 means that no memory is allocated (KNX 03_05_03 3.5.1.2 p. 40, 03_05_01 4.20.3.3.6), it is
    // set by the Unload and by an allocation of 0 octets. Here the MemMapper holds a valid table at the address 0
    // (flash offset and size like in mask0701_fixture.cpp), the address table must not read it.
    constexpr uint32_t MAPPER_FLASH_BASE = 0xe000;
    constexpr uint32_t MAPPER_FLASH_SIZE = 0x1000;
    constexpr uint16_t NO_TABLE = 0;
    constexpr uint16_t GROUP_ADDRESS = 0x1401;
    // count 1 and one group address (KNX 03_05_01 4.16.8.2.4 Table 78)
    uint8_t tableAtZero[4] = {0x00, 0x01, GROUP_ADDRESS >> 8, GROUP_ADDRESS & 255};

    TestAddrTablesSYSTEMB table;
    MemMapper mapper(MAPPER_FLASH_BASE, MAPPER_FLASH_SIZE, false);
    REQUIRE(mapper.addRange(NO_TABLE, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    REQUIRE(mapper.writeMemPtr(NO_TABLE, tableAtZero, sizeof(tableAtZero)) == MemMapper::Error::Success);
    table.bcu.setMemMapper(&mapper);
    REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NO_TABLE));

    uint16_t length = 0;
    CHECK_FALSE(table.bcu.addrTables->tableLength(length));
    CHECK(table.indexOfAddr(GROUP_ADDRESS) == -1);
    table.bcu.setMemMapper(nullptr);
}

TEST_CASE("SYSTEMB address table and association table read no further than their allocation",
          "[addr_tables_systemb][systemb]")
{
    // A table head that names more entries than the allocated segment holds (e.g. after a wrong download) must not
    // make the tables read the octets of the next table. The segment is the allocation size of the data relative
    // allocation (KNX 03_05_03 3.5.1.2), counted from the 2 octet count of the table (03_05_01 4.16.8.2.4, 4.17.5.2.5).
    constexpr uint32_t ADDRESS_TABLE_INDEX = 0;
    constexpr uint32_t ASSOCIATION_TABLE_INDEX = 1;
    constexpr uint16_t ASSOCIATION_TABLE_ADDRESS = 0x3500;
    constexpr uint32_t ALLOCATED_ENTRIES = 3;
    constexpr uint8_t NAMED_ENTRIES = 0x7F; // count in the head, far more than ALLOCATED_ENTRIES
    constexpr uint32_t ADDRESS_ENTRY_SIZE = ADDRESS_TABLE_ENTRY_SIZE;
    constexpr uint32_t ASSOCIATION_ENTRY_SIZE = ASSOCIATION_TABLE_ENTRY_SIZE;
    constexpr uint32_t ADDRESS_SEGMENT_SIZE = TABLE_LENGTH_FIELD_SIZE + ALLOCATED_ENTRIES * ADDRESS_ENTRY_SIZE;
    constexpr uint32_t ASSOCIATION_SEGMENT_SIZE = TABLE_LENGTH_FIELD_SIZE + ALLOCATED_ENTRIES * ASSOCIATION_ENTRY_SIZE;
    uint8_t entry[ASSOCIATION_ENTRY_SIZE] = {};

    TestAddrTablesSYSTEMB table;
    UserEepromSYSTEMB* const userEeprom = static_cast<UserEepromSYSTEMB*>(table.bcu.userEeprom);
    table.setCount(NAMED_ENTRIES);
    REQUIRE(userEeprom->setAssocTabAddr(ASSOCIATION_TABLE_ADDRESS));
    uint8_t* const rawAssociationTableData =
        &userEeprom->mirror()[ASSOCIATION_TABLE_ADDRESS - userEeprom->startAddr()];
    putTableCount(rawAssociationTableData, NAMED_ENTRIES);
    REQUIRE(userEeprom->store().setAllocationSize(ADDRESS_TABLE_INDEX, ADDRESS_SEGMENT_SIZE));
    REQUIRE(userEeprom->store().setAllocationSize(ASSOCIATION_TABLE_INDEX, ASSOCIATION_SEGMENT_SIZE));

    SECTION("the last entry of the allocation is read")
    {
        CHECK(table.bcu.addrTables->readAddrTable(ADDRESS_SEGMENT_SIZE - ADDRESS_ENTRY_SIZE, entry,
                                                  ADDRESS_ENTRY_SIZE));
        CHECK(table.bcu.addrTables->readAssocTable(ASSOCIATION_SEGMENT_SIZE - ASSOCIATION_ENTRY_SIZE, entry,
                                                   ASSOCIATION_ENTRY_SIZE));
    }

    SECTION("the first octet behind the allocation is not read")
    {
        CHECK_FALSE(table.bcu.addrTables->readAddrTable(ADDRESS_SEGMENT_SIZE, entry, 1));
        CHECK_FALSE(table.bcu.addrTables->readAssocTable(ASSOCIATION_SEGMENT_SIZE, entry, 1));
    }

    SECTION("an entry that ends behind the allocation is not read")
    {
        CHECK_FALSE(table.bcu.addrTables->readAddrTable(ADDRESS_SEGMENT_SIZE - 1, entry, ADDRESS_ENTRY_SIZE));
        CHECK_FALSE(table.bcu.addrTables->readAssocTable(ASSOCIATION_SEGMENT_SIZE - 1, entry,
                                                         ASSOCIATION_ENTRY_SIZE));
    }

    SECTION("without an allocation size the head decides")
    {
        REQUIRE(userEeprom->store().setAllocationSize(ADDRESS_TABLE_INDEX, 0));
        REQUIRE(userEeprom->store().setAllocationSize(ASSOCIATION_TABLE_INDEX, 0));
        CHECK(table.bcu.addrTables->readAddrTable(ADDRESS_SEGMENT_SIZE, entry, ADDRESS_ENTRY_SIZE));
        CHECK(table.bcu.addrTables->readAssocTable(ASSOCIATION_SEGMENT_SIZE, entry, ASSOCIATION_ENTRY_SIZE));
    }
}
