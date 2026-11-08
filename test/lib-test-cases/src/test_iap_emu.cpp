/*
 *  test_iap_emu.cpp - Tests for the flash behaviour of the IAP emulator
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

extern unsigned char FLASH[];

// IAP command codes, same values as in the emulator and in iap.cpp
static const uintptr_t CMD_PREPARE = 50;
static const uintptr_t CMD_COPY_RAM2FLASH = 51;
static const uintptr_t CMD_ERASE = 52;

// Flash area used by the tests: sector 2, away from the sector of the user EEPROM
static const unsigned int testSector = 2;
static const unsigned int testSize = FLASH_PAGE_SIZE;

static uint8_t* testRom()
{
    return FLASH_BASE_ADDRESS + testSector * FLASH_SECTOR_SIZE;
}

static uintptr_t callProgram(uint8_t* rom, const uint8_t* ram, unsigned int size)
{
    uintptr_t cmd[5];
    uintptr_t stat;

    cmd[0] = CMD_COPY_RAM2FLASH;
    cmd[1] = (uintptr_t) rom;
    cmd[2] = (uintptr_t) ram;
    cmd[3] = size;
    cmd[4] = 48000;
    IAP_Call(cmd, &stat);
    return stat;
}

// Programming like real flash: bits change from 1 to 0 only
TEST_CASE("IAP emulation: strict programming ANDs the bytes", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t first[testSize];
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t second[testSize];
    uint8_t* rom = testRom();

    IAP_Init_Flash(0xFF);
    IAP_Emu_SetStrictProgram(true);
    memset(first, 0xF0, testSize);
    memset(second, 0x3C, testSize);

    REQUIRE(callProgram(rom, first, testSize) == 0);
    REQUIRE(rom[0] == 0xF0);
    REQUIRE(rom[testSize - 1] == 0xF0);
    REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);

    // The second program must not replace the content, but clear more bits
    REQUIRE(callProgram(rom, second, testSize) == 0);
    REQUIRE(rom[0] == (0xF0 & 0x3C));
    REQUIRE(rom[testSize - 1] == (0xF0 & 0x3C));

    // An erase brings the bits back
    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0xFF);
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: default programming replaces the bytes", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t first[testSize];
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t second[testSize];
    uint8_t* rom = testRom();

    IAP_Init_Flash(0xFF);
    memset(first, 0xF0, testSize);
    memset(second, 0x3C, testSize);

    REQUIRE(callProgram(rom, first, testSize) == 0);
    REQUIRE(callProgram(rom, second, testSize) == 0);
    REQUIRE(rom[0] == 0x3C);
    REQUIRE(rom[testSize - 1] == 0x3C);
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: programming a not erased byte is counted", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    uint8_t* rom = testRom();

    IAP_Init_Flash(0xFF);
    IAP_Emu_SetStrictProgram(true);
    memset(data, 0x00, testSize);

    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);

    // The page is now 0x00, programming it again touches testSize bytes that are not erased
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    REQUIRE(IAP_Emu_GetProgramOnDirty() == testSize);

    // Init resets counter and mode
    IAP_Init_Flash(0xFF);
    REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    REQUIRE(IAP_Emu_GetProgramOnDirty() == testSize); // counted in the default mode, too
    IAP_Init_Flash(0xFF);
}
