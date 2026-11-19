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
};

static std::vector<TestSize> testSizes = {
    { 0, 1, 1 },            // lower limit
    { 0x100, 256,  256 },   // BCU 1
    { 0x100, 1024, 1024 },  // BCU 2
    { 0x3f00, 3072, 4096 }, // Mask 0x0701, 0x0705
    { 0x3300, 3072, 4096 }  // System B
};

TEST_CASE("User EEPROM test", "[userEeprom]")
{
    // Test declared ranges
    for (const auto& [start, size, flashSize] : testSizes)
    {
        // Test a new mcu with erased flash
        IAP_Init_Flash(0xff);
        auto testUserEeprom = new TestUserEeprom(start, size, flashSize);
        uint8_t* validPage = testUserEeprom->findValidPage();
        REQUIRE(validPage == nullptr);
        delete testUserEeprom;

        // Test a mcu with erased flash
        IAP_Init_Flash(0x31);
        testUserEeprom = new TestUserEeprom(start, size, flashSize);
        validPage = testUserEeprom->findValidPage();
        // uint32_t i = iapFlashSize();
        // while (i > 0)
        // {
        //     if (&FLASH[i] == validPage)
        //         break;
        //     i--;
        // }
        // printf("i: %x\n", i);
        REQUIRE(validPage == (FLASH + iapFlashSize() - flashSize));
        // The user EEPROM starts at the end of the simulated flash, whose size depends on the build
        REQUIRE(validPage == (&FLASH[FLASH_SIZE - flashSize]));
        delete testUserEeprom;
    }
}

TEST_CASE("The RAM mirror reports if a write changes a byte", "[userEeprom]")
{
    IAP_Init_Flash(0xff);
    UserEepromMirror mirror(256, 256);
    const uint8_t zeros[2] = {0, 0};
    const uint8_t bytes[2] = {0x12, 0x34};

    CHECK_FALSE(mirror.write(0x10, zeros, 2)); // an erased flash loads as zeros
    CHECK(mirror.write(0x10, bytes, 2));
    CHECK_FALSE(mirror.write(0x10, bytes, 2));

    uint8_t read[2] = {};
    mirror.read(0x10, read, 2);
    CHECK(memcmp(read, bytes, 2) == 0);
}
