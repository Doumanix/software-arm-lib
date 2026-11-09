/*
 * Host tests of the unchanged RP flash implementation.
 *
 * @author Doumanix <doumanix@gmx.de> Copyright (c) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "flash_sim.h"
#include <rp2350/iap.cpp>
#include <algorithm>
#include <array>
#include <catch.hpp>

namespace
{
    struct FlashFixture
    {
        alignas(4) std::array<uint8_t, 32768> data;
        FlashFixture()
        {
            sim::reset();
            sim::resetFlash();
            data.fill(0x5a);
        }
        uint8_t* start = FLASH + 4096; // storage: sectors 1 ... 8, pages 16 ... 143
        uint8_t* end = FLASH + 36864;
    };
} // namespace
TEST_CASE_METHOD(FlashFixture, "IAP storage boundaries and whole range", "[iap]")
{
    REQUIRE(iapProgram(start, data.data(), 256) == IAP_SUCCESS);
    REQUIRE(iapProgram(end - 256, data.data(), 256) == IAP_SUCCESS);
    REQUIRE(iapProgram(start - 256, data.data(), 256) == IAP_DST_ADDR_NOT_MAPPED);
    REQUIRE(iapProgram(end, data.data(), 256) == IAP_DST_ADDR_NOT_MAPPED);
    REQUIRE(iapProgram(end - 256, data.data(), 512) == IAP_DST_ADDR_NOT_MAPPED);
    REQUIRE(iapEraseSectorRange(1, 8) == IAP_SUCCESS);
    REQUIRE(iapProgram(start, data.data(), data.size()) == IAP_SUCCESS);
    REQUIRE(std::equal(data.begin(), data.end(), start));
    REQUIRE(sim::programCalls == 3);
}
TEST_CASE_METHOD(FlashFixture, "IAP rejects alignment count and flash source", "[iap]")
{
    REQUIRE(iapProgram(start + 1, data.data(), 256) == IAP_DST_ADDR_ERROR);
    REQUIRE(iapProgram(start, data.data() + 1, 256) == IAP_SRC_ADDR_ERROR);
    REQUIRE(iapProgram(start, data.data(), 0) == IAP_COUNT_ERROR);
    REQUIRE(iapProgram(start, data.data(), 257) == IAP_COUNT_ERROR);
    REQUIRE(iapProgram(start, FLASH, 256) == IAP_SRC_ADDR_ERROR);
    REQUIRE(iapProgram(start, end - 256, 256) == IAP_SRC_ADDR_ERROR);
    REQUIRE(sim::programCalls == 0);
    REQUIRE(sim::interruptsEnabled());
}
TEST_CASE_METHOD(FlashFixture, "IAP erase boundaries reject firmware and reversed ranges", "[iap]")
{
    REQUIRE(iapEraseSector(0) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSector(9) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSectorRange(3, 2) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSectorRange(1, 9) == IAP_INVALID_SECTOR);
    REQUIRE(iapErasePage(15) == IAP_INVALID_SECTOR);
    REQUIRE(iapErasePage(144) == IAP_INVALID_SECTOR);
    REQUIRE(iapErasePageRange(17, 16) == IAP_INVALID_SECTOR);
    REQUIRE(sim::eraseCalls == 0);
}
TEST_CASE_METHOD(FlashFixture, "IAP page RMW preserves every neighbour across two sectors", "[iap]")
{
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>(i / 256);
    }
    REQUIRE(iapProgram(start, data.data(), data.size()) == IAP_SUCCESS);
    REQUIRE(iapErasePageRange(31, 32) == IAP_SUCCESS);
    auto expected = data;
    std::fill(expected.begin() + 15 * 256, expected.begin() + 17 * 256, 0xff);
    REQUIRE(std::equal(expected.begin(), expected.end(), start));
    REQUIRE(sim::eraseCalls == 2);
    REQUIRE(sim::programCalls == 31);
    REQUIRE(iapErasePage(16) == IAP_SUCCESS);
    std::fill(expected.begin(), expected.begin() + 256, 0xff);
    REQUIRE(std::equal(expected.begin(), expected.end(), start));
    REQUIRE(iapErasePage(143) == IAP_SUCCESS);
    std::fill(expected.end() - 256, expected.end(), 0xff);
    REQUIRE(std::equal(expected.begin(), expected.end(), start));
}
TEST_CASE_METHOD(FlashFixture, "IAP reports erase and program verification failures", "[iap]")
{
    sim::failProgram = true;
    REQUIRE(iapProgram(start, data.data(), 256) == IAP_COMPARE_ERROR);
    REQUIRE(sim::interruptsEnabled());
    sim::failErase = true;
    REQUIRE(iapEraseSector(1) == IAP_SECTOR_NOT_BLANK);
    REQUIRE(iapErasePage(16) == IAP_SECTOR_NOT_BLANK);
    REQUIRE(sim::interruptsEnabled());
    sim::failErase = false;
    REQUIRE(iapErasePage(16) == IAP_SUCCESS);
    REQUIRE(iapProgram(start + 256, data.data(), 256) == IAP_COMPARE_ERROR);
    REQUIRE(iapErasePage(16) == IAP_COMPARE_ERROR);
}
TEST_CASE_METHOD(FlashFixture, "IAP preserves enabled and disabled IRQ state including failures", "[iap]")
{
    for (const bool enabled: {true, false})
    {
        sim::resetFlash();
        if (!enabled)
        {
            disable_interrupts();
        }
        REQUIRE(iapEraseSector(1) == IAP_SUCCESS);
        REQUIRE(sim::interruptsEnabled() == enabled);
        REQUIRE(iapProgram(start, data.data(), 256) == IAP_SUCCESS);
        REQUIRE(sim::interruptsEnabled() == enabled);
        REQUIRE(iapErasePage(17) == IAP_SUCCESS);
        REQUIRE(sim::interruptsEnabled() == enabled);
        sim::failProgram = true;
        REQUIRE(iapProgram(start, data.data(), 256) == IAP_COMPARE_ERROR);
        REQUIRE(sim::interruptsEnabled() == enabled);
        sim::failErase = true;
        REQUIRE(iapEraseSector(1) == IAP_SECTOR_NOT_BLANK);
        REQUIRE(sim::interruptsEnabled() == enabled);
    }
}
TEST_CASE_METHOD(FlashFixture, "IAP UserEeprom erase then program replaces old data", "[iap]")
{
    uint8_t* const sector = end - 4096; // UserEeprom::flashSectorAddress()
    REQUIRE(iapEraseSector(8) == IAP_SUCCESS);
    data.fill(0);
    for (uint32_t offset = 0; offset < 4096; offset += 1024)
    {
        REQUIRE(iapProgram(sector + offset, data.data() + offset, 1024) == IAP_SUCCESS);
    }
    data.fill(0xa5);
    REQUIRE(iapProgram(sector, data.data(), 4096) == IAP_COMPARE_ERROR);
    REQUIRE(sector[0] == 0); // the flash model cannot program zero bits back to one
    REQUIRE(iapEraseSector(8) == IAP_SUCCESS);
    for (uint32_t offset = 0; offset < 4096; offset += 1024)
    {
        REQUIRE(iapProgram(sector + offset, data.data() + offset, 1024) == IAP_SUCCESS);
    }
    REQUIRE(std::equal(data.begin(), data.begin() + 4096, sector));
    REQUIRE(std::all_of(FLASH, sector, [](const uint8_t v) { return v == 0xff; }));
}
TEST_CASE_METHOD(FlashFixture, "IAP address conversions and device identity", "[iap]")
{
    REQUIRE(iapFlashSize() == 36864);
    REQUIRE(iapAddressOfSector(1) == start);
    REQUIRE(iapAddressOfPage(143) == end - 256);
    REQUIRE(iapSectorOfAddress(end - 1) == 8);
    REQUIRE(iapPageOfAddress(end - 1) == 143);
    uint32_t partId = 0;
    REQUIRE(iapReadPartID(&partId) == IAP_SUCCESS);
    REQUIRE(partId == 0x2350);
    uint8_t uid[IAP_UID_LENGTH];
    REQUIRE(iapReadUID(uid) == IAP_SUCCESS);
    for (uint32_t i = 0; i < IAP_UID_LENGTH; ++i)
    {
        uint8_t expected = 0;
        if (i < 8)
        {
            expected = i + 1;
        }
        REQUIRE(uid[i] == expected);
    }
}
TEST_CASE_METHOD(FlashFixture, "Flash simulation cut in a program, dead until restart", "[iap][cut]")
{
    // the erase of call 1 runs, the program of call 2 is cut
    for (const sim::Cut mode: {sim::Cut::Drop, sim::Cut::Half, sim::Cut::Pattern})
    {
        sim::resetFlash();
        std::fill(start, start + 4096, 0x11);
        data.fill(0x3c);
        sim::powerCutAfter(2, mode);
        REQUIRE(iapEraseSector(1) == IAP_SUCCESS); // call 1 runs
        REQUIRE_FALSE(sim::powerCutOccurred());
        REQUIRE(iapProgram(start, data.data(), 256) == IAP_COMPARE_ERROR); // call 2 is cut
        REQUIRE(sim::powerCutOccurred());
        if (mode == sim::Cut::Drop)
        {
            REQUIRE(start[0] == 0xff);
        }
        else if (mode == sim::Cut::Half)
        {
            REQUIRE(start[0] == 0x3c);
            REQUIRE(start[127] == 0x3c);
            REQUIRE(start[128] == 0xff);
        }
        else
        {
            REQUIRE(start[0] == 0x5a);
            REQUIRE(start[255] == 0x5a);
            REQUIRE(start[256] == 0xff);
        }
        // dead: nothing has an effect, the calls are logged
        std::fill(start + 4096, start + 8192, 0x22);
        REQUIRE(iapEraseSector(2) == IAP_SECTOR_NOT_BLANK);
        REQUIRE(start[4096] == 0x22);
        REQUIRE(sim::log.size() == 3);
        REQUIRE_FALSE(sim::log[2].effective);
        sim::restart();
        REQUIRE(iapEraseSector(2) == IAP_SUCCESS);
        REQUIRE(start[4096] == 0xff);
        REQUIRE(sim::sectorErases(1) == 1);
        REQUIRE(sim::sectorErases(2) == 1);
        REQUIRE(sim::interruptsEnabled());
    }
}
TEST_CASE_METHOD(FlashFixture, "Flash simulation cut in an erase", "[iap][cut]")
{
    for (const sim::Cut mode: {sim::Cut::Drop, sim::Cut::Half, sim::Cut::Pattern})
    {
        sim::resetFlash();
        std::fill(start, start + 4096, 0x11);
        sim::powerCutAfter(1, mode);
        REQUIRE(iapEraseSector(1) == IAP_SECTOR_NOT_BLANK);
        uint32_t erased = 0;
        for (uint32_t i = 0; i < 4096; ++i)
        {
            erased += start[i] == 0xff;
        }
        const uint32_t expected[] = {0, 2048, 0};
        REQUIRE(erased == expected[static_cast<int>(mode)]);
        const uint8_t first[] = {0x11, 0xff, 0x5a};
        REQUIRE(start[0] == first[static_cast<int>(mode)]);
    }
}
TEST_CASE_METHOD(FlashFixture, "Flash simulation fails selected calls", "[iap][cut]")
{
    sim::failCalls(0x5); // the 1st and the 3rd erase or program call
    REQUIRE(iapEraseSector(1) == IAP_SECTOR_NOT_BLANK);
    REQUIRE(iapEraseSector(1) == IAP_SUCCESS);
    REQUIRE(iapProgram(start, data.data(), 256) == IAP_COMPARE_ERROR);
    REQUIRE(iapEraseSector(1) == IAP_SUCCESS); // the 4th
    REQUIRE(iapProgram(start, data.data(), 256) == IAP_SUCCESS);
    REQUIRE(sim::log.size() == 5);
    REQUIRE(sim::programOnDirty == 0);
    sim::failCalls(0);
    REQUIRE(iapEraseSector(1) == IAP_SUCCESS);
}
