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
        REQUIRE(makeStore(Bcu1)->begin(256));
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
