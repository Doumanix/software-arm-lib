/*
 *  test_eeprom_page_store.cpp - Tests of the power fail safe EepromPageStore
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include <iap_emu.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

#include <sblib/eib/eepromPageStore.h>
#include <sblib/eib/eepromStoreRegion.h>
#include <sblib/eib/userEepromBCU1.h>
#include <sblib/eib/userEepromBCU2.h>
#include <sblib/eib/userEepromMASK0701.h>
#include <sblib/eib/userEepromSYSTEMB.h>
#include <sblib/internal/iap.h>
#include <sblib/platform.h>

extern unsigned char FLASH[];

namespace
{
    using Content = std::vector<uint8_t>;

    // One configuration of the store
    struct Config
    {
        uint8_t* region;
        uint8_t units;
        uint32_t unitSize;
        uint32_t size;
        uint32_t legacyCopySize;
        uint32_t legacyOffset = 0; //!< offset of the legacy sector in the region
    };

    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t pageBuffer[FLASH_SECTOR_SIZE];

    // The legacy user EEPROM and the store on the LPC1115: the last flash sector, 16 pages
    uint8_t* lastSector()
    {
        return FLASH_BASE_ADDRESS + FLASH_SIZE - FLASH_SECTOR_SIZE;
    }

    const Config Bcu1 = {lastSector(), 16, FLASH_PAGE_SIZE, 256, 256};
    const Config Bcu2 = {lastSector(), 16, FLASH_PAGE_SIZE, 1024, 1024};
    const Config Mask0701 = {lastSector(), 16, FLASH_PAGE_SIZE, 3072, 4096};
    // Like the RP2350: erase units of a sector, four sectors away from the user EEPROM sector
    const Config Sector4k = {FLASH_BASE_ADDRESS + 8 * FLASH_SECTOR_SIZE, 4, FLASH_SECTOR_SIZE, 3072, 0};

    // The RP2350 layout (EepromStoreRegion): the five last sectors of the flash, the last one is the sector of
    // the legacy user EEPROM. BCU2 has four copies of 1024 bytes in that sector, MASK0701/SYSTEMB one of 4096.
    constexpr uint8_t RpUnits = EepromStoreRegion::Rp2350Units;
    constexpr uint32_t RpLegacyOffset = (RpUnits - 1) * FLASH_SECTOR_SIZE;

    uint8_t* rpRegion()
    {
        return FLASH_BASE_ADDRESS + FLASH_SIZE - RpUnits * FLASH_SECTOR_SIZE;
    }

    const Config RpBcu2 = {rpRegion(), RpUnits, FLASH_SECTOR_SIZE, 1024, 1024, RpLegacyOffset};
    const Config RpMask0701 = {rpRegion(), RpUnits, FLASH_SECTOR_SIZE, 3072, 4096, RpLegacyOffset};
    // Two logical pages, the most that N = 5 holds (L + 1 + 2 units), for the change of the page
    const Config RpTwoPages = {rpRegion(), RpUnits, FLASH_SECTOR_SIZE, 2 * FLASH_SECTOR_SIZE, 0, RpLegacyOffset};

    std::unique_ptr<EepromPageStore> makeStore(const Config& config)
    {
        return std::unique_ptr<EepromPageStore>(
                new EepromPageStore(config.region, config.units, config.unitSize, config.size, pageBuffer));
    }

    void initFlash()
    {
        IAP_Init_Flash(0xFF);
    }

    // Every store test programs erased bytes only
    void finish()
    {
        CHECK(IAP_Emu_GetProgramOnDirty() == 0);
        IAP_Init_Flash(0xFF);
    }

    uint8_t patternByte(const uint32_t seed, const uint32_t i)
    {
        return static_cast<uint8_t>((i * 31u) ^ (seed * 97u) ^ (i >> 8) ^ 0x5Cu);
    }

    Content pattern(const uint32_t seed, const uint32_t size)
    {
        Content content(size);
        for (uint32_t i = 0; i < size; i++)
        {
            content[i] = patternByte(seed, i);
        }
        return content;
    }

    Content readAll(const EepromPageStore& store, const uint32_t size)
    {
        Content content(size);
        REQUIRE(store.read(0, content.data(), size));
        return content;
    }

    // Write a directory directly into the flash (no programming), for the format tests
    void putDirectory(const Config& config, const uint8_t unit, const uint32_t seq, const uint8_t pages,
                      const std::vector<uint8_t>& map, const bool goodCrc = true, const uint32_t magic = 0x45454253,
                      const uint8_t version = 1)
    {
        uint8_t* p = config.region + unit * config.unitSize;
        p[0] = static_cast<uint8_t>(magic);
        p[1] = static_cast<uint8_t>(magic >> 8);
        p[2] = static_cast<uint8_t>(magic >> 16);
        p[3] = static_cast<uint8_t>(magic >> 24);
        p[4] = version;
        p[5] = pages;
        p[6] = 0xFF;
        p[7] = 0xFF;
        p[8] = static_cast<uint8_t>(seq);
        p[9] = static_cast<uint8_t>(seq >> 8);
        p[10] = static_cast<uint8_t>(seq >> 16);
        p[11] = static_cast<uint8_t>(seq >> 24);
        for (uint8_t i = 0; i < pages; i++)
        {
            p[12 + i] = map[i];
        }
        uint16_t crc = EepromPageStore::crc16(p, 12u + pages);
        if (!goodCrc)
        {
            crc ^= 0x0001;
        }
        p[12 + pages] = static_cast<uint8_t>(crc);
        p[13 + pages] = static_cast<uint8_t>(crc >> 8);
    }

    void putUnit(const Config& config, const uint8_t unit, const Content& data)
    {
        memcpy(config.region + unit * config.unitSize, data.data(), config.unitSize);
    }

    unsigned int writeCalls()
    {
        return static_cast<unsigned int>(iap_calls[I_ERASE] + iap_calls[I_ERASE_PAGE] + iap_calls[I_RAM2FLASH]);
    }

} // namespace

TEST_CASE("EepromPageStore: CRC-16 like PropertiesSYSTEMB::crc16", "[EEPROM][PageStore]")
{
    const uint8_t check[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    REQUIRE(EepromPageStore::crc16(check, sizeof(check)) == 0xE5CC); // CRC-16/AUG-CCITT, start 0x1D0F
    REQUIRE(EepromPageStore::crc16(check, 0) == 0x1D0F);
}

TEST_CASE("EepromPageStore: configuration", "[EEPROM][PageStore]")
{
    initFlash();

    SECTION("valid sizes")
    {
        REQUIRE(makeStore(RpBcu2)->begin(1024, RpLegacyOffset));
        REQUIRE(makeStore(RpMask0701)->begin(4096, RpLegacyOffset));
        REQUIRE(makeStore(RpMask0701)->begin(0));
        auto store = makeStore(RpTwoPages);
        REQUIRE(store->begin(0));
        REQUIRE(store->logicalPages() == 2);
    }

    SECTION("invalid configurations fail")
    {
        // L + 1 + 2 units needed: two logical pages in four units is too small
        EepromPageStore tooSmall(rpRegion(), RpUnits - 1, FLASH_SECTOR_SIZE, 2 * FLASH_SECTOR_SIZE, pageBuffer);
        REQUIRE_FALSE(tooSmall.begin(0));
        REQUIRE(tooSmall.isFailed());
        EepromPageStore badUnit(rpRegion(), RpUnits, 512, 1024, pageBuffer);
        REQUIRE_FALSE(badUnit.begin(0));
        EepromPageStore misaligned(rpRegion() + FLASH_PAGE_SIZE, RpUnits - 1, FLASH_SECTOR_SIZE, 1024, pageBuffer);
        REQUIRE_FALSE(misaligned.begin(0));
        EepromPageStore oddBuffer(rpRegion(), RpUnits, FLASH_SECTOR_SIZE, 1024, pageBuffer + 1);
        REQUIRE_FALSE(oddBuffer.begin(0));
        EepromPageStore tooLarge(FLASH_BASE_ADDRESS, 20, FLASH_SECTOR_SIZE, 17 * FLASH_SECTOR_SIZE, pageBuffer);
        REQUIRE_FALSE(tooLarge.begin(0));
        // a legacy copy smaller than the logical size, or not a divisor of the sector
        REQUIRE_FALSE(makeStore(RpBcu2)->begin(256, RpLegacyOffset));
        REQUIRE_FALSE(makeStore(RpBcu2)->begin(768, RpLegacyOffset));
        REQUIRE_FALSE(makeStore(RpBcu2)->begin(1000, RpLegacyOffset));
        // BCU1 with the legacy format: every unit of 256 bytes holds the last byte of a legacy copy
        auto bcu1 = makeStore(Bcu1);
        REQUIRE_FALSE(bcu1->begin(256));
        REQUIRE(bcu1->isFailed());
        // a write after a failed begin
        uint8_t value = 1;
        REQUIRE_FALSE(tooSmall.write(0, &value, 1));
    }

    SECTION("the legacy sector has to lie in the region")
    {
        REQUIRE_FALSE(makeStore(RpBcu2)->begin(1024, RpUnits * FLASH_SECTOR_SIZE));
        REQUIRE_FALSE(makeStore(RpBcu2)->begin(1024, RpLegacyOffset + 256));
        REQUIRE_FALSE(makeStore(RpBcu2)->begin(1024, 100));
    }

    SECTION("L + 1 + 2 units: four sectors are the least")
    {
        EepromPageStore three(rpRegion() + FLASH_SECTOR_SIZE, 3, FLASH_SECTOR_SIZE, 3072, pageBuffer);
        REQUIRE_FALSE(three.begin(0));
        EepromPageStore four(rpRegion(), 4, FLASH_SECTOR_SIZE, 3072, pageBuffer);
        REQUIRE(four.begin(0));
    }
    finish();
}

TEST_CASE("EepromPageStore: scan of the directories", "[EEPROM][PageStore]")
{
    const Config& config = RpTwoPages;
    const uint32_t unit = config.unitSize;
    const Content data3 = pattern(3, unit);
    const Content data4 = pattern(4, unit);
    initFlash();
    const unsigned int calls = writeCalls();

    SECTION("empty flash reads 0 without flash access")
    {
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(store->sequence() == 0);
        REQUIRE(store->directoryUnit() == EepromPageStore::NoUnit);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
        REQUIRE(store->readByte(config.size - 1) == 0);
        REQUIRE(*store->bytePointer(0) == 0);
        REQUIRE(store->bytePointer(config.size) == nullptr);
        REQUIRE(store->readByte(config.size) == 0);
        uint8_t byte = 0xAA;
        REQUIRE_FALSE(store->read(config.size - 4, &byte, 5));
        REQUIRE(byte == 0xAA);
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(writeCalls() == calls);
    }

    SECTION("valid directory")
    {
        putUnit(config, 1, data4);
        putUnit(config, 3, data3);
        putDirectory(config, 2, 5, 2, {0xFF, 3});
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(store->sequence() == 5);
        REQUIRE(store->directoryUnit() == 2);
        REQUIRE(store->unitOfPage(0) == EepromPageStore::NoUnit);
        REQUIRE(store->unitOfPage(1) == 3);
        REQUIRE(store->unitOfPage(2) == EepromPageStore::NoUnit);
        Content expected(config.size, 0);
        memcpy(expected.data() + unit, data3.data(), unit);
        REQUIRE(readAll(*store, config.size) == expected);
        REQUIRE(store->bytePointer(unit + 10) == config.region + 3 * unit + 10);
        REQUIRE(store->readByte(2 * unit - 1) == data3[unit - 1]);
        REQUIRE(writeCalls() == calls);
    }

    SECTION("invalid directories are ignored")
    {
        putUnit(config, 3, data3);
        SECTION("wrong CRC")
        {
            putDirectory(config, 2, 5, 2, {3, 0xFF}, false);
        }
        SECTION("wrong number of logical pages")
        {
            putDirectory(config, 2, 5, 1, {3});
        }
        SECTION("wrong magic")
        {
            putDirectory(config, 2, 5, 2, {3, 0xFF}, true, 0x45454254);
        }
        SECTION("wrong version")
        {
            putDirectory(config, 2, 5, 2, {3, 0xFF}, true, EepromPageStore::Magic, 2);
        }
        SECTION("invalid sequence number")
        {
            putDirectory(config, 2, 0xFFFFFFFF, 2, {3, 0xFF});
        }
        SECTION("double map entry")
        {
            putDirectory(config, 2, 5, 2, {3, 3});
        }
        SECTION("map entry behind the region")
        {
            putDirectory(config, 2, 5, 2, {3, config.units});
        }
        SECTION("map entry on the directory itself")
        {
            putDirectory(config, 2, 5, 2, {3, 2});
        }
        auto store = makeStore(config);
        REQUIRE(store->begin(0));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
    }

    SECTION("the valid directory with the higher sequence number is current")
    {
        putUnit(config, 3, data3);
        putUnit(config, 4, data4);
        SECTION("higher one in the lower unit")
        {
            putDirectory(config, 0, 8, 2, {3, 0xFF});
            putDirectory(config, 1, 7, 2, {4, 0xFF});
            putDirectory(config, 2, 9, 2, {4, 0xFF}, false); // higher, but invalid
            auto store = makeStore(config);
            REQUIRE(store->begin(0));
            REQUIRE(store->sequence() == 8);
            REQUIRE(store->readByte(0) == data3[0]);
        }
        SECTION("higher one in the higher unit")
        {
            putDirectory(config, 0, 7, 2, {3, 0xFF});
            putDirectory(config, 1, 8, 2, {4, 0xFF});
            auto store = makeStore(config);
            REQUIRE(store->begin(0));
            REQUIRE(store->sequence() == 8);
            REQUIRE(store->directoryUnit() == 1);
            REQUIRE(store->readByte(0) == data4[0]);
        }
    }
    finish();
}

namespace
{
    // Power on (again) and start a new store object on the same flash
    std::unique_ptr<EepromPageStore> restart(const Config& config)
    {
        IAP_Emu_PowerOn();
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
        return store;
    }

    bool samePage(const Content& a, const Content& b, const uint32_t page, const uint32_t unitSize)
    {
        const uint32_t from = page * unitSize;
        uint32_t to = from + unitSize;
        if (to > a.size())
        {
            to = static_cast<uint32_t>(a.size());
        }
        return memcmp(a.data() + from, b.data() + from, to - from) == 0;
    }

    // Write the bytes of one logical page of content into the store
    void writePage(EepromPageStore& store, const Content& content, const uint32_t page, const uint32_t unitSize)
    {
        const uint32_t from = page * unitSize;
        uint32_t length = unitSize;
        if (from + length > content.size())
        {
            length = static_cast<uint32_t>(content.size()) - from;
        }
        REQUIRE(store.write(from, content.data() + from, length));
    }

    // Highest erase count of the flash pages of the region
    unsigned int maxEraseCount(const Config& config)
    {
        const unsigned int first = iapPageOfAddress(config.region);
        const unsigned int pages = config.units * config.unitSize / FLASH_PAGE_SIZE;
        unsigned int max = 0;
        for (unsigned int page = first; page < first + pages; page++)
        {
            if (IAP_Emu_GetEraseCount(page) > max)
            {
                max = IAP_Emu_GetEraseCount(page);
            }
        }
        return max;
    }

    // The smallest erase count of a unit
    unsigned int minUnitEraseCount(const Config& config)
    {
        const unsigned int first = iapPageOfAddress(config.region);
        const unsigned int pagesPerUnit = config.unitSize / FLASH_PAGE_SIZE;
        unsigned int min = IAP_Emu_GetEraseCount(first);
        for (uint8_t unit = 1; unit < config.units; unit++)
        {
            const unsigned int count = IAP_Emu_GetEraseCount(first + unit * pagesPerUnit);
            if (count < min)
            {
                min = count;
            }
        }
        return min;
    }
} // namespace

TEST_CASE("EepromPageStore: write, read and commit", "[EEPROM][PageStore]")
{
    const Config& config = RpTwoPages;
    const uint32_t unit = config.unitSize;
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));

    SECTION("write over a page border, commit and restart")
    {
        const Content data = pattern(1, 10);
        REQUIRE(store->write(unit - 6, data.data(), 10));
        REQUIRE(store->isDirty());
        REQUIRE(store->sequence() == 1); // page 0 was committed when page 1 was loaded
        Content read(10);
        REQUIRE(store->read(unit - 6, read.data(), 10));
        REQUIRE(read == data);
        REQUIRE(store->flush());
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(store->sequence() == 2);

        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(store->read(unit - 6, read.data(), 10));
        REQUIRE(read == data);
        REQUIRE(store->readByte(unit - 7) == 0);
        REQUIRE(store->readByte(unit + 4) == 0);
    }

    SECTION("whole memory, fill and change of the page")
    {
        Content expected = pattern(2, config.size);
        REQUIRE(store->write(0, expected.data(), config.size));
        REQUIRE(store->fill(unit - 300, 0xA5, 600)); // pages 0 and 1
        memset(expected.data() + unit - 300, 0xA5, 600);
        REQUIRE(readAll(*store, config.size) == expected);
        REQUIRE(store->flush());
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == expected);
        REQUIRE_FALSE(store->write(config.size - 4, expected.data(), 5));
        REQUIRE_FALSE(store->fill(config.size, 0, 1));
    }

    SECTION("a write to another page commits the RAM page first")
    {
        uint8_t value = 0x11;
        REQUIRE(store->write(10, &value, 1));
        REQUIRE(store->state() == EepromPageStore::State::Dirty);
        REQUIRE(store->sequence() == 0);
        value = 0x22;
        REQUIRE(store->write(unit + 188, &value, 1));
        REQUIRE(store->sequence() == 1);
        REQUIRE(store->unitOfPage(0) != EepromPageStore::NoUnit);
        REQUIRE(store->unitOfPage(1) == EepromPageStore::NoUnit);
        REQUIRE(store->readByte(10) == 0x11);
        REQUIRE(store->bytePointer(10) == config.region + store->unitOfPage(0) * unit + 10);
        REQUIRE(store->bytePointer(unit + 188) == pageBuffer + 188);
        REQUIRE(store->readByte(unit + 188) == 0x22);
    }

    SECTION("write and fill report a change, unchanged bytes start no commit")
    {
        const uint32_t length = unit + 44; // pages 0 and 1
        const Content data = pattern(3, length);
        bool changed = false;
        REQUIRE(store->write(0, data.data(), length, &changed));
        REQUIRE(changed);
        REQUIRE(store->flush());
        const uint32_t sequence = store->sequence();
        const unsigned int calls = writeCalls();

        REQUIRE(store->write(unit, data.data() + unit, 44, &changed)); // the page in RAM, same bytes
        REQUIRE_FALSE(changed);
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(store->write(0, data.data(), length, &changed)); // also when it loads the other page
        REQUIRE_FALSE(changed);
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(store->fill(5, data[5], 1, &changed));
        REQUIRE_FALSE(changed);
        REQUIRE(store->flush());
        REQUIRE(store->sequence() == sequence);
        REQUIRE(writeCalls() == calls);

        REQUIRE(store->fill(4, 0xA5, 3, &changed));
        REQUIRE(changed);
        REQUIRE(store->state() == EepromPageStore::State::Dirty);
        uint8_t value = 0x5A;
        REQUIRE(store->write(unit + 188, &value, 1, &changed)); // a new page, commits page 0 first
        REQUIRE(changed);
        REQUIRE(store->sequence() == sequence + 1);
        changed = true;
        REQUIRE_FALSE(store->write(config.size, &value, 1, &changed)); // outside of the logical memory
        REQUIRE_FALSE(changed);
    }

    SECTION("one IAP write per loop()")
    {
        uint8_t value = 0x33;
        REQUIRE(store->write(5, &value, 1));
        store->loop(); // nothing without startCommit()
        REQUIRE(store->state() == EepromPageStore::State::Dirty);
        REQUIRE(store->startCommit());
        const EepromPageStore::State steps[] = {EepromPageStore::State::ProgData, EepromPageStore::State::EraseDir,
                                                EepromPageStore::State::ProgDir, EepromPageStore::State::Idle};
        for (const auto next: steps)
        {
            const unsigned int calls = writeCalls();
            REQUIRE(store->isBusy());
            store->loop();
            REQUIRE(writeCalls() == calls + 1);
            REQUIRE(store->state() == next);
        }
        REQUIRE(store->sequence() == 1);
        REQUIRE(store->directoryUnit() == 1); // ring starts with unit 0 for the data
        REQUIRE(store->unitOfPage(0) == 0);
        const unsigned int calls = writeCalls();
        store->loop();
        REQUIRE(store->startCommit());
        REQUIRE(store->flush());
        REQUIRE(writeCalls() == calls);
    }

    SECTION("a write during the commit repeats it (redirty)")
    {
        for (unsigned int stepsBefore = 0; stepsBefore < 4; stepsBefore++)
        {
            initFlash();
            store = makeStore(config);
            REQUIRE(store->begin(0));
            uint8_t value = 0x44;
            REQUIRE(store->write(100, &value, 1));
            REQUIRE(store->startCommit());
            for (unsigned int i = 0; i < stepsBefore; i++)
            {
                store->loop();
            }
            value = 0x55;
            REQUIRE(store->write(101, &value, 1));
            REQUIRE(store->readByte(101) == 0x55); // the RAM page stays valid during the commit
            // A commit with one retry per phase ends after at most 8 steps, the bound ends a loop that stays busy
            for (unsigned int step = 0; store->isBusy() && step < 10; step++)
            {
                store->loop();
            }
            REQUIRE(store->state() == EepromPageStore::State::Dirty);
            REQUIRE(store->sequence() == 1);
            REQUIRE(store->flush());
            REQUIRE(store->sequence() == 2);
            store = restart(config);
            REQUIRE(store->readByte(100) == 0x44);
            REQUIRE(store->readByte(101) == 0x55);
            CHECK(IAP_Emu_GetProgramOnDirty() == 0);
        }
    }

    SECTION("the old units of a page become free, the free units are used in a ring")
    {
        uint8_t value = 0;
        for (unsigned int commit = 0; commit < 20; commit++)
        {
            value++;
            REQUIRE(store->write(0, &value, 1));
            REQUIRE(store->flush());
            // two units per commit, ring over all units (only page 0 is used)
            REQUIRE(store->unitOfPage(0) == (2 * commit) % config.units);
            REQUIRE(store->directoryUnit() == (2 * commit + 1) % config.units);
        }
        store = restart(config);
        REQUIRE(store->readByte(0) == 20);
        REQUIRE(store->sequence() == 20);
    }
    finish();
}

TEST_CASE("EepromPageStore: a restart starts again like the first begin()", "[EEPROM][PageStore]")
{
    const Config& config = RpMask0701;
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
    const Content saved = pattern(4, config.size);
    REQUIRE(store->write(0, saved.data(), config.size));
    REQUIRE(store->flush());
    const uint32_t sequence = store->sequence();
    const uint8_t directory = store->directoryUnit();

    SECTION("a changed RAM page is discarded")
    {
        uint8_t value = static_cast<uint8_t>(saved[700] ^ 0xFF);
        REQUIRE(store->write(700, &value, 1));
        REQUIRE(store->isDirty());
        const unsigned int calls = writeCalls();
        store = restart(config);
        REQUIRE(writeCalls() == calls); // no flash step with a directory
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(store->sequence() == sequence);
        REQUIRE(store->directoryUnit() == directory);
        REQUIRE(readAll(*store, config.size) == saved);
    }

    SECTION("a running commit is discarded, the next commit works")
    {
        for (unsigned int stepsBefore = 1; stepsBefore < 4; stepsBefore++)
        {
            INFO("steps before " << stepsBefore);
            uint8_t value = static_cast<uint8_t>(stepsBefore);
            REQUIRE(store->write(300, &value, 1));
            REQUIRE(store->startCommit());
            for (unsigned int i = 0; i < stepsBefore; i++)
            {
                store->loop();
            }
            REQUIRE(store->isBusy());
            store = restart(config);
            REQUIRE_FALSE(store->isBusy());
            REQUIRE(store->sequence() == sequence);
            REQUIRE(readAll(*store, config.size) == saved);
        }
        Content changed = saved;
        changed[300] = 0x42;
        REQUIRE(store->write(300, &changed[300], 1));
        REQUIRE(store->flush());
        REQUIRE(store->sequence() == sequence + 1);
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == changed);
    }

    SECTION("State::Fail is left, the flash content stays")
    {
        iap_fail_all = true;
        uint8_t value = static_cast<uint8_t>(saved[5] ^ 0xFF);
        REQUIRE(store->write(5, &value, 1));
        REQUIRE_FALSE(store->flush());
        REQUIRE(store->isFailed());
        iap_fail_all = false;
        store = restart(config);
        REQUIRE(store->state() == EepromPageStore::State::Idle);
        REQUIRE(readAll(*store, config.size) == saved);
        REQUIRE(store->write(5, &value, 1));
        REQUIRE(store->flush());
        REQUIRE(store->readByte(5) == value);
    }

    SECTION("the new store takes over the directory of the old one")
    {
        auto other = restart(config);
        REQUIRE(other->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(other->sequence() == store->sequence());
        REQUIRE(other->directoryUnit() == store->directoryUnit());
        for (uint8_t page = 0; page < store->logicalPages(); page++)
        {
            REQUIRE(other->unitOfPage(page) == store->unitOfPage(page));
        }
    }
    iap_fail_all = false;
    finish();
}

namespace
{
    // Fill all logical pages, then rotate the ring by some more commits
    Content prepareHistory(EepromPageStore& store, const Config& config, const int history, const uint32_t seed)
    {
        const uint32_t pages = (config.size + config.unitSize - 1) / config.unitSize;
        Content content(config.size, 0);
        if (history < 0)
        {
            return content; // the first commit on an empty flash
        }
        content = pattern(seed, config.size);
        REQUIRE(store.write(0, content.data(), config.size));
        REQUIRE(store.flush());
        for (int i = 0; i < history; i++)
        {
            const uint32_t page = static_cast<uint32_t>(i) % pages;
            const Content next = pattern(seed + 100 + i, config.size);
            const uint32_t from = page * config.unitSize;
            uint32_t length = config.unitSize;
            if (from + length > config.size)
            {
                length = config.size - from;
            }
            memcpy(content.data() + from, next.data() + from, length);
            REQUIRE(store.write(from, content.data() + from, length));
            REQUIRE(store.flush());
        }
        return content;
    }

    // Cut the power in every IAP step of a commit, with every cut mode, and check each logical page afterwards
    void cutMatrix(const Config& config, const int maxHistory)
    {
        const uint32_t pages = (config.size + config.unitSize - 1) / config.unitSize;
        const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
        const uint32_t targets[] = {0, pages - 1};
        unsigned int cases = 0;
        unsigned int oldContent = 0;
        unsigned int newContent = 0;

        for (int history = -1; history <= maxHistory; history++)
        {
            for (const uint32_t target: targets)
            {
                for (unsigned int step = 1; step <= 4; step++)
                {
                    for (const auto mode: modes)
                    {
                        initFlash();
                        auto store = makeStore(config);
                        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
                        const Content before = prepareHistory(*store, config, history, 7 + step);
                        Content after = before;
                        const Content change = pattern(500 + history + step, config.size);
                        const uint32_t from = target * config.unitSize;
                        uint32_t length = config.unitSize;
                        if (from + length > config.size)
                        {
                            length = config.size - from;
                        }
                        memcpy(after.data() + from, change.data() + from, length);
                        writePage(*store, after, target, config.unitSize);

                        IAP_Emu_PowerCutAfter(step, mode);
                        store->flush();
                        REQUIRE(IAP_Emu_PowerCutOccurred());

                        store = restart(config);
                        const Content now = readAll(*store, config.size);
                        for (uint32_t page = 0; page < pages; page++)
                        {
                            INFO("history " << history << " target " << target << " step " << step << " mode " << mode
                                            << " page " << page);
                            if (page == target)
                            {
                                const bool isOld = samePage(now, before, page, config.unitSize);
                                const bool isNew = samePage(now, after, page, config.unitSize);
                                REQUIRE((isOld || isNew));
                                oldContent += isOld && !isNew;
                                newContent += isNew && !isOld;
                            }
                            else
                            {
                                REQUIRE(samePage(now, before, page, config.unitSize));
                            }
                        }

                        // further commits work, also across a restart
                        Content further = now;
                        const Content next = pattern(900 + step, config.size);
                        uint32_t firstLength = config.unitSize;
                        if (firstLength > config.size)
                        {
                            firstLength = config.size;
                        }
                        memcpy(further.data(), next.data(), firstLength);
                        memcpy(further.data() + config.size - 1, next.data() + config.size - 1, 1);
                        REQUIRE(store->write(0, further.data(), firstLength));
                        REQUIRE(store->write(config.size - 1, further.data() + config.size - 1, 1));
                        REQUIRE(store->flush());
                        REQUIRE(readAll(*store, config.size) == further);
                        store = restart(config);
                        REQUIRE(readAll(*store, config.size) == further);
                        REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);
                        cases++;
                    }
                }
            }
        }
        printf("EepromPageStore cut matrix N=%u E=%u size=%u: %u cases, old %u, new %u\n", config.units,
               config.unitSize, config.size, cases, oldContent, newContent);
    }
} // namespace

TEST_CASE("EepromPageStore: power cut in every step of a commit", "[EEPROM][PageStore][PowerCut]")
{
    SECTION("BCU2, 1024 bytes")
    {
        cutMatrix(Bcu2, 13);
    }
    SECTION("MASK0701/SYSTEMB, 3072 bytes")
    {
        cutMatrix(Mask0701, 5);
    }
    SECTION("sector erase, E = 4096")
    {
        cutMatrix(Sector4k, 3);
    }
    finish();
}

TEST_CASE("EepromPageStore: wear over 1000 commits of one page", "[EEPROM][PageStore][Wear]")
{
    const Config* configs[] = {&Bcu2, &Mask0701};

    for (const Config* config: configs)
    {
        initFlash();
        auto store = makeStore(*config);
        REQUIRE(store->begin(0));
        const Content content = pattern(1, config->size);
        REQUIRE(store->write(0, content.data(), config->size));
        REQUIRE(store->flush());
        IAP_Emu_ResetEraseCounts();

        constexpr unsigned int commits = 1000;
        for (unsigned int i = 0; i < commits; i++)
        {
            const uint8_t value = static_cast<uint8_t>(i);
            REQUIRE(store->write(17, &value, 1));
            REQUIRE(store->flush());
        }
        const uint32_t pages = (config->size + config->unitSize - 1) / config->unitSize;
        // a commit erases a data unit and a directory unit, spread over the N - L units that are not static
        const unsigned int bound = 2 * commits / (config->units - pages);
        const unsigned int measured = maxEraseCount(*config);
        printf("EepromPageStore wear N=%u L=%u: %u commits, max %u erases per unit, bound %u\n", config->units, pages,
               commits, measured, bound);
        REQUIRE(measured <= bound + bound / 20);
        store = restart(*config);
        REQUIRE(store->sequence() == commits + pages); // one commit per page for the start content
        REQUIRE(store->readByte(17) == static_cast<uint8_t>(commits - 1));
        REQUIRE(store->readByte(18) == content[18]);
        CHECK(IAP_Emu_GetProgramOnDirty() == 0);
    }
    finish();
}

TEST_CASE("EepromPageStore: sector erase with E = 4096", "[EEPROM][PageStore]")
{
    const Config& config = Sector4k;
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(0));
    REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
    REQUIRE(store->logicalPages() == 1);

    const Content content = pattern(4, config.size);
    const int sectorErases = iap_calls[I_ERASE];
    const int pageErases = iap_calls[I_ERASE_PAGE];
    REQUIRE(store->write(0, content.data(), config.size));
    REQUIRE(store->flush());
    REQUIRE(iap_calls[I_ERASE] == sectorErases + 2);
    REQUIRE(iap_calls[I_ERASE_PAGE] == pageErases);
    REQUIRE(IAP_Emu_GetEraseCount(iapPageOfAddress(config.region)) == 1);
    REQUIRE(IAP_Emu_GetEraseCount(iapPageOfAddress(config.region) + 15) == 1);

    store = restart(config);
    REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
    REQUIRE(readAll(*store, config.size) == content);
    finish();
}

TEST_CASE("EepromPageStore: the erase fails in both tries", "[EEPROM][PageStore]")
{
    const Config& config = RpTwoPages;
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(0));
    const Content content = pattern(5, config.size);

    SECTION("first commit")
    {
        iap_fail_all = true;
        const int erases = iap_calls[I_ERASE];
        const int programs = iap_calls[I_RAM2FLASH];
        REQUIRE(store->write(0, content.data(), 10));
        REQUIRE_FALSE(store->flush());
        REQUIRE(store->isFailed());
        REQUIRE(iap_calls[I_ERASE] == erases + 2); // one retry with the next free unit
        REQUIRE(iap_calls[I_RAM2FLASH] == programs);
        REQUIRE_FALSE(store->startCommit());
        REQUIRE_FALSE(store->write(0, content.data(), 1));
        iap_fail_all = false;
        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
    }

    SECTION("later commit keeps the old content")
    {
        REQUIRE(store->write(0, content.data(), config.size));
        REQUIRE(store->flush());
        iap_fail_all = true;
        const uint8_t value = 0;
        REQUIRE(store->write(3, &value, 1));
        REQUIRE_FALSE(store->flush());
        REQUIRE_FALSE(store->write(config.unitSize + 188, &value, 1)); // a needed flush fails
        iap_fail_all = false;
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == content);
    }
    iap_fail_all = false;
    finish();
}

namespace
{
    // Legacy image as UserEeprom::writeUserEeprom() writes it: writes copies, the last one is valid
    template<class Eeprom>
    Content writeLegacy(const unsigned int copies, const uint32_t seed)
    {
        Eeprom legacy;
        const uint32_t size = legacy.size();
        for (unsigned int copy = 0; copy < copies; copy++)
        {
            const Content content = pattern(seed + copy, size);
            memcpy(legacy.userEepromData, content.data(), size);
            legacy.modified(true);
            legacy.writeUserEeprom();
        }
        REQUIRE(legacy.userEepromData[size - 1] == 0); // the legacy marker byte is content
        return Content(legacy.userEepromData, legacy.userEepromData + size);
    }

    struct MigrationCase
    {
        const char* name;
        const Config* config;
        unsigned int validCopy; //!< copy that the legacy format reads
        uint8_t dirUnit;        //!< unit of D(1)
        int erases;             //!< page erases of the migration
        Content (*legacy)(unsigned int copies, uint32_t seed);
    };

    const MigrationCase migrationCases[] = {
            {"BCU2 copy 0", &Bcu2, 0, 4, 0, writeLegacy<UserEepromBCU2>},
            {"BCU2 copy 1", &Bcu2, 1, 8, 0, writeLegacy<UserEepromBCU2>},
            {"BCU2 copy 3 (last)", &Bcu2, 3, 0, 1, writeLegacy<UserEepromBCU2>},
            {"MASK0701 copy 0", &Mask0701, 0, 12, 0, writeLegacy<UserEepromMASK0701>},
            {"SYSTEMB copy 0", &Mask0701, 0, 12, 0, writeLegacy<UserEepromSYSTEMB>},
    };

    // Content after the migration: the same, also after a restart; commits work afterwards
    void checkAfterMigration(std::unique_ptr<EepromPageStore>& store, const Config& config, const Content& legacy)
    {
        REQUIRE(readAll(*store, config.size) == legacy);
        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(readAll(*store, config.size) == legacy);

        Content changed = legacy;
        changed[1] ^= 0xFF;
        REQUIRE(store->write(1, changed.data() + 1, 1));
        REQUIRE(store->flush());
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == changed);
        REQUIRE(store->readByte(config.size - 1) == 0); // the new format does not touch the last byte
    }
} // namespace

TEST_CASE("EepromPageStore: migration of the legacy format", "[EEPROM][PageStore][Migration]")
{
    for (const auto& test: migrationCases)
    {
        INFO(test.name);
        const Config& config = *test.config;
        initFlash();
        const Content legacy = test.legacy(test.validCopy + 1, 11);
        const int erases = iap_calls[I_ERASE_PAGE] + iap_calls[I_ERASE];
        const int programs = iap_calls[I_RAM2FLASH];

        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Migrated);
        REQUIRE(store->sequence() == 1);
        REQUIRE(store->directoryUnit() == test.dirUnit);
        REQUIRE(iap_calls[I_ERASE_PAGE] + iap_calls[I_ERASE] == erases + test.erases);
        REQUIRE(iap_calls[I_RAM2FLASH] == programs + 1);
        const uint32_t unitsPerCopy = config.legacyCopySize / config.unitSize;
        for (uint8_t page = 0; page < store->logicalPages(); page++)
        {
            REQUIRE(store->unitOfPage(page) == test.validCopy * unitsPerCopy + page);
        }
        checkAfterMigration(store, config, legacy);
        CHECK(IAP_Emu_GetProgramOnDirty() == 0);
    }
    finish();
}

TEST_CASE("EepromPageStore: power cut in every step of the migration", "[EEPROM][PageStore][Migration][PowerCut]")
{
    const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
    unsigned int cases = 0;

    for (const auto& test: migrationCases)
    {
        const Config& config = *test.config;
        const unsigned int steps = static_cast<unsigned int>(test.erases) + 1;
        for (unsigned int step = 1; step <= steps; step++)
        {
            for (const auto mode: modes)
            {
                INFO(test.name << " step " << step << " mode " << mode);
                initFlash();
                const Content legacy = test.legacy(test.validCopy + 1, 21);

                IAP_Emu_PowerCutAfter(step, mode);
                auto store = makeStore(config);
                store->begin(config.legacyCopySize, config.legacyOffset);
                REQUIRE(IAP_Emu_PowerCutOccurred());

                store = restart(config);
                const bool again = store->startKind() == EepromPageStore::StartKind::Migrated;
                const bool done = store->startKind() == EepromPageStore::StartKind::Directory;
                REQUIRE((again || done));
                checkAfterMigration(store, config, legacy);
                REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);
                cases++;
            }
        }
    }
    printf("EepromPageStore migration cuts: %u cases\n", cases);
    finish();
}

TEST_CASE("EepromPageStore: failed migration", "[EEPROM][PageStore][Migration]")
{
    const Config& config = Bcu2;
    initFlash();
    const Content legacy = writeLegacy<UserEepromBCU2>(4, 31); // copy 3, the migration has to erase

    IAP_Emu_SetPageEraseSupported(false);
    auto store = makeStore(config);
    REQUIRE_FALSE(store->begin(config.legacyCopySize, config.legacyOffset));
    REQUIRE(store->isFailed());
    REQUIRE(store->startKind() == EepromPageStore::StartKind::Migrated);
    REQUIRE(readAll(*store, config.size) == legacy); // still readable

    IAP_Emu_SetPageEraseSupported(true);
    store = restart(config);
    REQUIRE(store->startKind() == EepromPageStore::StartKind::Migrated);
    checkAfterMigration(store, config, legacy);
    finish();
}

namespace
{
    // Run one commit step by step. The erase of step i fails if failAt[i - 1] is set (no page erase for that step).
    // A power cut with mode hits step cutAt (0: none).
    void stepCommit(EepromPageStore& store, const std::vector<bool>& failAt, const unsigned int cutAt,
                    const IAP_Emu_CutMode mode)
    {
        REQUIRE(store.startCommit());
        unsigned int step = 0;
        while (store.isBusy() && step < 10)
        {
            step++;
            IAP_Emu_SetPageEraseSupported(step > failAt.size() || !failAt[step - 1]);
            if (step == cutAt)
            {
                IAP_Emu_PowerCutAfter(1, mode);
            }
            store.loop();
            IAP_Emu_SetPageEraseSupported(true);
        }
    }

    // First commit of BCU2 on an empty flash: with the retries of the data and the directory phase the store
    // would reach unit 3, which holds the last byte of legacy copy 0
    const std::vector<bool> retriesBothPhases = {true, false, false, true, false, false};
} // namespace

TEST_CASE("EepromPageStore: no legacy marker unit before the first directory", "[EEPROM][PageStore][Migration]")
{
    const Config& config = Bcu2;
    const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
    const Content page = pattern(41, config.unitSize);

    for (const auto mode: modes)
    {
        INFO("mode " << mode);
        initFlash();
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
        REQUIRE(store->write(0, page.data(), config.unitSize));
        stepCommit(*store, retriesBothPhases, 6, mode); // cut while D(1) is programmed
        REQUIRE(IAP_Emu_PowerCutOccurred());

        store = restart(config);
        REQUIRE(store->startKind() != EepromPageStore::StartKind::Migrated);
        const Content now = readAll(*store, config.size);
        const bool isOld = samePage(now, Content(config.size, 0), 0, config.unitSize);
        Content after(config.size, 0);
        memcpy(after.data(), page.data(), config.unitSize);
        const bool isNew = samePage(now, after, 0, config.unitSize);
        REQUIRE((isOld || isNew));
        REQUIRE(Content(now.begin() + config.unitSize, now.end()) == Content(config.size - config.unitSize, 0));
        CHECK(IAP_Emu_GetProgramOnDirty() == 0);
    }
    finish();
}

namespace
{
    // A defect bit in the reserved field of every erased unit: a directory programmed there differs from its RAM
    // image. Programming onto that byte is the simulated defect and is counted as program on dirty.
    void injectDefect(const Config& config)
    {
        for (uint8_t unit = 0; unit < config.units; unit++)
        {
            const uint8_t* p = config.region + unit * config.unitSize;
            bool blank = true;
            for (uint32_t i = 0; i < config.unitSize; i++)
            {
                blank = blank && p[i] == 0xFF;
            }
            if (blank)
            {
                config.region[unit * config.unitSize + 6] = 0x7F;
            }
        }
    }
} // namespace

TEST_CASE("EepromPageStore: verification of D(1) fails", "[EEPROM][PageStore][Migration]")
{
    const Config& config = Bcu2;
    const Content page = pattern(43, config.unitSize);
    Content after(config.size, 0);
    memcpy(after.data(), page.data(), config.unitSize);
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
    REQUIRE(store->write(0, page.data(), config.unitSize));
    REQUIRE(store->startCommit());

    SECTION("the retry writes D(1) to another unit")
    {
        // A commit with one retry per phase reaches ProgDir after at most 6 steps, the bound ends the loop on Fail
        for (unsigned int step = 0; store->state() != EepromPageStore::State::ProgDir && step < 8; step++)
        {
            store->loop();
        }
        REQUIRE(store->state() == EepromPageStore::State::ProgDir);
        injectDefect(config);
        REQUIRE(store->flush());
        REQUIRE(store->sequence() == 1);
        REQUIRE(IAP_Emu_GetProgramOnDirty() == 1);
        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(readAll(*store, config.size) == after);
    }

    SECTION("after the retries of both phases: Fail, the restart reads the old content")
    {
        for (unsigned int step = 1; step <= 5; step++)
        {
            IAP_Emu_SetPageEraseSupported(!retriesBothPhases[step - 1]);
            store->loop();
            IAP_Emu_SetPageEraseSupported(true);
        }
        REQUIRE(store->state() == EepromPageStore::State::ProgDir);
        injectDefect(config);
        store->loop();
        REQUIRE(store->isFailed());
        REQUIRE(IAP_Emu_GetProgramOnDirty() == 1);
        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
    }
    IAP_Init_Flash(0xFF); // no finish(): the defect is a program onto a not erased byte
}

TEST_CASE("EepromPageStore: power cut in every step of the retry paths", "[EEPROM][PageStore][PowerCut]")
{
    const Config* configs[] = {&Bcu2, &Mask0701};
    const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
    // failed erase in no phase, the data phase, the directory phase and both (up to six IAP steps)
    const std::vector<std::vector<bool>> failures = {{}, {true}, {false, false, true}, {true, false, false, true}};
    const int histories[] = {-1, 0, 3}; // -1: first commit on an empty flash with the legacy format size
    unsigned int cases = 0;

    for (const Config* config: configs)
    {
        for (const int history: histories)
        {
            for (const auto& failAt: failures)
            {
                for (unsigned int cut = 1; cut <= 6; cut++)
                {
                    for (const auto mode: modes)
                    {
                        INFO("size " << config->size << " history " << history << " failures " << failAt.size()
                                     << " cut " << cut << " mode " << mode);
                        initFlash();
                        auto store = makeStore(*config);
                        REQUIRE(store->begin(config->legacyCopySize, config->legacyOffset));
                        const Content before = prepareHistory(*store, *config, history, 60 + cut);
                        Content after = before;
                        const Content change = pattern(700 + cut, config->size);
                        memcpy(after.data(), change.data(), config->unitSize);
                        writePage(*store, after, 0, config->unitSize);

                        stepCommit(*store, failAt, cut, mode);
                        if (!IAP_Emu_PowerCutOccurred())
                        {
                            IAP_Emu_PowerCutAfter(0, mode); // the path has fewer steps
                            continue;
                        }

                        store = restart(*config);
                        REQUIRE(store->startKind() != EepromPageStore::StartKind::Migrated);
                        const Content now = readAll(*store, config->size);
                        REQUIRE((samePage(now, before, 0, config->unitSize) ||
                                 samePage(now, after, 0, config->unitSize)));
                        REQUIRE(Content(now.begin() + config->unitSize, now.end()) ==
                                Content(before.begin() + config->unitSize, before.end()));

                        Content further = now;
                        further[config->size - 1] ^= 0x5A;
                        REQUIRE(store->write(config->size - 1, further.data() + config->size - 1, 1));
                        REQUIRE(store->flush());
                        store = restart(*config);
                        REQUIRE(readAll(*store, config->size) == further);
                        REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);
                        cases++;
                    }
                }
            }
        }
    }
    printf("EepromPageStore retry path cuts: %u cases\n", cases);
    finish();
}

// ---------------------------------------------------------------------------------------------------------------
// RP2350 layout, E = 4096: N = 5 sectors at the end of the flash, the last one is the legacy user EEPROM sector
// ---------------------------------------------------------------------------------------------------------------

namespace
{
    // The store erases sectors only and stays in its region: no page erase since the baseline (the page erase
    // of rp2350/iap.cpp is not power fail safe), nothing erased or changed outside of the region, all pages of a
    // sector were erased equally often (not after a power cut: it can hit a sector half way)
    void checkRpAccess(const Config& config, const int pageErasesBefore, const bool uniform = true)
    {
        CHECK(iap_calls[I_ERASE_PAGE] == pageErasesBefore);
        const unsigned int first = iapPageOfAddress(config.region);
        const unsigned int pagesPerUnit = config.unitSize / FLASH_PAGE_SIZE;
        const unsigned int regionPages = config.units * pagesPerUnit;
        bool outsideUntouched = true;
        bool sectorsUniform = true;
        for (unsigned int page = 0; page < FLASH_SIZE / FLASH_PAGE_SIZE; page++)
        {
            if (page < first || page >= first + regionPages)
            {
                outsideUntouched = outsideUntouched && IAP_Emu_GetEraseCount(page) == 0;
            }
            else if (uniform)
            {
                const unsigned int unitFirst = first + (page - first) / pagesPerUnit * pagesPerUnit;
                sectorsUniform = sectorsUniform && IAP_Emu_GetEraseCount(page) == IAP_Emu_GetEraseCount(unitFirst);
            }
        }
        for (const uint8_t* p = FLASH_BASE_ADDRESS; p < config.region; p++)
        {
            outsideUntouched = outsideUntouched && *p == 0xFF;
        }
        REQUIRE(outsideUntouched);
        REQUIRE(sectorsUniform);
    }

    // Fill the units in front of the legacy sector with the leftovers of an old firmware: the migration has to erase
    void dirtyFreeUnits(const Config& config)
    {
        for (uint8_t unit = 0; unit < config.units - 1; unit++)
        {
            memset(config.region + unit * config.unitSize, 0xA5 ^ unit, config.unitSize);
        }
    }

    struct RpMigrationCase
    {
        const char* name;
        const Config* config;
        unsigned int validCopy; //!< copy that the legacy format reads
        uint8_t dataUnit;       //!< unit of the logical page after the migration
        uint8_t dirUnit;        //!< unit of D(1)
        int programs;           //!< program steps of the migration
        Content (*legacy)(unsigned int copies, uint32_t seed);
    };

    // BCU2: the copy moves into the data unit 0, D(1) goes to unit 1. MASK0701/SYSTEMB: the copy is unit 4 (the
    // legacy sector) and stays, D(1) goes to unit 0.
    const RpMigrationCase rpMigrationCases[] = {
            {"BCU2 copy 0", &RpBcu2, 0, 0, 1, 2, writeLegacy<UserEepromBCU2>},
            {"BCU2 copy 1", &RpBcu2, 1, 0, 1, 2, writeLegacy<UserEepromBCU2>},
            {"BCU2 copy 2", &RpBcu2, 2, 0, 1, 2, writeLegacy<UserEepromBCU2>},
            {"BCU2 copy 3 (last)", &RpBcu2, 3, 0, 1, 2, writeLegacy<UserEepromBCU2>},
            {"MASK0701", &RpMask0701, 0, 4, 0, 1, writeLegacy<UserEepromMASK0701>},
            {"SYSTEMB", &RpMask0701, 0, 4, 0, 1, writeLegacy<UserEepromSYSTEMB>},
    };
} // namespace

TEST_CASE("EepromPageStore: RP2350 layout, migration of the legacy format", "[EEPROM][PageStore][Migration][RP2350]")
{
    for (const bool dirty: {false, true})
    {
        for (const auto& test: rpMigrationCases)
        {
            INFO(test.name << (dirty ? ", free units not blank" : ""));
            const Config& config = *test.config;
            initFlash();
            const Content legacy = test.legacy(test.validCopy + 1, 11);
            if (dirty)
            {
                dirtyFreeUnits(config);
            }
            IAP_Emu_ResetEraseCounts(); // the legacy writer erased single pages
            const int pageErases = iap_calls[I_ERASE_PAGE];
            const int sectorErases = iap_calls[I_ERASE];
            const int programs = iap_calls[I_RAM2FLASH];

            auto store = makeStore(config);
            REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
            REQUIRE(store->startKind() == EepromPageStore::StartKind::Migrated);
            REQUIRE(store->sequence() == 1);
            REQUIRE(store->unitOfPage(0) == test.dataUnit);
            REQUIRE(store->directoryUnit() == test.dirUnit);
            REQUIRE(iap_calls[I_RAM2FLASH] == programs + test.programs);
            // dirty: one erase for every unit that is written, else none
            REQUIRE(iap_calls[I_ERASE] == sectorErases + (dirty ? test.programs : 0));
            checkAfterMigration(store, config, legacy);
            checkRpAccess(config, pageErases);
            CHECK(IAP_Emu_GetProgramOnDirty() == 0);
        }
    }
    finish();
}

TEST_CASE("EepromPageStore: RP2350 layout, BCU1 copies of 256 bytes at E = 4096", "[EEPROM][PageStore][RP2350]")
{
    // Report only: BCU1 keeps the legacy method, UserEeprom does not call the store for it. The
    // store accepts the legacy format of BCU1 in a sector unit, the copies lie inside one unit like those of BCU2.
    const Config bcu1 = {rpRegion(), RpUnits, FLASH_SECTOR_SIZE, 256, 256, RpLegacyOffset};
    initFlash();
    const Content legacy = writeLegacy<UserEepromBCU1>(16, 51); // copy 15
    auto store = makeStore(bcu1);
    REQUIRE(store->begin(bcu1.legacyCopySize, bcu1.legacyOffset));
    REQUIRE(store->startKind() == EepromPageStore::StartKind::Migrated);
    checkAfterMigration(store, bcu1, legacy);
    CHECK(IAP_Emu_GetProgramOnDirty() == 0);
    finish();
}

TEST_CASE("EepromPageStore: RP2350 layout, power cut in every step of the migration",
          "[EEPROM][PageStore][Migration][PowerCut][RP2350]")
{
    const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
    unsigned int cases = 0;
    unsigned int again = 0;

    for (const bool dirty: {false, true})
    {
        for (const auto& test: rpMigrationCases)
        {
            const Config& config = *test.config;
            // program steps, plus one erase in front of each if the free units are not blank
            unsigned int steps = static_cast<unsigned int>(test.programs);
            if (dirty)
            {
                steps *= 2;
            }
            for (unsigned int step = 1; step <= steps; step++)
            {
                for (const auto mode: modes)
                {
                    INFO(test.name << (dirty ? ", free units not blank" : "") << " step " << step << " mode " << mode);
                    initFlash();
                    const Content legacy = test.legacy(test.validCopy + 1, 21);
                    if (dirty)
                    {
                        dirtyFreeUnits(config);
                    }
                    IAP_Emu_ResetEraseCounts();
                    const int pageErases = iap_calls[I_ERASE_PAGE];

                    IAP_Emu_PowerCutAfter(step, mode);
                    auto store = makeStore(config);
                    store->begin(config.legacyCopySize, config.legacyOffset);
                    REQUIRE(IAP_Emu_PowerCutOccurred());

                    store = restart(config);
                    const bool migratedAgain = store->startKind() == EepromPageStore::StartKind::Migrated;
                    const bool done = store->startKind() == EepromPageStore::StartKind::Directory;
                    REQUIRE((migratedAgain || done));
                    again += migratedAgain;
                    checkAfterMigration(store, config, legacy);
                    checkRpAccess(config, pageErases, false);
                    REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);
                    cases++;
                }
            }
        }
    }
    printf("EepromPageStore RP2350 migration cuts: %u cases, migrated again %u\n", cases, again);
    finish();
}

namespace
{
    // Change page 0 after a migration and cut the power in step `step` of the commit
    void cutCommitAfterMigration(const RpMigrationCase& test, const bool dirty, const unsigned int step,
                                 const IAP_Emu_CutMode mode, unsigned int& oldContent, unsigned int& newContent)
    {
        const Config& config = *test.config;
        INFO(test.name << (dirty ? ", free units not blank" : "") << " step " << step << " mode " << mode);
        initFlash();
        const Content legacy = test.legacy(test.validCopy + 1, 31);
        if (dirty)
        {
            dirtyFreeUnits(config);
        }
        IAP_Emu_ResetEraseCounts();
        const int pageErases = iap_calls[I_ERASE_PAGE];
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize, config.legacyOffset));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Migrated);

        Content after = legacy;
        const Content change = pattern(77 + step, config.size);
        memcpy(after.data(), change.data(), config.size);
        REQUIRE(store->write(0, after.data(), config.size));

        IAP_Emu_PowerCutAfter(step, mode);
        store->flush();
        REQUIRE(IAP_Emu_PowerCutOccurred());

        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        const Content now = readAll(*store, config.size);
        const bool isOld = now == legacy;
        const bool isNew = now == after;
        REQUIRE((isOld || isNew));
        oldContent += isOld;
        newContent += isNew;

        // further commits work, also across a restart
        Content further = now;
        further[5] ^= 0xFF;
        REQUIRE(store->write(5, further.data() + 5, 1));
        REQUIRE(store->flush());
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == further);
        checkRpAccess(config, pageErases, false);
        REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);
    }
} // namespace

TEST_CASE("EepromPageStore: RP2350 layout, power cut in every step of a commit after the migration",
          "[EEPROM][PageStore][PowerCut][RP2350]")
{
    const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
    unsigned int cases = 0;
    unsigned int oldContent = 0;
    unsigned int newContent = 0;

    for (const bool dirty: {false, true})
    {
        for (const auto& test: rpMigrationCases)
        {
            for (unsigned int step = 1; step <= 4; step++)
            {
                for (const auto mode: modes)
                {
                    cutCommitAfterMigration(test, dirty, step, mode, oldContent, newContent);
                    cases++;
                }
            }
        }
    }
    printf("EepromPageStore RP2350 commit cuts after migration: %u cases, old %u, new %u\n", cases, oldContent,
           newContent);
    finish();
}

TEST_CASE("EepromPageStore: RP2350 layout, power cut in every step of a commit",
          "[EEPROM][PageStore][PowerCut][RP2350]")
{
    // the first commit on an empty flash with the legacy format size, with directories, and around the ring
    const int pageErases = iap_calls[I_ERASE_PAGE];
    SECTION("BCU2, 1024 bytes in 4096")
    {
        cutMatrix(RpBcu2, 6);
    }
    SECTION("MASK0701/SYSTEMB, 3072 bytes in 4096")
    {
        cutMatrix(RpMask0701, 6);
    }
    SECTION("two logical pages, the other page keeps its content")
    {
        cutMatrix(RpTwoPages, 6);
    }
    CHECK(iap_calls[I_ERASE_PAGE] == pageErases);
    finish();
}

namespace
{
    // Two defects force the retries of the first commit on an empty flash: the data unit 0 (found by F) and the
    // directory unit 2 (found by G) fail the verification. With N = 5 the retries end in the units 1 and 3, the
    // legacy sector (unit 4) is not reached: one retry per phase is all the store does.
    void stepCommitWithDefects(EepromPageStore& store, const Config& config, const unsigned int cut,
                               const IAP_Emu_CutMode mode)
    {
        bool dataDefect = false;
        bool dirDefect = false;
        unsigned int step = 0;
        REQUIRE(store.startCommit());
        while (store.isBusy() && step < 12 && !IAP_Emu_PowerCutOccurred())
        {
            step++;
            if (store.state() == EepromPageStore::State::ProgData && !dataDefect)
            {
                dataDefect = true;
                config.region[0 * config.unitSize + 6] = 0x7F;
            }
            if (store.state() == EepromPageStore::State::ProgDir && !dirDefect)
            {
                dirDefect = true;
                config.region[2 * config.unitSize + 6] = 0x7F;
            }
            if (step == cut)
            {
                IAP_Emu_PowerCutAfter(1, mode);
            }
            store.loop();
        }
    }
} // namespace

TEST_CASE("EepromPageStore: RP2350 layout, no legacy marker unit before the first directory",
          "[EEPROM][PageStore][Migration][RP2350]")
{
    const Config* configs[] = {&RpBcu2, &RpMask0701};
    const IAP_Emu_CutMode modes[] = {IAP_EMU_CUT_DROP, IAP_EMU_CUT_HALF, IAP_EMU_CUT_PATTERN};
    unsigned int cases = 0;
    const int pageErases = iap_calls[I_ERASE_PAGE];

    for (const Config* config: configs)
    {
        Content page = pattern(81, config->size);
        page[6] = 0xFF; // a defect bit 0x7F in byte 6 makes the verification of the data unit fail
        Content after = page;
        after.resize(config->size, 0);

        // cut 0: no power cut, the commit runs through both retries
        for (unsigned int cut = 0; cut <= 9; cut++)
        {
            for (const auto mode: modes)
            {
                INFO("size " << config->size << " cut " << cut << " mode " << mode);
                initFlash();
                auto store = makeStore(*config);
                REQUIRE(store->begin(config->legacyCopySize, config->legacyOffset));
                REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
                REQUIRE(store->write(0, page.data(), config->size));
                stepCommitWithDefects(*store, *config, cut, mode);
                if (cut > 0 && !IAP_Emu_PowerCutOccurred())
                {
                    continue; // the path has fewer steps
                }
                if (cut == 0)
                {
                    REQUIRE(store->sequence() == 1);
                    // N = 5: the retries of both phases end in the units 1 and 3, the legacy unit 4 is not reached
                    REQUIRE(store->directoryUnit() == 3);
                    REQUIRE(store->directoryUnit() != 4);
                    REQUIRE(store->unitOfPage(0) == 1);
                }

                store = restart(*config);
                REQUIRE(store->startKind() != EepromPageStore::StartKind::Migrated);
                const Content now = readAll(*store, config->size);
                REQUIRE((now == Content(config->size, 0) || now == after));
                // the legacy sector was not touched
                for (uint32_t i = 0; i < config->unitSize; i++)
                {
                    REQUIRE(config->region[config->legacyOffset + i] == 0xFF);
                }
                cases++;
            }
        }
    }
    CHECK(iap_calls[I_ERASE_PAGE] == pageErases);
    printf("EepromPageStore RP2350 retry cuts without marker unit: %u cases\n", cases);
    IAP_Init_Flash(0xFF); // no finish(): the defects are programs onto a not erased byte
}

namespace
{
    // A defect bit in the reserved byte 6 of one unit (a data page keeps byte 6 at 0xFF, see pageWithClearByte6()):
    // the unit fails its verification until the next erase of it.
    void defectUnit(const Config& config, const uint8_t unit)
    {
        config.region[unit * config.unitSize + 6] = 0x7F;
    }

    unsigned int unitEraseCount(const Config& config, const uint8_t unit)
    {
        return IAP_Emu_GetEraseCount(iapPageOfAddress(config.region + unit * config.unitSize));
    }

    // The unit that the last step erased: the one whose erase count rose
    uint8_t erasedUnit(const Config& config, const unsigned int before[])
    {
        for (uint8_t unit = 0; unit < config.units; unit++)
        {
            if (unitEraseCount(config, unit) != before[unit])
            {
                return unit;
            }
        }
        return config.units;
    }

    struct EraseSnapshot
    {
        unsigned int count[8];

        explicit EraseSnapshot(const Config& config)
        {
            for (uint8_t unit = 0; unit < config.units; unit++)
            {
                count[unit] = unitEraseCount(config, unit);
            }
        }
    };

    // The page content: byte 6 stays 0xFF so that a defect bit 0x7F there fails the verification of a data unit
    Content pageWithByte6Free(const uint32_t seed, const uint32_t size)
    {
        Content page = pattern(seed, size);
        page[6] = 0xFF;
        return page;
    }

    // Steps the store to the state `target` and returns the unit that was erased on the way
    uint8_t stepToState(EepromPageStore& store, const Config& config, const EepromPageStore::State target)
    {
        uint8_t erased = config.units;
        for (unsigned int guard = 0; store.state() != target && guard < 8; guard++)
        {
            const EraseSnapshot before(config);
            store.loop();
            const uint8_t unit = erasedUnit(config, before.count);
            if (unit != config.units)
            {
                erased = unit;
            }
        }
        REQUIRE(store.state() == target);
        return erased;
    }
} // namespace

TEST_CASE("EepromPageStore: RP2350 layout, the directory phase fails once at seq > 0",
          "[EEPROM][PageStore][Retry][RP2350]")
{
    const Config* configs[] = {&RpBcu2, &RpMask0701};

    for (const Config* config: configs)
    {
        // every position of the failing directory unit: ring order depends on the previous commits
        for (unsigned int commitsBefore = 1; commitsBefore <= 6; commitsBefore++)
        {
            INFO("size " << config->size << " commits before " << commitsBefore);
            initFlash();
            auto store = makeStore(*config);
            REQUIRE(store->begin(config->legacyCopySize, config->legacyOffset));
            Content page = pageWithByte6Free(90, config->size);
            for (unsigned int i = 0; i < commitsBefore; i++)
            {
                page[17] = static_cast<uint8_t>(i);
                REQUIRE(store->write(0, page.data(), config->size));
                REQUIRE(store->flush());
            }
            const uint32_t seqBefore = store->sequence();
            REQUIRE(seqBefore > 0);

            page[17] = 0xA5;
            REQUIRE(store->write(0, page.data(), config->size));
            REQUIRE(store->startCommit());
            stepToState(*store, *config, EepromPageStore::State::EraseDir);
            const uint8_t badDir = stepToState(*store, *config, EepromPageStore::State::ProgDir);
            REQUIRE(badDir < config->units);
            defectUnit(*config, badDir);
            REQUIRE(store->flush());
            REQUIRE_FALSE(store->isFailed());
            REQUIRE(store->sequence() == seqBefore + 1);
            REQUIRE(store->directoryUnit() != badDir);
            REQUIRE(IAP_Emu_GetProgramOnDirty() == 1);
            store = restart(*config);
            REQUIRE(store->sequence() == seqBefore + 1);
            REQUIRE(readAll(*store, config->size) == page);
            IAP_Init_Flash(0xFF); // the defect is a program onto a not erased byte
        }
    }
}

TEST_CASE("EepromPageStore: RP2350 layout, one transient error in every phase", "[EEPROM][PageStore][Retry][RP2350]")
{
    const Config* configs[] = {&RpBcu2, &RpMask0701};

    for (const Config* config: configs)
    {
        initFlash();
        auto store = makeStore(*config);
        REQUIRE(store->begin(config->legacyCopySize, config->legacyOffset));
        Content page = pageWithByte6Free(91, config->size);

        // 40 commits (the first one at seq 0): in each, the data unit and the directory unit fail once after
        // their erase. The next erase of the unit clears the defect, so the error is transient.
        constexpr unsigned int commits = 40;
        for (unsigned int i = 0; i < commits; i++)
        {
            INFO("size " << config->size << " commit " << i);
            page[17] = static_cast<uint8_t>(i);
            REQUIRE(store->write(0, page.data(), config->size));
            REQUIRE(store->startCommit());
            bool dataDefect = false;
            bool dirDefect = false;
            for (unsigned int guard = 0; store->isBusy() && guard < 12; guard++)
            {
                const EraseSnapshot before(*config);
                store->loop();
                const uint8_t erased = erasedUnit(*config, before.count);
                if (store->state() == EepromPageStore::State::ProgData && !dataDefect)
                {
                    dataDefect = true;
                    defectUnit(*config, erased);
                }
                if (store->state() == EepromPageStore::State::ProgDir && !dirDefect)
                {
                    dirDefect = true;
                    defectUnit(*config, erased);
                }
            }
            REQUIRE(dataDefect);
            REQUIRE(dirDefect);
            REQUIRE_FALSE(store->isBusy());
            REQUIRE_FALSE(store->isFailed());
        }
        REQUIRE(store->sequence() == commits);
        store = restart(*config);
        REQUIRE(readAll(*store, config->size) == page);
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("EepromPageStore: RP2350 layout, one permanently bad unit", "[EEPROM][PageStore][Retry][RP2350]")
{
    const Config* configs[] = {&RpBcu2, &RpMask0701};

    for (const Config* config: configs)
    {
        // every unit once as the bad one, including the legacy sector (unit 4, usable from the first directory on)
        for (uint8_t bad = 0; bad < config->units; bad++)
        {
            initFlash();
            auto store = makeStore(*config);
            REQUIRE(store->begin(config->legacyCopySize, config->legacyOffset));
            Content page = pageWithByte6Free(92, config->size);

            constexpr unsigned int commits = 200;
            unsigned int hits = 0;
            unsigned int hitsData = 0;
            unsigned int hitsDir = 0;
            unsigned int commitsWithHit = 0;
            for (unsigned int i = 0; i < commits; i++)
            {
                INFO("size " << config->size << " bad unit " << static_cast<int>(bad) << " commit " << i);
                page[17] = static_cast<uint8_t>(i);
                REQUIRE(store->write(0, page.data(), config->size));
                REQUIRE(store->startCommit());
                const unsigned int hitsBefore = hits;
                for (unsigned int guard = 0; store->isBusy() && guard < 12; guard++)
                {
                    const EraseSnapshot before(*config);
                    const EepromPageStore::State stateBefore = store->state();
                    store->loop();
                    if (erasedUnit(*config, before.count) == bad)
                    {
                        // the bad unit stays bad after every erase
                        defectUnit(*config, bad);
                        hits++;
                        if (stateBefore == EepromPageStore::State::EraseData)
                        {
                            hitsData++;
                        }
                        if (stateBefore == EepromPageStore::State::EraseDir)
                        {
                            hitsDir++;
                        }
                    }
                }
                REQUIRE_FALSE(store->isFailed());
                REQUIRE_FALSE(store->isBusy());
                REQUIRE(store->sequence() == i + 1);
                REQUIRE(store->directoryUnit() != bad);
                REQUIRE(store->unitOfPage(0) != bad);
                if (hits != hitsBefore)
                {
                    commitsWithHit++;
                }
                REQUIRE(hits - hitsBefore <= 1); // one retry per phase, and the bad unit is not hit twice
            }
            REQUIRE(commitsWithHit > 0); // the bad unit is part of the ring, so the test really hits it
            printf("EepromPageStore RP2350 bad unit %u size %u: %u commits, all succeeded, bad unit hit %u times "
                   "(data %u, directory %u) in %u commits\n",
                   bad, config->size, commits, hits, hitsData, hitsDir, commitsWithHit);
            store = restart(*config);
            REQUIRE(readAll(*store, config->size) == page);
        }
    }
    IAP_Init_Flash(0xFF); // no finish(): the defects are programs onto a not erased byte
}

TEST_CASE("EepromPageStore: RP2350 layout, wear over 1000 commits of one page", "[EEPROM][PageStore][Wear][RP2350]")
{
    const Config* configs[] = {&RpBcu2, &RpMask0701};

    for (const Config* config: configs)
    {
        initFlash();
        auto store = makeStore(*config);
        REQUIRE(store->begin(config->legacyCopySize, config->legacyOffset));
        const Content content = pattern(1, config->size);
        REQUIRE(store->write(0, content.data(), config->size));
        REQUIRE(store->flush());
        IAP_Emu_ResetEraseCounts();
        const int pageErases = iap_calls[I_ERASE_PAGE];
        const int sectorErases = iap_calls[I_ERASE];

        constexpr unsigned int commits = 1000;
        for (unsigned int i = 0; i < commits; i++)
        {
            const uint8_t value = static_cast<uint8_t>(i);
            REQUIRE(store->write(17, &value, 1));
            REQUIRE(store->flush());
        }
        const uint32_t pages = (config->size + config->unitSize - 1) / config->unitSize;
        // a commit erases a data unit and a directory unit, spread over all N units:
        // 2 * 1000 / 5 = 400, plus 5 % tolerance for the start
        const unsigned int bound = 2 * commits / config->units;
        const unsigned int measured = maxEraseCount(*config);
        printf("EepromPageStore RP2350 wear N=%u L=%u E=%u: %u commits, max %u erases per sector, bound %u\n",
               config->units, pages, config->unitSize, commits, measured, bound);
        REQUIRE(iap_calls[I_ERASE] == sectorErases + 2 * static_cast<int>(commits));
        REQUIRE(measured <= bound + bound / 20);
        // every sector is used: the sum is fixed by the erase count above, no sector is below 400 - 5 %
        REQUIRE(minUnitEraseCount(*config) >= bound - bound / 20);
        checkRpAccess(*config, pageErases);
        store = restart(*config);
        REQUIRE(store->sequence() == commits + pages);
        REQUIRE(store->readByte(17) == static_cast<uint8_t>(commits - 1));
        REQUIRE(store->readByte(18) == content[18]);
        CHECK(IAP_Emu_GetProgramOnDirty() == 0);
    }
    finish();
}

TEST_CASE("EepromStoreRegion: LPC11xx, the sector of the legacy user EEPROM", "[EEPROM][PageStore]")
{
    // The host build compiles the LPC11xx variant of eepromStoreRegion(); the RP2350 variant needs the linker symbols
    const EepromStoreRegion region = eepromStoreRegion();
    REQUIRE(region.start == lastSector());
    REQUIRE(region.unitCount == 16);
    REQUIRE(region.unitSize == FLASH_PAGE_SIZE);
    REQUIRE(region.unitCount * region.unitSize == FLASH_SECTOR_SIZE);
    REQUIRE(region.legacyOffset == 0);
    REQUIRE(EepromStoreRegion::Rp2350Units * FLASH_SECTOR_SIZE == RpUnits * FLASH_SECTOR_SIZE);
    REQUIRE(RpLegacyOffset == (EepromStoreRegion::Rp2350Units - 1) * FLASH_SECTOR_SIZE);

    // the store accepts it with every legacy format of the LPC
    initFlash();
    EepromPageStore store(region.start, region.unitCount, region.unitSize, 3072, pageBuffer);
    REQUIRE(store.begin(4096, region.legacyOffset));
    finish();
}
