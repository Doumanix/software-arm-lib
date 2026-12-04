/*
 *  test_flash_sim.cpp - Host tests of the flash simulation of the RP2350 host tests (sim/flash_sim.cpp):
 *                       power failure during an erase or a program call, calls that fail their verification.
 *                       The simulation is driven by its user in the product, the IAP functions (rp2350/iap.cpp).
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */
#include "sblib/internal/iap.h"
#include "flash_sim.h"
#include "pico_sim.h"

#include <algorithm>
#include <array>

#include <catch.hpp>

namespace
{

    constexpr uint32_t SectorSize = 4096;   // FLASH_SECTOR_SIZE
    constexpr uint32_t PageSize = 256;      // FLASH_PAGE_SIZE
    constexpr unsigned int FirstSector = 1; // first sector of the storage of the simulation, sector 0 is firmware
    constexpr uint8_t ErasedByte = 0xff;
    constexpr uint8_t PatternByte = 0x5a; // a range hit by Cut::Pattern reads it (sim/flash_sim.h)
    constexpr uint8_t DataByte = 0x3c;    // programmed by a test
    constexpr uint8_t OldByte = 0x11;     // in the flash before an erase
    constexpr uint8_t OtherByte = 0x22;   // in the flash of the next sector

    struct FlashSimFixture
    {
        alignas(4) std::array<uint8_t, SectorSize> data;
        uint8_t* const start = FLASH + FirstSector * SectorSize;

        FlashSimFixture()
        {
            sim::reset();
            sim::resetFlash();
            data.fill(PatternByte);
        }
    };

} // namespace

TEST_CASE_METHOD(FlashSimFixture, "Flash simulation cut in a program, dead until restart", "[flash_sim]")
{
    // the erase of call 1 runs, the program of call 2 is cut
    for (const sim::Cut mode: {sim::Cut::Drop, sim::Cut::Half, sim::Cut::Pattern})
    {
        sim::resetFlash();
        std::fill(start, start + SectorSize, OldByte);
        data.fill(DataByte);
        sim::powerCutAfter(2, mode);
        REQUIRE(iapEraseSector(FirstSector) == IAP_SUCCESS); // call 1 runs
        REQUIRE_FALSE(sim::powerCutOccurred());
        REQUIRE(iapProgram(start, data.data(), PageSize) == IAP_COMPARE_ERROR); // call 2 is cut
        REQUIRE(sim::powerCutOccurred());
        if (mode == sim::Cut::Drop)
        {
            REQUIRE(start[0] == ErasedByte);
        }
        else if (mode == sim::Cut::Half)
        {
            REQUIRE(start[0] == DataByte);
            REQUIRE(start[PageSize / 2 - 1] == DataByte);
            REQUIRE(start[PageSize / 2] == ErasedByte);
        }
        else
        {
            REQUIRE(start[0] == PatternByte);
            REQUIRE(start[PageSize - 1] == PatternByte);
            REQUIRE(start[PageSize] == ErasedByte);
        }
        // dead: nothing has an effect, the calls are logged
        uint8_t* const secondSector = start + SectorSize;
        std::fill(secondSector, secondSector + SectorSize, OtherByte);
        REQUIRE(iapEraseSector(FirstSector + 1) == IAP_SECTOR_NOT_BLANK);
        REQUIRE(secondSector[0] == OtherByte);
        REQUIRE(sim::log.size() == 3);
        REQUIRE_FALSE(sim::log[2].effective);
        sim::restart();
        REQUIRE(iapEraseSector(FirstSector + 1) == IAP_SUCCESS);
        REQUIRE(secondSector[0] == ErasedByte);
        REQUIRE(sim::sectorErases(FirstSector) == 1);
        REQUIRE(sim::sectorErases(FirstSector + 1) == 1);
        REQUIRE(sim::interruptsEnabled());
    }
}

TEST_CASE_METHOD(FlashSimFixture, "Flash simulation cut in an erase", "[flash_sim]")
{
    for (const sim::Cut mode: {sim::Cut::Drop, sim::Cut::Half, sim::Cut::Pattern})
    {
        sim::resetFlash();
        std::fill(start, start + SectorSize, OldByte);
        sim::powerCutAfter(1, mode);
        REQUIRE(iapEraseSector(FirstSector) == IAP_SECTOR_NOT_BLANK);
        uint32_t erased = 0;
        for (uint32_t i = 0; i < SectorSize; ++i)
        {
            erased += start[i] == ErasedByte;
        }
        // Drop: nothing erased, Half: the first half, Pattern: the sector reads PatternByte
        const uint32_t expectedErased[] = {0, SectorSize / 2, 0};
        REQUIRE(erased == expectedErased[static_cast<int>(mode)]);
        const uint8_t expectedFirst[] = {OldByte, ErasedByte, PatternByte};
        REQUIRE(start[0] == expectedFirst[static_cast<int>(mode)]);
    }
}

TEST_CASE_METHOD(FlashSimFixture, "Flash simulation fails selected calls", "[flash_sim]")
{
    sim::failCalls(0x5); // the 1st and the 3rd erase or program call
    REQUIRE(iapEraseSector(FirstSector) == IAP_SECTOR_NOT_BLANK);
    REQUIRE(iapEraseSector(FirstSector) == IAP_SUCCESS);
    REQUIRE(iapProgram(start, data.data(), PageSize) == IAP_COMPARE_ERROR);
    REQUIRE(iapEraseSector(FirstSector) == IAP_SUCCESS); // the 4th
    REQUIRE(iapProgram(start, data.data(), PageSize) == IAP_SUCCESS);
    REQUIRE(sim::log.size() == 5);
    REQUIRE(sim::programOnDirty == 0);
    sim::failCalls(0);
    REQUIRE(iapEraseSector(FirstSector) == IAP_SUCCESS);
}
