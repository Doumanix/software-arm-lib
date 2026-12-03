/*
 *  test_iap.cpp - Tests for the IAP functions of the library (iap.cpp)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <string.h>
#include <iap_emu.h>

#include <catch.hpp> // If possible, include catch.hpp as last header

#include <sblib/internal/iap.h>
#include <sblib/platform.h>

// Flash area used by the tests: sectors 2 and 3, away from the sector of the user EEPROM
static const unsigned int testSector = 2;
static const unsigned int testSize = FLASH_PAGE_SIZE;
static const unsigned int pagesPerSector = FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE;

static uint8_t* testRom()
{
    return FLASH_BASE_ADDRESS + testSector * FLASH_SECTOR_SIZE;
}

// The emulation refuses every write without a PREPARE of its sectors, like the flash
TEST_CASE("IAP: iapEraseSectorRange() prepares the sectors", "[iap]")
{
    uint8_t* rom = testRom();

    IAP_Init_Flash(0x00);
    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0xFF);
    REQUIRE(rom[FLASH_SECTOR_SIZE] == 0x00);

    IAP_Init_Flash(0x00);
    REQUIRE(iapEraseSectorRange(testSector, testSector + 1) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0xFF);
    REQUIRE(rom[2 * FLASH_SECTOR_SIZE - 1] == 0xFF);
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP: iapErasePageRange() prepares the sectors of the pages", "[iap]")
{
    const unsigned int lastPage = testSector * pagesPerSector + pagesPerSector - 1;
    uint8_t* rom = testRom();

    IAP_Init_Flash(0x00);
    REQUIRE(iapErasePage(testSector * pagesPerSector) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0xFF);
    REQUIRE(rom[FLASH_PAGE_SIZE] == 0x00);

    // the range reaches into the next sector
    IAP_Init_Flash(0x00);
    REQUIRE(iapErasePageRange(lastPage, lastPage + 1) == IAP_SUCCESS);
    REQUIRE(rom[FLASH_SECTOR_SIZE - FLASH_PAGE_SIZE] == 0xFF);
    REQUIRE(rom[FLASH_SECTOR_SIZE + FLASH_PAGE_SIZE - 1] == 0xFF);
    REQUIRE(rom[FLASH_SECTOR_SIZE + FLASH_PAGE_SIZE] == 0x00);
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP: iapProgram() prepares the sectors", "[iap]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[2 * testSize];
    uint8_t* rom = testRom();

    memset(data, 0x55, sizeof(data));
    IAP_Init_Flash(0xFF);
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    REQUIRE(iapProgram(rom + FLASH_PAGE_SIZE, data, testSize) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0x55);
    REQUIRE(rom[FLASH_PAGE_SIZE] == 0x55);

    // the area reaches into the next sector
    REQUIRE(iapProgram(rom + FLASH_SECTOR_SIZE - FLASH_PAGE_SIZE, data, sizeof(data)) == IAP_SUCCESS);
    REQUIRE(rom[FLASH_SECTOR_SIZE - 1] == 0x55);
    REQUIRE(rom[FLASH_SECTOR_SIZE + FLASH_PAGE_SIZE - 1] == 0x55);
    IAP_Init_Flash(0xFF);
}

// The blank check after the erase
TEST_CASE("IAP: iapEraseSectorRange() sees the failed erase", "[iap]")
{
    IAP_Init_Flash(0x00);
    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
    REQUIRE(iapEraseSector(testSector) == IAP_SECTOR_NOT_BLANK);
    IAP_Init_Flash(0xFF);
}

// The compare after the programming
TEST_CASE("IAP: iapProgram() sees the failed programming", "[iap]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    uint8_t* rom = testRom();

    memset(data, 0xA5, testSize);

    SECTION("power cut")
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(iapProgram(rom, data, testSize) == IAP_COMPARE_ERROR);
    }

    SECTION("flash that is not erased keeps its 0 bits")
    {
        IAP_Init_Flash(0x0F);
        REQUIRE(iapProgram(rom, data, testSize) == IAP_COMPARE_ERROR);
        REQUIRE(rom[0] == (0x0F & 0xA5));
    }
    IAP_Init_Flash(0xFF);
}
