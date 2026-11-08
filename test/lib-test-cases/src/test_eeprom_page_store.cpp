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

    std::unique_ptr<EepromPageStore> makeStore(const Config& config)
    {
        return std::unique_ptr<EepromPageStore>(
                new EepromPageStore(config.region, config.units, config.unitSize, config.size, pageBuffer));
    }

    void initFlash()
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_SetStrictProgram(true);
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
        REQUIRE(makeStore(Bcu1)->begin(0));
        REQUIRE(makeStore(Bcu2)->begin(1024));
        REQUIRE(makeStore(Mask0701)->begin(4096));
        REQUIRE(makeStore(Sector4k)->begin(0));
        auto store = makeStore(Mask0701);
        REQUIRE(store->begin(0));
        REQUIRE(store->logicalPages() == 12);
    }

    SECTION("invalid configurations fail")
    {
        // L + 1 + 2 units needed: 3072 bytes in 15 units of 256 is too small
        EepromPageStore tooSmall(lastSector(), 14, FLASH_PAGE_SIZE, 3072, pageBuffer);
        REQUIRE_FALSE(tooSmall.begin(0));
        REQUIRE(tooSmall.isFailed());
        EepromPageStore badUnit(lastSector(), 16, 512, 1024, pageBuffer);
        REQUIRE_FALSE(badUnit.begin(0));
        EepromPageStore misaligned(lastSector() + 128, 15, FLASH_PAGE_SIZE, 1024, pageBuffer);
        REQUIRE_FALSE(misaligned.begin(0));
        EepromPageStore oddBuffer(lastSector(), 16, FLASH_PAGE_SIZE, 1024, pageBuffer + 1);
        REQUIRE_FALSE(oddBuffer.begin(0));
        EepromPageStore tooLarge(lastSector() - 16 * FLASH_SECTOR_SIZE, 32, FLASH_PAGE_SIZE, 17 * 256, pageBuffer);
        REQUIRE_FALSE(tooLarge.begin(0));
        // a legacy copy smaller than the logical size, or not a divisor of the sector
        REQUIRE_FALSE(makeStore(Bcu2)->begin(256));
        REQUIRE_FALSE(makeStore(Bcu2)->begin(768));
        REQUIRE_FALSE(makeStore(Bcu2)->begin(1000));
        // BCU1 with the legacy format: every unit of 256 bytes holds the last byte of a legacy copy
        auto bcu1 = makeStore(Bcu1);
        REQUIRE_FALSE(bcu1->begin(256));
        REQUIRE(bcu1->isFailed());
        // a write after a failed begin
        uint8_t value = 1;
        REQUIRE_FALSE(tooSmall.write(0, &value, 1));
    }
    finish();
}

