/*
 * Tests of System B with a MemMapper whose old ranges overlap the user EEPROM or the user RAM: the memory of the core
 * has precedence over the MemMapper, so the memory services and the core see the same octets. The ranges of the
 * MemMapper stay in the flash, the code only ignores the overlapping part.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "load_state_helpers.h"
#include "../systemb_test_constants.h"
#include <iap_emu.h>
#include <sblib/eib/systemb.h>
#include <sblib/eib/typesSYSTEMB.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/eib/userRamSYSTEMB.h>
#include <sblib/mem_mapper.h>
#include <cstdint>
#include <memory>
#include <vector>

#include <catch.hpp> // If possible, include catch.hpp as last header

using namespace loadStateHelpers;

namespace
{
    constexpr uint32_t MAPPER_FLASH = 0xe000; // flash offset and size like in test_bus_receive_systemb.cpp
    constexpr uint32_t MAPPER_FLASH_SIZE = 0x1000;
    constexpr uint32_t PAGE = FLASH_PAGE_SIZE;
    constexpr uint8_t OLD_VALUE = 0xEE; //!< content of the old range of the MemMapper in the flash

    constexpr uint32_t EEPROM_START = UserEepromSYSTEMB::USER_EEPROM_START;
    constexpr uint32_t EEPROM_END = EEPROM_START + UserEepromSYSTEMB::USER_EEPROM_SIZE; //!< first address behind it
    constexpr uint32_t FIRST_SEGMENT = UserEepromSYSTEMB::ALLOCATION_START; //!< first octet of the allocation
    constexpr uint32_t RAM_START = UserRamSYSTEMB::USER_RAM_START;
    constexpr uint32_t RAM_END = RAM_START + UserRamSYSTEMB::USER_RAM_SIZE; //!< first address behind it

    struct OldRange
    {
        uint32_t start;
        uint32_t length;
    };

    /** The flash holds the ranges of an earlier image, each with OLD_VALUE, before the device starts */
    void writeOldMapping(const std::vector<OldRange>& ranges)
    {
        MemMapper mapper(MAPPER_FLASH, MAPPER_FLASH_SIZE, false);
        for (const OldRange& range : ranges)
        {
            REQUIRE(mapper.addRange(range.start, range.length) == MemMapper::Error::Success);
            std::vector<uint8_t> content(range.length, OLD_VALUE);
            REQUIRE(mapper.writeMemPtr(range.start, content.data(), content.size()) == MemMapper::Error::Success);
        }
        static_cast<void>(mapper.doFlash());
        REQUIRE_FALSE(mapper.isModified());
    }

    /** A System B with the MemMapper of the flash, like an application does at the start */
    struct Device
    {
        Device()
        {
            bcu.setMemMapper(&mapper);
            bcu.begin(0x004c, 0x03f2, 0x10);
        }

        ~Device()
        {
            bcu.setMemMapper(nullptr); // the MemMapper ends before the bcu
        }

        Device(const Device&) = delete;
        Device& operator=(const Device&) = delete;

        bool write(const uint32_t address, const std::vector<uint8_t>& data)
        {
            std::vector<uint8_t> copy = data;
            return bcu.processApciMemoryWritePDU(static_cast<int>(address), copy.data(), static_cast<int>(copy.size()));
        }

        /** The octets as the memory service reads them */
        std::vector<uint8_t> service(const uint32_t address, const size_t count)
        {
            std::vector<uint8_t> data(count);
            REQUIRE(bcu.processApciMemoryReadPDU(static_cast<int>(address), data.data(), static_cast<int>(count)));
            return data;
        }

        /** The octets as the core reads them (the bus interrupt reads the tables like this) */
        std::vector<uint8_t> core(const uint32_t address, const size_t count) const
        {
            std::vector<uint8_t> data(count);
            REQUIRE(bcu.readUserMemory(address, data.data(), count));
            return data;
        }

        /** The octets in the MemMapper */
        std::vector<uint8_t> mapped(const uint32_t address, const size_t count)
        {
            std::vector<uint8_t> data(count);
            REQUIRE(mapper.readMemPtr(address, data.data(), count, false) == MemMapper::Error::Success);
            return data;
        }

        MemMapper mapper{MAPPER_FLASH, MAPPER_FLASH_SIZE, false};
        SYSTEMB bcu;
    };

    std::vector<uint8_t> sequence(const size_t count, const uint8_t first)
    {
        std::vector<uint8_t> data(count);
        for (size_t i = 0; i < count; i++)
        {
            data[i] = static_cast<uint8_t>(first + i);
        }
        return data;
    }

    const std::vector<uint8_t> TABLE = {0x00, 0x02, 0x08, 0x01, 0x08, 0x02}; //!< address table with two entries
} // namespace

