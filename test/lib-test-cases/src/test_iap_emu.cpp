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

static uintptr_t callPrepare(unsigned int firstSector, unsigned int lastSector)
{
    uintptr_t cmd[3];
    uintptr_t stat;

    cmd[0] = CMD_PREPARE;
    cmd[1] = firstSector;
    cmd[2] = lastSector;
    IAP_Call(cmd, &stat);
    return stat;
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

    REQUIRE(callPrepare(testSector, testSector) == 0);
    REQUIRE(callProgram(rom, first, testSize) == 0);
    REQUIRE(rom[0] == 0xF0);
    REQUIRE(rom[testSize - 1] == 0xF0);
    REQUIRE(IAP_Emu_GetProgramOnDirty() == 0);

    // The second program must not replace the content, but clear more bits
    REQUIRE(callPrepare(testSector, testSector) == 0);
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

// Power cut

static const uintptr_t CMD_ERASE_PAGE = 59;

static uintptr_t callErase(unsigned int firstSector, unsigned int lastSector)
{
    uintptr_t cmd[4];
    uintptr_t stat;

    cmd[0] = CMD_ERASE;
    cmd[1] = firstSector;
    cmd[2] = lastSector;
    cmd[3] = 48000;
    IAP_Call(cmd, &stat);
    return stat;
}

static uintptr_t callErasePage(unsigned int firstPage, unsigned int lastPage)
{
    uintptr_t cmd[4];
    uintptr_t stat;

    cmd[0] = CMD_ERASE_PAGE;
    cmd[1] = firstPage;
    cmd[2] = lastPage;
    cmd[3] = 48000;
    IAP_Call(cmd, &stat);
    return stat;
}

// Number of bytes of the area that have the given value
static unsigned int countBytes(const uint8_t* area, unsigned int size, uint8_t value)
{
    unsigned int count = 0;

    for (unsigned int i = 0; i < size; i++)
    {
        if (area[i] == value)
        {
            count++;
        }
    }
    return count;
}

TEST_CASE("IAP emulation: power cut during sector erase", "[iap_emu]")
{
    uint8_t* rom = testRom();

    SECTION("operation dropped")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
        REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
        REQUIRE(callErase(testSector, testSector) == 0);
        REQUIRE(IAP_Emu_PowerCutOccurred());
        REQUIRE(countBytes(rom, FLASH_SECTOR_SIZE, 0x00) == FLASH_SECTOR_SIZE);
    }

    SECTION("first half erased")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(callErase(testSector, testSector) == 0);
        REQUIRE(IAP_Emu_PowerCutOccurred());
        REQUIRE(countBytes(rom, FLASH_SECTOR_SIZE / 2, 0xFF) == FLASH_SECTOR_SIZE / 2);
        REQUIRE(countBytes(rom + FLASH_SECTOR_SIZE / 2, FLASH_SECTOR_SIZE / 2, 0x00) == FLASH_SECTOR_SIZE / 2);
    }

    SECTION("pattern in the sector")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_PATTERN);
        REQUIRE(callErase(testSector, testSector) == 0);
        REQUIRE(countBytes(rom, FLASH_SECTOR_SIZE, IAP_EMU_CUT_PATTERN_BYTE) == FLASH_SECTOR_SIZE);
        // the neighbour sectors are untouched
        REQUIRE(rom[-1] == 0x00);
        REQUIRE(rom[FLASH_SECTOR_SIZE] == 0x00);
    }

    SECTION("the library sees the failed erase")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(iapEraseSector(testSector) == IAP_SECTOR_NOT_BLANK);
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: power cut during page erase", "[iap_emu]")
{
    uint8_t* page = testRom() + 2 * FLASH_PAGE_SIZE;

    SECTION("operation dropped")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
        REQUIRE(iapErasePage(2 * 1 + testSector * 16) == IAP_SUCCESS);
        REQUIRE(IAP_Emu_PowerCutOccurred());
        REQUIRE(countBytes(page, FLASH_PAGE_SIZE, 0x00) == FLASH_PAGE_SIZE);
    }

    SECTION("first half erased")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(callErasePage(testSector * 16 + 2, testSector * 16 + 3) == 0);
        REQUIRE(countBytes(page, FLASH_PAGE_SIZE, 0xFF) == FLASH_PAGE_SIZE);
        REQUIRE(countBytes(page + FLASH_PAGE_SIZE, FLASH_PAGE_SIZE, 0x00) == FLASH_PAGE_SIZE);
    }

    SECTION("pattern in the page")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_PATTERN);
        REQUIRE(iapErasePage(testSector * 16 + 2) == IAP_SUCCESS);
        REQUIRE(countBytes(page, FLASH_PAGE_SIZE, IAP_EMU_CUT_PATTERN_BYTE) == FLASH_PAGE_SIZE);
        REQUIRE(page[-1] == 0x00);
        REQUIRE(page[FLASH_PAGE_SIZE] == 0x00);
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: power cut during programming", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    uint8_t* rom = testRom();

    memset(data, 0xA5, testSize);

    SECTION("operation dropped")
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
        REQUIRE(callProgram(rom, data, testSize) == 0);
        REQUIRE(IAP_Emu_PowerCutOccurred());
        REQUIRE(countBytes(rom, testSize, 0xFF) == testSize);
    }

    SECTION("first half programmed")
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(callProgram(rom, data, testSize) == 0);
        REQUIRE(countBytes(rom, testSize / 2, 0xA5) == testSize / 2);
        REQUIRE(countBytes(rom + testSize / 2, testSize / 2, 0xFF) == testSize / 2);
    }

    SECTION("pattern in the programmed area")
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_PATTERN);
        REQUIRE(callProgram(rom, data, testSize) == 0);
        REQUIRE(countBytes(rom, testSize, IAP_EMU_CUT_PATTERN_BYTE) == testSize);
    }

    SECTION("the library sees the failed programming")
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(iapProgram(rom, data, testSize) == IAP_COMPARE_ERROR);
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: after the power cut no write has an effect", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    uint8_t* rom = testRom();

    memset(data, 0x11, testSize);
    IAP_Init_Flash(0xFF);

    // The third writing operation is cut, the reads in between do not count
    IAP_Emu_PowerCutAfter(3, IAP_EMU_CUT_DROP);
    REQUIRE(callProgram(rom, data, testSize) == 0);
    REQUIRE(iapErasePage(testSector * 16 + 1) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0x11);
    REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    REQUIRE(callErase(testSector, testSector) == 0); // cut: still programmed
    REQUIRE(IAP_Emu_PowerCutOccurred());
    REQUIRE(rom[0] == 0x11);

    // the device is off: neither erase nor program changes anything
    REQUIRE(callErase(testSector, testSector) == 0);
    REQUIRE(callErasePage(testSector * 16, testSector * 16) == 0);
    REQUIRE(rom[0] == 0x11);
    memset(data, 0x22, testSize);
    REQUIRE(callProgram(rom + FLASH_PAGE_SIZE, data, testSize) == 0);
    REQUIRE(rom[FLASH_PAGE_SIZE] == 0xFF);

    // reading still works, the flash content is kept
    REQUIRE(iapProgram(rom, data, testSize) == IAP_COMPARE_ERROR);
    REQUIRE(rom[0] == 0x11);

    // Init disarms and ends the cut
    IAP_Init_Flash(0xFF);
    REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    IAP_Init_Flash(0xFF);
}

