/*
 * Tests for the SYSTEMB address table (addr_tablesSYSTEMB.h)
 */

#include "addr_table_entries.h"

#include <protocol.h>

#include <cstdint>
#include <sblib/eib/addr_tablesSYSTEMB.h>
#include <sblib/bits.h>
#include <sblib/eib/userEepromSpi.h>
#include <sblib/eib/userMemoryExtension.h>
#include <sblib/mem_mapper.h>
#include <spi_eeprom_emulator.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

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
        uint8_t* rawAddressTableData = nullptr;

        TestAddrTablesSYSTEMB()
        {
            IAP_Init_Flash(0xff);
            place(TableAddress);
        }

        void place(const uint16_t address)
        {
            REQUIRE(bcu.userEeprom->setAddrTabAddr(address));
            rawAddressTableData = &bcu.userEeprom->userEepromData[address - bcu.userEeprom->startAddr()];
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
     * EEPROM (0x3eff, userEepromSYSTEMB.h). The bus interrupt can't read the extension.
     */
    struct SystemBWithSpiExtension
    {
        static constexpr uint32_t ExtensionStart = 0x3f00;
        static constexpr uint32_t ExtensionSize = 256;
        static constexpr uint32_t WriteTimeUs = 50; //!< short write cycles keep the tests fast

        SpiEepromEmulator chip{SPI_EEPROM_M95512R, WriteTimeUs};
        SpiEeprom eeprom{chip, SPI_EEPROM_M95512R};
        UserEepromSpi backend{eeprom, ExtensionSize};
        UserMemoryExtension extension{ExtensionStart, ExtensionSize, &backend};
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
            table.place(TestAddrTablesSYSTEMB::TableAddress);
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

TEST_CASE("SYSTEMB address table count excludes the individual address", "[addr_tables_systemb]")
{
    TestAddrTablesSYSTEMB table;

    // Count 0 accepts all group telegrams (KNX 03_05_01 4.16.8.2.4), none of them has an index, as for BCU1 and BCU2.
    // The bus accepts them in Bus::handleTelegram()
    SECTION("count zero has no index")
    {
        table.rawAddressTableData[0] = 0;
        table.rawAddressTableData[1] = 0;
        putAddress(table.rawAddressTableData + 2, 0, 0x1401);
        CHECK(table.indexOfAddr(0x1401) == -1);
        CHECK(table.indexOfAddr(0x0064) == -1);
    }

    SECTION("count one holds one group address")
    {
        table.rawAddressTableData[0] = 0;
        table.rawAddressTableData[1] = 1;
        putAddress(table.rawAddressTableData + 2, 0, 0x0064);
        putAddress(table.rawAddressTableData + 2, 1, 0x1401);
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
        table.rawAddressTableData[0] = MaxCount >> 8;
        table.rawAddressTableData[1] = MaxCount & 255;
        for (int i = 0; i < MaxCount; ++i)
        {
            putAddress(table.rawAddressTableData + 2, i, 0x2000 + i);
        }
        CHECK(table.indexOfAddr(0x2000) == 1);
        CHECK(table.indexOfAddr(0x2000 + MaxCount - 1) == MaxCount);
    }

    SECTION("a table over the end of the user memory finds nothing, also in the first chunk")
    {
        table.place(NearEnd);
        table.rawAddressTableData[0] = (MaxCount + 1) >> 8;
        table.rawAddressTableData[1] = (MaxCount + 1) & 255;
        for (int i = 0; i < MaxCount; ++i)
        {
            putAddress(table.rawAddressTableData + 2, i, 0x2000 + i);
        }
        CHECK(table.indexOfAddr(0x2000) == -1);
        CHECK(table.indexOfAddr(0x2000 + MaxCount - 1) == -1);
    }

    SECTION("address count is the big endian 16 bit value")
    {
        table.rawAddressTableData[0] = 0x00;
        table.rawAddressTableData[1] = 0x03;
        CHECK(table.tableLength() == 3);
        table.rawAddressTableData[0] = 0x01;
        table.rawAddressTableData[1] = 0x02;
        CHECK(table.tableLength() == 0x0102);
    }
}

TEST_CASE("SYSTEMB with an extension the bus interrupt can't read keeps no RAM copy", "[addr_tables_systemb]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    SystemBWithSpiExtension f(beforeBegin);
    TestAddrTablesSYSTEMB& table = f.table;

    SECTION("a change of the table counts at once, without a refresh")
    {
        table.rawAddressTableData[0] = 0;
        table.rawAddressTableData[1] = 1;
        putAddress(table.rawAddressTableData + 2, 0, 0x0064);
        REQUIRE(table.indexOfAddr(0x0064) == 1);

        putAddress(table.rawAddressTableData + 2, 0, 0x1401);
        table.rawAddressTableData[1] = 2;
        putAddress(table.rawAddressTableData + 2, 1, 0x1402);
        CHECK(table.indexOfAddr(0x0064) == -1);
        CHECK(table.indexOfAddr(0x1401) == 1);
        CHECK(table.indexOfAddr(0x1402) == 2);
        CHECK(table.tableLength() == 2);
    }

    SECTION("a new load state of the address table reads nothing, also not a table in the extension")
    {
        // A copy would be read again here (BCU2::storeLoadState(), AddrTablesBCU2::refreshGroupAddresses())
        const uint16_t tableAddress = SystemBWithSpiExtension::ExtensionStart;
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
          "[addr_tables_systemb]")
{
    const bool beforeBegin = GENERATE(false, true);
    CAPTURE(beforeBegin);
    SystemBWithSpiExtension f(beforeBegin);
    TestAddrTablesSYSTEMB& table = f.table;
    constexpr uint16_t FirstAddress = 0x2000;

    SECTION("a table completely in the user EEPROM is found")
    {
        // The largest table: behind the count at 0x3e00 there is room for 127 group addresses
        constexpr int MaxCount = 127;
        table.place(0x3e00);
        table.rawAddressTableData[0] = 0;
        table.rawAddressTableData[1] = MaxCount;
        for (int i = 0; i < MaxCount; ++i)
        {
            putAddress(table.rawAddressTableData + 2, i, FirstAddress + i);
        }
        const auto busBytes = f.chip.busBytes;
        CHECK(table.indexOfAddr(FirstAddress) == 1);
        CHECK(table.indexOfAddr(FirstAddress + MaxCount - 1) == MaxCount);
        CHECK(table.indexOfAddr(FirstAddress + MaxCount) == -1);
        CHECK(table.tableLength() == MaxCount);
        CHECK(f.chip.busBytes == busBytes);
    }

    SECTION("a table whose last byte is the first byte of the extension finds nothing")
    {
        // Count at 0x3e01, the last group address takes 0x3eff and 0x3f00
        constexpr int Count = 127;
        constexpr uint16_t TableAddress = 0x3e01;
        constexpr uint16_t LastAddress = FirstAddress + Count - 1;
        table.place(TableAddress);
        table.rawAddressTableData[0] = 0;
        table.rawAddressTableData[1] = Count;
        for (int i = 0; i < Count - 1; ++i)
        {
            putAddress(table.rawAddressTableData + 2, i, FirstAddress + i);
        }
        table.rawAddressTableData[2 * Count] = static_cast<uint8_t>(LastAddress >> 8);
        const uint8_t lowByte = static_cast<uint8_t>(LastAddress);
        REQUIRE(f.extension.write(SystemBWithSpiExtension::ExtensionStart, &lowByte, 1));
        REQUIRE(f.extension.flush());

        const auto busBytes = f.chip.busBytes;
        CHECK(table.indexOfAddr(FirstAddress) == -1);
        CHECK(table.indexOfAddr(LastAddress) == -1);
        CHECK(table.tableLength() == Count);
        CHECK(f.chip.busBytes == busBytes);
    }

    SECTION("a table that runs into the extension finds nothing and reads nothing from the chip")
    {
        // The first chunk of 16 group addresses ends with the user EEPROM, the second one is in the extension
        constexpr int Count = 2 * AddrTables::TableReadChunk;
        constexpr int InUserEeprom = AddrTables::TableReadChunk;
        constexpr uint16_t TableAddress = SystemBWithSpiExtension::ExtensionStart - 2 - 2 * InUserEeprom;
        table.place(TableAddress);
        table.rawAddressTableData[0] = 0;
        table.rawAddressTableData[1] = Count;
        for (int i = 0; i < InUserEeprom; ++i)
        {
            putAddress(table.rawAddressTableData + 2, i, FirstAddress + i);
        }
        for (int index = InUserEeprom + 1; index <= Count; ++index)
        {
            f.putAddressInExtension(TableAddress, index, FirstAddress + index - 1);
        }
        REQUIRE(f.extension.flush());

        const auto busBytes = f.chip.busBytes;
        CHECK(table.indexOfAddr(FirstAddress) == -1);
        CHECK(table.indexOfAddr(FirstAddress + InUserEeprom) == -1);
        CHECK(table.tableLength() == Count); // the count is in the user EEPROM
        CHECK(f.chip.busBytes == busBytes);

        // Reading the table outside of the search still reaches the extension
        uint8_t entry[2] = {};
        CHECK(table.bcu.addrTables->readAddrTable(2 * (InUserEeprom + 1), entry, sizeof(entry)));
        CHECK(makeWord(entry[0], entry[1]) == FirstAddress + InUserEeprom);
        CHECK(f.chip.busBytes > busBytes);
    }

    SECTION("a count in the extension is no table")
    {
        constexpr uint16_t TableAddress = SystemBWithSpiExtension::ExtensionStart;
        REQUIRE(table.bcu.userEeprom->setAddrTabAddr(TableAddress));
        const uint8_t count[2] = {0, 1};
        REQUIRE(f.extension.write(TableAddress, count, sizeof(count)));
        f.putAddressInExtension(TableAddress, 1, FirstAddress);
        REQUIRE(f.extension.flush());

        const auto busBytes = f.chip.busBytes;
        uint16_t length = 0;
        CHECK_FALSE(table.bcu.addrTables->tableLength(length));
        CHECK(table.indexOfAddr(FirstAddress) == -1);
        CHECK(f.chip.busBytes == busBytes);
    }
}

TEST_CASE("SYSTEMB address table with the table address 0 has no table", "[addr_tables_systemb][systemB]")
{
    // The table address 0 means that no memory is allocated (KNX 03_05_03 3.5.1.2 p. 40, 03_05_01 4.20.3.3.6), it is
    // set by the Unload and by an allocation of 0 octets. Here the MemMapper holds a valid table at the address 0
    // (flash offset and size like in mask0701_fixture.cpp), the address table must not read it.
    constexpr uint32_t MapperFlashBase = 0xe000;
    constexpr uint32_t MapperFlashSize = 0x1000;
    constexpr uint16_t NoTable = 0;
    constexpr uint16_t GroupAddress = 0x1401;
    // count 1 and one group address (KNX 03_05_01 4.16.8.2.4 Table 78)
    uint8_t tableAtZero[4] = {0x00, 0x01, GroupAddress >> 8, GroupAddress & 255};

    TestAddrTablesSYSTEMB table;
    MemMapper mapper(MapperFlashBase, MapperFlashSize, false);
    REQUIRE(mapper.addRange(NoTable, FLASH_PAGE_SIZE) == MemMapper::Error::Success);
    REQUIRE(mapper.writeMemPtr(NoTable, tableAtZero, sizeof(tableAtZero)) == MemMapper::Error::Success);
    table.bcu.setMemMapper(&mapper);
    REQUIRE(table.bcu.userEeprom->setAddrTabAddr(NoTable));

    uint16_t length = 0;
    CHECK_FALSE(table.bcu.addrTables->tableLength(length));
    CHECK(table.indexOfAddr(GroupAddress) == -1);
    table.bcu.setMemMapper(nullptr);
}