TEST_CASE("SYSTEM B loads a table into the user EEPROM that an old MemMapper range covers",
          "[systemb][memMapper][userEeprom]")
{
    // the old range covers the segment of the first table completely, or reaches into it from the front
    const OldRange old = GENERATE(OldRange{FIRST_SEGMENT, PAGE}, OldRange{FIRST_SEGMENT - PAGE, 2 * PAGE});
    CAPTURE(old.start, old.length);
    IAP_Init_Flash(0xff);
    writeOldMapping({old});
    {
        Device device;
        REQUIRE(loadEvent(device.bcu, OBJECT_IDX_ADDRESS_TABLE, mask07xx::loadControlIo(LC_START_LOADING)) ==
                LS_LOADING);
        REQUIRE(loadEvent(device.bcu, OBJECT_IDX_ADDRESS_TABLE, systemBSegmentIo()) == LS_LOADING);
        REQUIRE(device.write(FIRST_SEGMENT, TABLE));
        REQUIRE(loadEvent(device.bcu, OBJECT_IDX_ADDRESS_TABLE, mask07xx::loadControlIo(LC_LOAD_COMPLETED)) ==
                LS_LOADED);

        CHECK(device.service(FIRST_SEGMENT, TABLE.size()) == TABLE);
        CHECK(device.core(FIRST_SEGMENT, TABLE.size()) == TABLE);
        CHECK(device.mapped(FIRST_SEGMENT, TABLE.size()) == std::vector<uint8_t>(TABLE.size(), OLD_VALUE));
        flushFromLoop(device.bcu);
    }

    // after the restart the core finds the table, the old data are still in the flash
    Device restarted;
    CHECK(restarted.core(FIRST_SEGMENT, TABLE.size()) == TABLE);
    CHECK(restarted.service(FIRST_SEGMENT, TABLE.size()) == TABLE);
    CHECK(restarted.mapped(FIRST_SEGMENT, TABLE.size()) == std::vector<uint8_t>(TABLE.size(), OLD_VALUE));
}

TEST_CASE("SYSTEM B writes and reads across the end of the user EEPROM into the MemMapper",
          "[systemb][memMapper][userEeprom]")
{
    constexpr size_t INSIDE = 4;
    constexpr size_t BEHIND = 4;
    IAP_Init_Flash(0xff);
    writeOldMapping({{EEPROM_END - PAGE, 2 * PAGE}});
    Device device;
    const std::vector<uint8_t> data = sequence(INSIDE + BEHIND, 0x10);
    const std::vector<uint8_t> inside(data.begin(), data.begin() + INSIDE);
    const std::vector<uint8_t> behind(data.begin() + INSIDE, data.end());

    REQUIRE(device.write(EEPROM_END - INSIDE, data));
    CHECK(device.core(EEPROM_END - INSIDE, INSIDE) == inside);              // the part inside is in the core
    CHECK(device.mapped(EEPROM_END, BEHIND) == behind);                     // the part behind stays reachable
    CHECK(device.mapped(EEPROM_END - PAGE, PAGE - INSIDE) == std::vector<uint8_t>(PAGE - INSIDE, OLD_VALUE));
    CHECK(device.service(EEPROM_END - INSIDE, data.size()) == data);        // across the end
}