// Erase counters and call counters

TEST_CASE("IAP emulation: erase counter of a page", "[iap_emu]")
{
    const unsigned int firstPage = testSector * 16;

    IAP_Init_Flash(0xFF);

    SECTION("page erase counts the erased pages only")
    {
        REQUIRE(iapErasePage(firstPage + 1) == IAP_SUCCESS);
        REQUIRE(iapErasePage(firstPage + 1) == IAP_SUCCESS);
        REQUIRE(iapErasePageRange(firstPage + 3, firstPage + 4) == IAP_SUCCESS);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 0);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 1) == 2);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 2) == 0);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 3) == 1);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 4) == 1);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 5) == 0);
    }

    SECTION("sector erase counts all 16 pages of the sector")
    {
        REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
        for (unsigned int page = 0; page < 16; page++)
        {
            REQUIRE(IAP_Emu_GetEraseCount(firstPage + page) == 1);
        }
        REQUIRE(IAP_Emu_GetEraseCount(firstPage - 1) == 0);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 16) == 0);

        REQUIRE(iapErasePage(firstPage + 7) == IAP_SUCCESS);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 7) == 2);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 8) == 1);
    }

    SECTION("reset and init clear the counters")
    {
        REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
        IAP_Emu_ResetEraseCounts();
        REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 0);

        REQUIRE(iapErasePage(firstPage) == IAP_SUCCESS);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 1);
        IAP_Init_Flash(0xFF);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 0);
    }

    SECTION("a page beyond the flash has no counter")
    {
        REQUIRE(IAP_Emu_GetEraseCount(FLASH_SIZE / FLASH_PAGE_SIZE) == 0);
    }

    SECTION("a cut erase counts the disturbed pages, a dropped one nothing")
    {
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
        REQUIRE(iapErasePage(firstPage) == IAP_SUCCESS);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 0);

        IAP_Init_Flash(0xFF);
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_HALF);
        REQUIRE(callErase(testSector, testSector) == 0);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 1);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 7) == 1);
        REQUIRE(IAP_Emu_GetEraseCount(firstPage + 8) == 0);
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: page erase has its own call counter", "[iap_emu]")
{
    int before[7];

    IAP_Init_Flash(0xFF);
    memcpy(before, iap_calls, sizeof(before));

    REQUIRE(iapErasePage(testSector * 16) == IAP_SUCCESS);
    REQUIRE(iap_calls[I_ERASE_PAGE] == before[I_ERASE_PAGE] + 1);
    REQUIRE(iap_calls[I_ERASE] == before[I_ERASE]);
    REQUIRE(iap_calls[I_PREPARE] == before[I_PREPARE] + 1);

    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE(iap_calls[I_ERASE_PAGE] == before[I_ERASE_PAGE] + 1);
    REQUIRE(iap_calls[I_ERASE] == before[I_ERASE] + 1);

    // the indexes of the existing counters did not move
    REQUIRE(I_PREPARE == 0);
    REQUIRE(I_ERASE == 1);
    REQUIRE(I_BLANK_CHECK == 2);
    REQUIRE(I_RAM2FLASH == 3);
    REQUIRE(I_COMPARE == 4);
    REQUIRE(I_READ_UID == 5);
}

