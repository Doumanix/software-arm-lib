/*
 * Host tests of the in-application programming of the flash on the RP2350 (sblib/src/rp2350/iap.cpp) against the
 * flash simulation (sim/flash_sim.cpp).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "sblib/internal/iap.h"
#include "flash_sim.h"
#include "pico_sim.h"
#include "hardware/flash.h"
#include "pico/unique_id.h"

#include <algorithm>
#include <array>

#include <catch.hpp>

namespace
{

    constexpr uint32_t SectorSize = 4096; // FLASH_SECTOR_SIZE
    constexpr uint32_t PageSize = 256;    // FLASH_PAGE_SIZE
    constexpr uint32_t PagesPerSector = SectorSize / PageSize;
    constexpr uint8_t ErasedByte = 0xff;

    // Storage of the simulation (sim/flash_sim.cpp): sector 0 is firmware, the storage is sector 1 up to the end of
    // the simulated flash of PICO_FLASH_SIZE_BYTES (36864 bytes, 9 sectors)
    constexpr uint32_t FlashSize = PICO_FLASH_SIZE_BYTES;
    constexpr unsigned int FirstStorageSector = 1;
    constexpr unsigned int LastStorageSector = FlashSize / SectorSize - 1;
    constexpr unsigned int FirstStoragePage = FirstStorageSector * PagesPerSector;
    constexpr unsigned int LastStoragePage = FlashSize / PageSize - 1;
    constexpr uint32_t StorageSize = FlashSize - FirstStorageSector * SectorSize;

    // pico_get_unique_board_id() of the simulation (sim/pico/unique_id.h): the bytes 1, 2, ... 8
    constexpr uint32_t BoardIdSize = PICO_UNIQUE_BOARD_ID_SIZE_BYTES;
    // CHIP_ID of the simulation (sim/hardware/structs/sysinfo.h), not the value of a chip
    constexpr uint32_t SimulatedChipId = 0x2350;

    struct FlashFixture
    {
        alignas(4) std::array<uint8_t, StorageSize> data;
        uint8_t* const start = FLASH + FirstStorageSector * SectorSize;
        uint8_t* const end = FLASH + FlashSize;

        FlashFixture()
        {
            sim::reset();
            sim::resetFlash();
            data.fill(0x5a);
        }

        // The whole simulated flash is erased: nothing was programmed
        [[nodiscard]] static bool flashErased()
        {
            return std::all_of(FLASH, FLASH + FlashSize, [](const uint8_t v) { return v == ErasedByte; });
        }
    };

} // namespace

TEST_CASE_METHOD(FlashFixture, "IAP storage boundaries and whole range", "[iap]")
{
    REQUIRE(iapProgram(start - PageSize, data.data(), PageSize) == IAP_DST_ADDR_NOT_MAPPED);
    REQUIRE(iapProgram(end, data.data(), PageSize) == IAP_DST_ADDR_NOT_MAPPED);
    REQUIRE(iapProgram(end - PageSize, data.data(), 2 * PageSize) == IAP_DST_ADDR_NOT_MAPPED);
    REQUIRE(flashErased());
    REQUIRE(iapProgram(start, data.data(), PageSize) == IAP_SUCCESS);
    REQUIRE(iapProgram(end - PageSize, data.data(), PageSize) == IAP_SUCCESS);
    REQUIRE(std::equal(data.begin(), data.begin() + PageSize, start));
    REQUIRE(std::equal(data.begin(), data.begin() + PageSize, end - PageSize));
    REQUIRE(iapEraseSectorRange(FirstStorageSector, LastStorageSector) == IAP_SUCCESS);
    REQUIRE(flashErased());
    REQUIRE(iapProgram(start, data.data(), data.size()) == IAP_SUCCESS);
    REQUIRE(std::equal(data.begin(), data.end(), start));
}

TEST_CASE_METHOD(FlashFixture, "IAP rejects alignment count and flash source", "[iap]")
{
    REQUIRE(iapProgram(start + 1, data.data(), PageSize) == IAP_DST_ADDR_ERROR);
    REQUIRE(iapProgram(start, data.data() + 1, PageSize) == IAP_SRC_ADDR_ERROR);
    REQUIRE(iapProgram(start, data.data(), 0) == IAP_COUNT_ERROR);
    REQUIRE(iapProgram(start, data.data(), PageSize + 1) == IAP_COUNT_ERROR);
    REQUIRE(iapProgram(start, FLASH, PageSize) == IAP_SRC_ADDR_ERROR);
    REQUIRE(iapProgram(start, end - PageSize, PageSize) == IAP_SRC_ADDR_ERROR);
    REQUIRE(flashErased());
    REQUIRE(sim::interruptsEnabled());
}

TEST_CASE_METHOD(FlashFixture, "IAP erase boundaries reject firmware and reversed ranges", "[iap]")
{
    REQUIRE(iapEraseSector(FirstStorageSector - 1) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSector(LastStorageSector + 1) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSectorRange(FirstStorageSector + 2, FirstStorageSector + 1) == IAP_INVALID_SECTOR);
    REQUIRE(iapEraseSectorRange(FirstStorageSector, LastStorageSector + 1) == IAP_INVALID_SECTOR);
    REQUIRE(iapErasePage(FirstStoragePage - 1) == IAP_INVALID_SECTOR);
    REQUIRE(iapErasePage(LastStoragePage + 1) == IAP_INVALID_SECTOR);
    REQUIRE(iapErasePageRange(FirstStoragePage + 1, FirstStoragePage) == IAP_INVALID_SECTOR);
    REQUIRE(sim::eraseCalls == 0);
}

TEST_CASE_METHOD(FlashFixture, "IAP page RMW preserves every neighbour across two sectors", "[iap]")
{
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>(i / PageSize);
    }
    REQUIRE(iapProgram(start, data.data(), data.size()) == IAP_SUCCESS);
    // The last page of the first storage sector and the first page of the next one
    constexpr unsigned int LastPageOfSector = FirstStoragePage + PagesPerSector - 1;
    REQUIRE(iapErasePageRange(LastPageOfSector, LastPageOfSector + 1) == IAP_SUCCESS);
    auto expected = data;
    const auto firstErased = expected.begin() + (PagesPerSector - 1) * PageSize;
    std::fill(firstErased, firstErased + 2 * PageSize, ErasedByte);
    REQUIRE(std::equal(expected.begin(), expected.end(), start));
    REQUIRE(sim::eraseCalls == 2); // the flash erases whole sectors: both sectors
    REQUIRE(iapErasePage(FirstStoragePage) == IAP_SUCCESS);
    std::fill(expected.begin(), expected.begin() + PageSize, ErasedByte);
    REQUIRE(std::equal(expected.begin(), expected.end(), start));
    REQUIRE(iapErasePage(LastStoragePage) == IAP_SUCCESS);
    std::fill(expected.end() - PageSize, expected.end(), ErasedByte);
    REQUIRE(std::equal(expected.begin(), expected.end(), start));
}

TEST_CASE_METHOD(FlashFixture, "IAP reports erase and program verification failures", "[iap]")
{
    sim::failProgram = true;
    REQUIRE(iapProgram(start, data.data(), PageSize) == IAP_COMPARE_ERROR);
    REQUIRE(sim::interruptsEnabled());
    sim::failErase = true;
    REQUIRE(iapEraseSector(FirstStorageSector) == IAP_SECTOR_NOT_BLANK);
    REQUIRE(iapErasePage(FirstStoragePage) == IAP_SECTOR_NOT_BLANK);
    REQUIRE(sim::interruptsEnabled());
    sim::failErase = false;
    REQUIRE(iapErasePage(FirstStoragePage) == IAP_SUCCESS);
    REQUIRE(iapProgram(start + PageSize, data.data(), PageSize) == IAP_COMPARE_ERROR);
    REQUIRE(iapErasePage(FirstStoragePage) == IAP_COMPARE_ERROR);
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
        REQUIRE(iapEraseSector(FirstStorageSector) == IAP_SUCCESS);
        REQUIRE(sim::interruptsEnabled() == enabled);
        REQUIRE(iapProgram(start, data.data(), PageSize) == IAP_SUCCESS);
        REQUIRE(sim::interruptsEnabled() == enabled);
        REQUIRE(iapErasePage(FirstStoragePage + 1) == IAP_SUCCESS);
        REQUIRE(sim::interruptsEnabled() == enabled);
        sim::failProgram = true; // into the erased page: a program that changes nothing can't fail its compare
        REQUIRE(iapProgram(start + PageSize, data.data(), PageSize) == IAP_COMPARE_ERROR);
        REQUIRE(sim::interruptsEnabled() == enabled);
        sim::failErase = true;
        REQUIRE(iapEraseSector(FirstStorageSector) == IAP_SECTOR_NOT_BLANK);
        REQUIRE(sim::interruptsEnabled() == enabled);
    }
}

TEST_CASE_METHOD(FlashFixture, "IAP UserEeprom erase then program replaces old data", "[iap]")
{
    constexpr uint32_t WriteSize = 1024;
    uint8_t* const sector = end - SectorSize; // UserEeprom::flashSectorAddress()
    REQUIRE(iapEraseSector(LastStorageSector) == IAP_SUCCESS);
    data.fill(0);
    for (uint32_t offset = 0; offset < SectorSize; offset += WriteSize)
    {
        REQUIRE(iapProgram(sector + offset, data.data() + offset, WriteSize) == IAP_SUCCESS);
    }
    data.fill(0xa5);
    REQUIRE(iapProgram(sector, data.data(), SectorSize) == IAP_COMPARE_ERROR);
    REQUIRE(sector[0] == 0); // the flash model cannot program zero bits back to one
    REQUIRE(iapEraseSector(LastStorageSector) == IAP_SUCCESS);
    for (uint32_t offset = 0; offset < SectorSize; offset += WriteSize)
    {
        REQUIRE(iapProgram(sector + offset, data.data() + offset, WriteSize) == IAP_SUCCESS);
    }
    REQUIRE(std::equal(data.begin(), data.begin() + SectorSize, sector));
    REQUIRE(std::all_of(FLASH, sector, [](const uint8_t v) { return v == ErasedByte; }));
}

TEST_CASE_METHOD(FlashFixture, "IAP address conversions and device identity", "[iap]")
{
    REQUIRE(iapFlashSize() == FlashSize);
    REQUIRE(iapAddressOfSector(FirstStorageSector) == start);
    REQUIRE(iapAddressOfPage(LastStoragePage) == end - PageSize);
    REQUIRE(iapSectorOfAddress(end - 1) == LastStorageSector);
    REQUIRE(iapPageOfAddress(end - 1) == LastStoragePage);
    // iapReadPartID() returns CHIP_ID of SYSINFO, here the value of the simulation
    uint32_t partId = 0;
    REQUIRE(iapReadPartID(&partId) == IAP_SUCCESS);
    REQUIRE(partId == SimulatedChipId);
    // iapReadUID(): the unique board id, the remaining bytes 0
    uint8_t uid[IAP_UID_LENGTH];
    REQUIRE(iapReadUID(uid) == IAP_SUCCESS);
    for (uint32_t i = 0; i < IAP_UID_LENGTH; ++i)
    {
        uint8_t expected = 0;
        if (i < BoardIdSize)
        {
            expected = i + 1;
        }
        REQUIRE(uid[i] == expected);
    }
}