TEST_CASE("EepromPageStore: scan of the directories", "[EEPROM][PageStore]")
{
    const Config& config = Bcu2;
    const Content data3 = pattern(3, config.unitSize);
    const Content data9 = pattern(9, config.unitSize);
    initFlash();
    const unsigned int calls = writeCalls();

    SECTION("empty flash reads 0 without flash access")
    {
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(store->sequence() == 0);
        REQUIRE(store->directoryUnit() == EepromPageStore::NoUnit);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
        REQUIRE(store->readByte(1023) == 0);
        REQUIRE(*store->bytePointer(0) == 0);
        REQUIRE(store->bytePointer(1024) == nullptr);
        REQUIRE(store->readByte(1024) == 0);
        uint8_t byte = 0xAA;
        REQUIRE_FALSE(store->read(1020, &byte, 5));
        REQUIRE(byte == 0xAA);
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(writeCalls() == calls);
    }

    SECTION("valid directory")
    {
        putUnit(config, 3, data3);
        putUnit(config, 9, data9);
        putDirectory(config, 7, 5, 4, {3, 0xFF, 9, 0xFF});
        auto store = makeStore(config);
        REQUIRE(store->begin(config.legacyCopySize));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(store->sequence() == 5);
        REQUIRE(store->directoryUnit() == 7);
        REQUIRE(store->unitOfPage(0) == 3);
        REQUIRE(store->unitOfPage(1) == EepromPageStore::NoUnit);
        REQUIRE(store->unitOfPage(4) == EepromPageStore::NoUnit);
        Content expected(config.size, 0);
        memcpy(expected.data(), data3.data(), 256);
        memcpy(expected.data() + 512, data9.data(), 256);
        REQUIRE(readAll(*store, config.size) == expected);
        REQUIRE(store->bytePointer(10) == config.region + 3 * 256 + 10);
        REQUIRE(store->readByte(512 + 255) == data9[255]);
        REQUIRE(writeCalls() == calls);
    }

    SECTION("invalid directories are ignored")
    {
        putUnit(config, 3, data3);
        SECTION("wrong CRC")
        {
            putDirectory(config, 7, 5, 4, {3, 0xFF, 0xFF, 0xFF}, false);
        }
        SECTION("wrong number of logical pages")
        {
            putDirectory(config, 7, 5, 3, {3, 0xFF, 0xFF});
        }
        SECTION("wrong magic")
        {
            putDirectory(config, 7, 5, 4, {3, 0xFF, 0xFF, 0xFF}, true, 0x45454254);
        }
        SECTION("wrong version")
        {
            putDirectory(config, 7, 5, 4, {3, 0xFF, 0xFF, 0xFF}, true, EepromPageStore::Magic, 2);
        }
        SECTION("invalid sequence number")
        {
            putDirectory(config, 7, 0xFFFFFFFF, 4, {3, 0xFF, 0xFF, 0xFF});
        }
        SECTION("double map entry")
        {
            putDirectory(config, 7, 5, 4, {3, 0xFF, 3, 0xFF});
        }
        SECTION("map entry behind the region")
        {
            putDirectory(config, 7, 5, 4, {3, 16, 0xFF, 0xFF});
        }
        SECTION("map entry on the directory itself")
        {
            putDirectory(config, 7, 5, 4, {3, 7, 0xFF, 0xFF});
        }
        auto store = makeStore(config);
        REQUIRE(store->begin(0));
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
    }

    SECTION("the valid directory with the higher sequence number is current")
    {
        putUnit(config, 3, data3);
        putUnit(config, 9, data9);
        SECTION("higher one in the lower unit")
        {
            putDirectory(config, 2, 8, 4, {3, 0xFF, 0xFF, 0xFF});
            putDirectory(config, 12, 7, 4, {9, 0xFF, 0xFF, 0xFF});
            putDirectory(config, 13, 9, 4, {9, 0xFF, 0xFF, 0xFF}, false); // higher, but invalid
            auto store = makeStore(config);
            REQUIRE(store->begin(0));
            REQUIRE(store->sequence() == 8);
            REQUIRE(store->readByte(0) == data3[0]);
        }
        SECTION("higher one in the higher unit")
        {
            putDirectory(config, 2, 7, 4, {3, 0xFF, 0xFF, 0xFF});
            putDirectory(config, 12, 8, 4, {9, 0xFF, 0xFF, 0xFF});
            auto store = makeStore(config);
            REQUIRE(store->begin(0));
            REQUIRE(store->sequence() == 8);
            REQUIRE(store->directoryUnit() == 12);
            REQUIRE(store->readByte(0) == data9[0]);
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
        REQUIRE(store->begin(config.legacyCopySize));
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
} // namespace

TEST_CASE("EepromPageStore: write, read and commit", "[EEPROM][PageStore]")
{
    const Config& config = Bcu2;
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(config.legacyCopySize));

    SECTION("write over a page border, commit and restart")
    {
        const Content data = pattern(1, 10);
        REQUIRE(store->write(250, data.data(), 10));
        REQUIRE(store->isDirty());
        REQUIRE(store->sequence() == 1); // page 0 was committed when page 1 was loaded
        Content read(10);
        REQUIRE(store->read(250, read.data(), 10));
        REQUIRE(read == data);
        REQUIRE(store->flush());
        REQUIRE_FALSE(store->isDirty());
        REQUIRE(store->sequence() == 2);

        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Directory);
        REQUIRE(store->read(250, read.data(), 10));
        REQUIRE(read == data);
        REQUIRE(store->readByte(249) == 0);
        REQUIRE(store->readByte(260) == 0);
    }

    SECTION("whole memory, fill and change of the page")
    {
        Content expected = pattern(2, config.size);
        REQUIRE(store->write(0, expected.data(), config.size));
        REQUIRE(store->fill(300, 0xA5, 600)); // pages 1..3
        memset(expected.data() + 300, 0xA5, 600);
        REQUIRE(readAll(*store, config.size) == expected);
        REQUIRE(store->flush());
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == expected);
        REQUIRE_FALSE(store->write(1020, expected.data(), 5));
        REQUIRE_FALSE(store->fill(1024, 0, 1));
    }

    SECTION("a write to another page commits the RAM page first")
    {
        uint8_t value = 0x11;
        REQUIRE(store->write(10, &value, 1));
        REQUIRE(store->state() == EepromPageStore::State::Dirty);
        REQUIRE(store->sequence() == 0);
        value = 0x22;
        REQUIRE(store->write(700, &value, 1));
        REQUIRE(store->sequence() == 1);
        REQUIRE(store->unitOfPage(0) != EepromPageStore::NoUnit);
        REQUIRE(store->unitOfPage(2) == EepromPageStore::NoUnit);
        REQUIRE(store->readByte(10) == 0x11);
        REQUIRE(store->bytePointer(10) == config.region + store->unitOfPage(0) * 256 + 10);
        REQUIRE(store->bytePointer(700) == pageBuffer + 700 - 512);
        REQUIRE(store->readByte(700) == 0x22);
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
            while (store->isBusy())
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
            // two units per commit, ring over all 16 units (only page 0 is used)
            REQUIRE(store->unitOfPage(0) == (2 * commit) % 16);
            REQUIRE(store->directoryUnit() == (2 * commit + 1) % 16);
        }
        store = restart(config);
        REQUIRE(store->readByte(0) == 20);
        REQUIRE(store->sequence() == 20);
    }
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
                        REQUIRE(store->begin(config.legacyCopySize));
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
        // architecture P0-4, section 5: two erases per commit over the N - L units that are not static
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