// Part ID and page erase support

TEST_CASE("IAP emulation: part ID", "[iap_emu]")
{
    unsigned int id = 0;

    IAP_Init_Flash(0xFF);

    REQUIRE(iapReadPartID(&id) == IAP_SUCCESS);
    REQUIRE(id == 0x00050080); // LPC1115/303
    REQUIRE(id == IAP_EMU_PART_ID_LPC1115_303);

    IAP_Emu_SetPartId(IAP_EMU_PART_ID_LPC1114_302);
    REQUIRE(iapReadPartID(&id) == IAP_SUCCESS);
    REQUIRE(id == 0x2540102B);

    IAP_Emu_SetPartId(0x12345678);
    REQUIRE(iapReadPartID(&id) == IAP_SUCCESS);
    REQUIRE(id == 0x12345678);

    // Init restores the default
    IAP_Init_Flash(0xFF);
    REQUIRE(iapReadPartID(&id) == IAP_SUCCESS);
    REQUIRE(id == IAP_EMU_PART_ID_LPC1115_303);
}

TEST_CASE("IAP emulation: part without page erase", "[iap_emu]")
{
    IAP_Init_Flash(0x00);
    uint8_t* page = testRom();

    // supported by default
    REQUIRE(iapErasePage(testSector * 16) == IAP_SUCCESS);
    REQUIRE(page[0] == 0xFF);

    IAP_Init_Flash(0x00);
    IAP_Emu_SetPageEraseSupported(false);
    REQUIRE(callErasePage(testSector * 16, testSector * 16) == IAP_INVALID_COMMAND);
    REQUIRE(iapErasePage(testSector * 16) == IAP_INVALID_COMMAND);
    REQUIRE(page[0] == 0x00);
    REQUIRE(IAP_Emu_GetEraseCount(testSector * 16) == 0);

    // the sector erase still works
    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE(page[0] == 0xFF);

    // Init restores the default
    IAP_Init_Flash(0x00);
    REQUIRE(iapErasePage(testSector * 16) == IAP_SUCCESS);
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: bounds of the page erase", "[iap_emu]")
{
    const unsigned int pages = FLASH_SIZE / FLASH_PAGE_SIZE;

    IAP_Init_Flash(0x00);

    SECTION("last page of the flash")
    {
        REQUIRE(iapErasePage(pages - 1) == IAP_SUCCESS);
        REQUIRE(FLASH[FLASH_SIZE - 1] == 0xFF);
        REQUIRE(FLASH[FLASH_SIZE - FLASH_PAGE_SIZE] == 0xFF);
        REQUIRE(FLASH[FLASH_SIZE - FLASH_PAGE_SIZE - 1] == 0x00);
    }

    SECTION("page behind the flash")
    {
        REQUIRE(iapErasePage(pages) == IAP_INVALID_SECTOR);
        REQUIRE(callErasePage(pages, pages) == IAP_INVALID_SECTOR);
        REQUIRE(FLASH[FLASH_SIZE - 1] == 0x00);
    }

    SECTION("range reaching behind the flash erases nothing")
    {
        REQUIRE(callErasePage(pages - 1, pages) == IAP_INVALID_SECTOR);
        REQUIRE(FLASH[FLASH_SIZE - 1] == 0x00);
        REQUIRE(IAP_Emu_GetEraseCount(pages - 1) == 0);
    }

    SECTION("start behind end")
    {
        REQUIRE(callErasePage(testSector * 16 + 3, testSector * 16 + 2) == IAP_INVALID_COMMAND);
        REQUIRE(testRom()[3 * FLASH_PAGE_SIZE] == 0x00);
    }

    SECTION("an invalid call is no writing operation for the power cut")
    {
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
        REQUIRE(callErasePage(pages, pages) == IAP_INVALID_SECTOR);
        REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: power on after cut: flash kept, writes effective again, erase counters kept", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    uint8_t* rom = testRom();
    const unsigned int firstPage = testSector * 16;

    memset(data, 0x33, testSize);
    IAP_Init_Flash(0xFF);
    IAP_Emu_SetPartId(IAP_EMU_PART_ID_LPC1114_302);
    IAP_Emu_SetPageEraseSupported(false);
    IAP_Emu_SetStrictProgram(true);

    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);

    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
    REQUIRE(callPrepare(testSector, testSector) == 0);
    REQUIRE(callErase(testSector, testSector) == 0);
    REQUIRE(IAP_Emu_PowerCutOccurred());
    REQUIRE(rom[0] == 0x33);

    IAP_Emu_PowerOn();
    REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());

    // content, counters and settings are kept
    REQUIRE(rom[0] == 0x33);
    REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 1);
    unsigned int id = 0;
    REQUIRE(iapReadPartID(&id) == IAP_SUCCESS);
    REQUIRE(id == IAP_EMU_PART_ID_LPC1114_302);
    REQUIRE(iapErasePage(firstPage) == IAP_INVALID_COMMAND);

    // writes work again
    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0xFF);
    REQUIRE(IAP_Emu_GetEraseCount(firstPage) == 2);
    REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
    REQUIRE(rom[0] == 0x33);

    // without a cut the call only disarms
    IAP_Emu_PowerCutAfter(5, IAP_EMU_CUT_DROP);
    IAP_Emu_PowerOn();
    REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
    REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    IAP_Init_Flash(0xFF);
}