TEST_CASE("SYSTEM B writes and reads from the MemMapper in front into the user EEPROM",
          "[systemb][memMapper][userEeprom]")
{
    constexpr size_t BEFORE = 4;
    constexpr size_t INSIDE = 4;
    IAP_Init_Flash(0xff);
    writeOldMapping({{EEPROM_START - PAGE, 2 * PAGE}});
    Device device;
    const std::vector<uint8_t> data = sequence(BEFORE + INSIDE, 0x20);
    const std::vector<uint8_t> before(data.begin(), data.begin() + BEFORE);
    const std::vector<uint8_t> inside(data.begin() + BEFORE, data.end());

    REQUIRE(device.write(EEPROM_START - BEFORE, data));
    CHECK(device.mapped(EEPROM_START - BEFORE, BEFORE) == before);
    CHECK(device.core(EEPROM_START, INSIDE) == inside);
    CHECK(device.service(EEPROM_START - BEFORE, data.size()) == data);
    // the old content of the range inside the user EEPROM is not visible
    CHECK(device.service(EEPROM_START + INSIDE, 2) == device.core(EEPROM_START + INSIDE, 2));
}

TEST_CASE("SYSTEM B keeps a MemMapper range behind the user EEPROM as it is", "[systemb][memMapper][userEeprom]")
{
    IAP_Init_Flash(0xff);
    writeOldMapping({{EEPROM_END, PAGE}});
    const std::vector<uint8_t> data = sequence(8, 0x30);
    {
        Device device;
        CHECK(device.service(EEPROM_END, data.size()) == std::vector<uint8_t>(data.size(), OLD_VALUE));
        REQUIRE(device.write(EEPROM_END + 4, data));
        CHECK(device.service(EEPROM_END + 4, data.size()) == data);
        CHECK(device.mapped(EEPROM_END + 4, data.size()) == data);
        flushFromLoop(device.bcu);
    }
    Device restarted;
    CHECK(restarted.service(EEPROM_END + 4, data.size()) == data);
}

TEST_CASE("SYSTEM B writes and reads the user RAM that an old MemMapper range reaches into",
          "[systemb][memMapper][userRam]")
{
    constexpr size_t BEFORE = 4;
    constexpr size_t INSIDE = 4;
    IAP_Init_Flash(0xff);
    writeOldMapping({{RAM_START & ~(PAGE - 1), 2 * PAGE}}); // starts in front of the user RAM, ends inside
    Device device;

    SECTION("completely inside")
    {
        const std::vector<uint8_t> data = sequence(INSIDE, 0x40);
        REQUIRE(device.write(RAM_START, data));
        CHECK(device.core(RAM_START, INSIDE) == data);
        CHECK(device.service(RAM_START, INSIDE) == data);
        CHECK(device.mapped(RAM_START, INSIDE) == std::vector<uint8_t>(INSIDE, OLD_VALUE));
    }

    SECTION("from the MemMapper in front into the user RAM")
    {
        const std::vector<uint8_t> data = sequence(BEFORE + INSIDE, 0x50);
        REQUIRE(device.write(RAM_START - BEFORE, data));
        CHECK(device.mapped(RAM_START - BEFORE, BEFORE) ==
              std::vector<uint8_t>(data.begin(), data.begin() + BEFORE));
        CHECK(device.core(RAM_START, INSIDE) == std::vector<uint8_t>(data.begin() + BEFORE, data.end()));
        CHECK(device.service(RAM_START - BEFORE, data.size()) == data);
    }
}

TEST_CASE("SYSTEM B writes and reads across the end of the user RAM into the MemMapper",
          "[systemb][memMapper][userRam]")
{
    constexpr size_t INSIDE = 4;
    constexpr size_t BEHIND = 4;
    IAP_Init_Flash(0xff);
    writeOldMapping({{RAM_END - PAGE, 2 * PAGE}}); // starts inside the user RAM, ends behind it
    Device device;
    const std::vector<uint8_t> data = sequence(INSIDE + BEHIND, 0x60);
    const std::vector<uint8_t> inside(data.begin(), data.begin() + INSIDE);
    const std::vector<uint8_t> behind(data.begin() + INSIDE, data.end());

    REQUIRE(device.write(RAM_END - INSIDE, data));
    CHECK(device.core(RAM_END - INSIDE, INSIDE) == inside);
    CHECK(device.mapped(RAM_END, BEHIND) == behind);
    CHECK(device.mapped(RAM_END - PAGE, PAGE) == std::vector<uint8_t>(PAGE, OLD_VALUE)); // nothing in the old range
    CHECK(device.service(RAM_END - INSIDE, data.size()) == data);
}
