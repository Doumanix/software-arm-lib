/*
 * Tests for the userEeprom.h
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include <catch.hpp> // If possible, include catch.hpp as last header

#include "test_user_eeprom.h"
#include <vector>
#include <cstring>
#include <iap_emu.h>
#include <sblib/internal/iap.h>


struct TestSize
{
    uint32_t start;
    uint32_t size;
    uint32_t flashSize;
    uint32_t resultFlashStart;
};

static std::vector<TestSize> testSizes = {
    { 0, 1, 1, 0xffff },            // lower limit
    { 0x100, 256,  256, 0xff00 },   // BCU 1
    { 0x100, 1024, 1024, 0xfc00 },  // BCU 2
    { 0x3f00, 3072, 4096, 0xf000 }, // Mask 0x0701, 0x0705
    { 0x3300, 3072, 4096, 0xf000 }  // System B
};

// resultFlashStart is the start in a flash of 64 KiB, the preset x64_rp simulates a larger flash
constexpr uint32_t ResultFlashSize = 0x10000;

// Last byte of a page with a valid copy (UserEeprom::writeMirror, userEeprom.cpp)
constexpr uint8_t ValidPageMark = 0;

/**
 * @return true if all bytes of the user EEPROM are @p value. The RAM mirror starts with the last valid page of the
 *         flash sector, with zeros if there is none (UserEeprom constructor).
 */
static bool allBytesAre(const TestUserEeprom& userEeprom, const uint8_t value)
{
    std::vector<uint8_t> bytes(userEeprom.size());
    return userEeprom.read(userEeprom.startAddr(), bytes.data(), userEeprom.size()) &&
           (bytes == std::vector<uint8_t>(userEeprom.size(), value));
}

/** @return true if the bytes of the user EEPROM are those of the flash page at @p page */
static bool bytesAre(const TestUserEeprom& userEeprom, const uint8_t* page)
{
    std::vector<uint8_t> bytes(userEeprom.size());
    return userEeprom.read(userEeprom.startAddr(), bytes.data(), userEeprom.size()) &&
           (bytes == std::vector<uint8_t>(page, page + userEeprom.size()));
}

TEST_CASE("User EEPROM test", "[userEeprom]")
{
    // Test declared ranges
    for (const auto& [start, size, flashSize, resultFlashStart] : testSizes)
    {
        // Test a new mcu with erased flash: no valid page, so zeros instead of the 0xff of the flash
        IAP_Init_Flash(0xff);
        auto testUserEeprom = new TestUserEeprom(start, size, flashSize);
        REQUIRE(allBytesAre(*testUserEeprom, 0));
        delete testUserEeprom;

        // Test a mcu with written flash: all pages are valid, the mirror reads the last one (other pattern)
        IAP_Init_Flash(0x31);
        uint8_t* lastPage = &FLASH[(FLASH_SIZE - ResultFlashSize) + resultFlashStart];
        memset(lastPage, 0x32, size);
        for (uint32_t page = FLASH_SIZE - SECTOR_SIZE; page < FLASH_SIZE; page += flashSize)
        {
            FLASH[page + size - 1] = ValidPageMark;
        }
        testUserEeprom = new TestUserEeprom(start, size, flashSize);
        REQUIRE(testUserEeprom->lastEepromPage() == lastPage);
        REQUIRE(bytesAre(*testUserEeprom, lastPage));
        delete testUserEeprom;
    }
}