// Parameter checks of the hardware

TEST_CASE("IAP emulation: copy RAM to flash checks the parameters", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[4096];
    uint8_t* rom = testRom();

    memset(data, 0x44, sizeof(data));
    IAP_Init_Flash(0xFF);

    SECTION("valid counts")
    {
        REQUIRE(callProgram(rom, data, 256) == 0);
        REQUIRE(callProgram(rom, data, 512) == 0);
        REQUIRE(callProgram(rom, data, 1024) == 0);
        REQUIRE(callProgram(rom, data, 4096) == 0);
        REQUIRE(callProgram(rom + 2 * FLASH_PAGE_SIZE, data, 256) == 0);
    }

    SECTION("destination not on a 256 byte boundary")
    {
        REQUIRE(callProgram(rom + 4, data, 256) == IAP_DST_ADDR_ERROR);
        REQUIRE(callProgram(rom + 128, data, 256) == IAP_DST_ADDR_ERROR);
        REQUIRE(rom[4] == 0xFF);
    }

    SECTION("count is not 256, 512, 1024 or 4096")
    {
        REQUIRE(callProgram(rom, data, 0) == IAP_COUNT_ERROR);
        REQUIRE(callProgram(rom, data, 16) == IAP_COUNT_ERROR);
        REQUIRE(callProgram(rom, data, 255) == IAP_COUNT_ERROR);
        REQUIRE(callProgram(rom, data, 768) == IAP_COUNT_ERROR);
        REQUIRE(callProgram(rom, data, 2048) == IAP_COUNT_ERROR);
        REQUIRE(rom[0] == 0xFF);
    }

    SECTION("source not on a word boundary")
    {
        REQUIRE(callProgram(rom, data + 2, 256) == IAP_SRC_ADDR_ERROR);
        REQUIRE(callProgram(rom, data + 1, 256) == IAP_SRC_ADDR_ERROR);
        REQUIRE(rom[0] == 0xFF);
    }

    SECTION("destination outside of the flash")
    {
        uint8_t* end = FLASH_BASE_ADDRESS + FLASH_SIZE;

        REQUIRE(callProgram(end, data, 256) == IAP_DST_ADDR_NOT_MAPPED);
        REQUIRE(callProgram(end - 256, data, 512) == IAP_DST_ADDR_NOT_MAPPED); // reaches over the end
        REQUIRE(callProgram(end - 256, data, 256) == 0);                      // the last page
        REQUIRE(FLASH[FLASH_SIZE - 1] == 0x44);
    }

    SECTION("a refused call is no writing operation for the power cut")
    {
        IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
        REQUIRE(callProgram(rom + 4, data, 256) == IAP_DST_ADDR_ERROR);
        REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: sector erase outside of the flash", "[iap_emu]")
{
    const unsigned int sectors = FLASH_SIZE / FLASH_SECTOR_SIZE;

    IAP_Init_Flash(0x00);

    REQUIRE(callErase(sectors - 1, sectors - 1) == 0);
    REQUIRE(FLASH[FLASH_SIZE - 1] == 0xFF);

    IAP_Init_Flash(0x00);
    REQUIRE(callErase(sectors, sectors) == IAP_INVALID_SECTOR);
    REQUIRE(callErase(sectors - 1, sectors) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSector(sectors) == IAP_INVALID_SECTOR);
    REQUIRE(FLASH[FLASH_SIZE - 1] == 0x00); // nothing erased, not even the valid part
    REQUIRE(IAP_Emu_GetEraseCount(FLASH_SIZE / FLASH_PAGE_SIZE - 1) == 0);

    // the invalid calls are no writing operation for the power cut
    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
    REQUIRE(callErase(sectors, sectors) == IAP_INVALID_SECTOR);
    REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: strict mode needs PREPARE before every write", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    uint8_t* rom = testRom();

    memset(data, 0x55, testSize);
    IAP_Init_Flash(0xFF);

    SECTION("default mode does not check")
    {
        REQUIRE(callProgram(rom, data, testSize) == 0);
        REQUIRE(callErase(testSector, testSector) == 0);
        REQUIRE(callErasePage(testSector * 16, testSector * 16) == 0);
    }

    SECTION("program, erase and page erase without PREPARE")
    {
        IAP_Emu_SetStrictProgram(true);
        REQUIRE(callProgram(rom, data, testSize) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(rom[0] == 0xFF);
        REQUIRE(callErase(testSector, testSector) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(callErasePage(testSector * 16, testSector * 16) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(IAP_Emu_GetEraseCount(testSector * 16) == 0);
    }

    SECTION("PREPARE is valid for the next write only")
    {
        IAP_Emu_SetStrictProgram(true);
        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callProgram(rom, data, testSize) == 0);
        REQUIRE(rom[0] == 0x55);
        REQUIRE(callProgram(rom + FLASH_PAGE_SIZE, data, testSize) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(callErase(testSector, testSector) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
    }

    SECTION("PREPARE of another sector does not help")
    {
        IAP_Emu_SetStrictProgram(true);
        REQUIRE(callPrepare(testSector + 1, testSector + 1) == 0);
        REQUIRE(callProgram(rom, data, testSize) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(callPrepare(testSector, testSector + 1) == 0);
        REQUIRE(callErase(testSector, testSector + 1) == 0);
        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callErase(testSector, testSector + 1) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
    }

    SECTION("the library functions prepare")
    {
        IAP_Emu_SetStrictProgram(true);
        REQUIRE(iapEraseSector(testSector) == IAP_SUCCESS);
        REQUIRE(iapErasePage(testSector * 16) == IAP_SUCCESS);
        REQUIRE(iapProgram(rom, data, testSize) == IAP_SUCCESS);
        REQUIRE(iapProgram(rom + FLASH_PAGE_SIZE, data, testSize) == IAP_SUCCESS);
    }
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: sector erase with start behind end", "[iap_emu]")
{
    IAP_Init_Flash(0x00);
    IAP_Emu_SetStrictProgram(true);

    // checked before the PREPARE is used: the PREPARE stays valid for the next write
    REQUIRE(callPrepare(testSector, testSector + 1) == 0);
    REQUIRE(callErase(testSector + 1, testSector) == IAP_INVALID_COMMAND);
    REQUIRE(testRom()[0] == 0x00);
    REQUIRE(testRom()[FLASH_SECTOR_SIZE] == 0x00);
    REQUIRE(IAP_Emu_GetEraseCount(testSector * 16) == 0);
    REQUIRE(callErase(testSector, testSector) == 0);
    REQUIRE(testRom()[0] == 0xFF);

    // no writing operation for the power cut
    IAP_Emu_PowerCutAfter(1, IAP_EMU_CUT_DROP);
    REQUIRE(callErase(testSector + 1, testSector) == IAP_INVALID_COMMAND);
    REQUIRE_FALSE(IAP_Emu_PowerCutOccurred());
    IAP_Init_Flash(0xFF);
}

TEST_CASE("IAP emulation: PREPARE checks the sector range", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    const unsigned int sectors = FLASH_SIZE / FLASH_SECTOR_SIZE;

    memset(data, 0x55, testSize);
    IAP_Init_Flash(0xFF);
    IAP_Emu_SetStrictProgram(true);

    SECTION("sector behind the flash")
    {
        REQUIRE(callPrepare(sectors, sectors) == IAP_INVALID_SECTOR);
        REQUIRE(callPrepare(sectors - 1, sectors) == IAP_INVALID_SECTOR);
        REQUIRE(callPrepare(sectors - 1, sectors - 1) == 0);
    }

    SECTION("start behind end")
    {
        REQUIRE(callPrepare(testSector + 1, testSector) == IAP_INVALID_SECTOR);
    }

    SECTION("an invalid PREPARE prepares nothing, not even after a valid one")
    {
        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callPrepare(testSector + 1, testSector) == IAP_INVALID_SECTOR);
        REQUIRE(callProgram(testRom(), data, testSize) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(testRom()[0] == 0xFF);
    }
    IAP_Init_Flash(0xFF);
}

// Each writing call checks its parameters and the PREPARE first, then the injected failure (iap_fail_countdown) and
// only then writes and logs: a refused call does not use up the failure, the failure uses up the PREPARE.
TEST_CASE("IAP emulation: an injected failure comes after the parameter checks", "[iap_emu]")
{
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t data[testSize];
    const unsigned int sectors = FLASH_SIZE / FLASH_SECTOR_SIZE;
    uint8_t* rom = testRom();

    memset(data, 0x55, testSize);
    iap_program_log_count = 0;

    SECTION("copy RAM to flash")
    {
        IAP_Init_Flash(0xFF);
        IAP_Emu_SetStrictProgram(true);
        iap_fail_countdown = 1;
        REQUIRE(callProgram(rom + 4, data, testSize) == IAP_DST_ADDR_ERROR);
        REQUIRE(callProgram(rom, data, testSize) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(iap_fail_countdown == 1);

        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callProgram(rom, data, testSize) == IAP_BUSY);
        REQUIRE(iap_fail_countdown == 0);
        REQUIRE(rom[0] == 0xFF);
        REQUIRE(iap_program_log_count == 0);
        REQUIRE(callProgram(rom, data, testSize) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);

        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callProgram(rom, data, testSize) == 0);
        REQUIRE(rom[0] == 0x55);
        REQUIRE(iap_program_log_count == 1);
        REQUIRE(iap_program_log[0] == testSector * FLASH_SECTOR_SIZE);
    }

    SECTION("sector erase")
    {
        IAP_Init_Flash(0x00);
        IAP_Emu_SetStrictProgram(true);
        iap_fail_countdown = 1;
        REQUIRE(callErase(sectors, sectors) == IAP_INVALID_SECTOR);
        REQUIRE(callErase(testSector, testSector) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(iap_fail_countdown == 1);

        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callErase(testSector, testSector) == IAP_BUSY);
        REQUIRE(iap_fail_countdown == 0);
        REQUIRE(rom[0] == 0x00);
        REQUIRE(callErase(testSector, testSector) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);

        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callErase(testSector, testSector) == 0);
        REQUIRE(rom[0] == 0xFF);
    }

    SECTION("page erase")
    {
        const unsigned int pages = FLASH_SIZE / FLASH_PAGE_SIZE;

        IAP_Init_Flash(0x00);
        IAP_Emu_SetStrictProgram(true);
        iap_fail_countdown = 1;
        REQUIRE(callErasePage(pages, pages) == IAP_INVALID_SECTOR);
        REQUIRE(callErasePage(testSector * 16, testSector * 16) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);
        REQUIRE(iap_fail_countdown == 1);

        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callErasePage(testSector * 16, testSector * 16) == IAP_BUSY);
        REQUIRE(iap_fail_countdown == 0);
        REQUIRE(rom[0] == 0x00);
        REQUIRE(IAP_Emu_GetEraseCount(testSector * 16) == 0);
        REQUIRE(callErasePage(testSector * 16, testSector * 16) == IAP_SECTOR_NOT_PREPARED_FOR_WRITE_OPERATION);

        REQUIRE(callPrepare(testSector, testSector) == 0);
        REQUIRE(callErasePage(testSector * 16, testSector * 16) == 0);
        REQUIRE(rom[0] == 0xFF);
    }
    iap_fail_countdown = 0;
    iap_program_log_count = 0;
    IAP_Init_Flash(0xFF);
}