TEST_CASE("EepromPageStore: part without page erase (CMD 59)", "[EEPROM][PageStore]")
{
    const Config& config = Bcu2;
    initFlash();
    auto store = makeStore(config);
    REQUIRE(store->begin(0));
    const Content content = pattern(5, config.size);

    SECTION("first commit")
    {
        IAP_Emu_SetPageEraseSupported(false);
        const int erases = iap_calls[I_ERASE_PAGE];
        const int programs = iap_calls[I_RAM2FLASH];
        REQUIRE(store->write(0, content.data(), 10));
        REQUIRE_FALSE(store->flush());
        REQUIRE(store->isFailed());
        REQUIRE(iap_calls[I_ERASE_PAGE] == erases + 2); // one retry with the next free unit
        REQUIRE(iap_calls[I_RAM2FLASH] == programs);
        REQUIRE_FALSE(store->startCommit());
        REQUIRE_FALSE(store->write(0, content.data(), 1));
        store = restart(config);
        REQUIRE(store->startKind() == EepromPageStore::StartKind::Empty);
        REQUIRE(readAll(*store, config.size) == Content(config.size, 0));
    }

    SECTION("later commit keeps the old content")
    {
        REQUIRE(store->write(0, content.data(), config.size));
        REQUIRE(store->flush());
        IAP_Emu_SetPageEraseSupported(false);
        const uint8_t value = 0;
        REQUIRE(store->write(3, &value, 1));
        REQUIRE_FALSE(store->flush());
        REQUIRE_FALSE(store->write(700, &value, 1)); // a needed flush fails
        store = restart(config);
        REQUIRE(readAll(*store, config.size) == content);
    }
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
        REQUIRE(store->begin(config.legacyCopySize));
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
                store->begin(config.legacyCopySize);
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
    REQUIRE_FALSE(store->begin(config.legacyCopySize));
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
        REQUIRE(store->begin(config.legacyCopySize));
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
    REQUIRE(store->begin(config.legacyCopySize));
    REQUIRE(store->write(0, page.data(), config.unitSize));
    REQUIRE(store->startCommit());

    SECTION("the retry writes D(1) to another unit")
    {
        while (store->state() != EepromPageStore::State::ProgDir)
        {
            store->loop();
        }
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
                        REQUIRE(store->begin(config->legacyCopySize));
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
