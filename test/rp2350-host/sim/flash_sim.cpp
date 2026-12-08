/*
 * Flash sector/page model with one-way programming, injected failures and power failures.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */
#include "flash_sim.h"
#include "pico_sim.h"
#include "hardware/flash.h"
#include <cstring>
#include <stdexcept>

alignas(4096) uint8_t FLASH[PICO_FLASH_SIZE_BYTES];
// Sector 0 is firmware. The storage is 32 KiB (the default of the product) and ends with the XIP array, like in
// the product, so the sector of the legacy user EEPROM is the last sector of the array.
asm(".global __sblib_storage_start\n.set __sblib_storage_start, FLASH + 4096\n"
    ".global __sblib_storage_end\n.set __sblib_storage_end, FLASH + 36864\n");
namespace
{
    constexpr uint32_t SectorSize = 4096;
    constexpr uint8_t PatternByte = 0x5A;

    uint32_t eraseCounts[PICO_FLASH_SIZE_BYTES / SectorSize];
    uint32_t cutRemaining = 0;
    sim::Cut cutMode = sim::Cut::Drop;
    uint32_t cutBytes = 0; //!< bytes of a program call hit by Cut::Half, 0: half of the range
    bool cutOccurred = false;
    uint32_t failMask = 0;
    uint32_t failCallNumber = 0;

    enum class Hit
    {
        Full, //!< the call runs as usual
        Cut,  //!< the power fails during this call
        Dead  //!< the power failed before, the call has no effect
    };

    void check(const uint32_t offset, const size_t count, const uint32_t alignment)
    {
        if (sim::interruptsEnabled() || count == 0 || offset % alignment != 0 || count % alignment != 0 ||
            offset >= PICO_FLASH_SIZE_BYTES || count > PICO_FLASH_SIZE_BYTES - offset)
        {
            throw std::logic_error("flash SDK contract violated");
        }
    }

    Hit enter(const bool erase, const uint32_t offset, const size_t count)
    {
        sim::log.push_back({erase, offset, static_cast<uint32_t>(count), !cutOccurred});
        if (cutOccurred)
        {
            return Hit::Dead;
        }
        if (cutRemaining != 0 && --cutRemaining == 0)
        {
            cutOccurred = true;
            return Hit::Cut;
        }
        return Hit::Full;
    }

    // The call counts for failCalls(): true if its verification fails like with failErase/failProgram
    bool failsThisCall()
    {
        ++failCallNumber;
        return failCallNumber <= 32 && ((failMask >> (failCallNumber - 1)) & 1) != 0;
    }

    // The call touches the bad sector, see sim::badSector
    bool touchesBadSector(const uint32_t offset, const size_t count)
    {
        return sim::badSector >= 0 && offset / SectorSize <= static_cast<uint32_t>(sim::badSector) &&
               static_cast<uint32_t>(sim::badSector) <= (offset + count - 1) / SectorSize;
    }

    void countErase(const uint32_t offset, const size_t count)
    {
        for (uint32_t sector = offset / SectorSize; sector <= (offset + count - 1) / SectorSize; ++sector)
        {
            ++eraseCounts[sector];
        }
    }
} // namespace
namespace sim
{
    bool failErase = false;
    bool failProgram = false;
    int badSector = -1;
    uint32_t eraseCalls = 0;
    uint32_t programCalls = 0;
    uint32_t programOnDirty = 0;
    std::vector<FlashCall> log;
    uint32_t sectorErases(const uint32_t sector)
    {
        return eraseCounts[sector];
    }
    void failCalls(const uint32_t mask)
    {
        failMask = mask;
        failCallNumber = 0;
    }
    void powerCutAfter(const uint32_t n, const Cut mode, const uint32_t bytes)
    {
        cutRemaining = n;
        cutMode = mode;
        cutBytes = bytes;
        cutOccurred = false;
    }
    bool powerCutOccurred()
    {
        return cutOccurred;
    }
    void restart()
    {
        cutRemaining = 0;
        cutOccurred = false;
    }
    void resetFlash()
    {
        memset(FLASH, 0xff, PICO_FLASH_SIZE_BYTES);
        failErase = false;
        failProgram = false;
        badSector = -1;
        eraseCalls = 0;
        programCalls = 0;
        programOnDirty = 0;
        log.clear();
        memset(eraseCounts, 0, sizeof(eraseCounts));
        failCalls(0);
        restart();
    }
} // namespace sim
void flash_range_erase(const uint32_t offset, const size_t count)
{
    check(offset, count, 4096);
    ++sim::eraseCalls;
    size_t done = count;
    const bool failCall = failsThisCall() || touchesBadSector(offset, count);
    switch (enter(true, offset, count))
    {
        case Hit::Dead:
            return;
        case Hit::Cut:
            if (cutMode == sim::Cut::Drop)
            {
                return;
            }
            if (cutMode == sim::Cut::Pattern)
            {
                countErase(offset, count);
                memset(FLASH + offset, PatternByte, count);
                return;
            }
            done = count / 2;
            break;
        case Hit::Full:
            break;
    }
    countErase(offset, count);
    memset(FLASH + offset, 0xff, done);
    if (sim::failErase || failCall)
    {
        FLASH[offset] = 0;
    }
}
void flash_range_program(const uint32_t offset, const uint8_t* data, const size_t count)
{
    check(offset, count, 256);
    ++sim::programCalls;
    size_t done = count;
    const bool failCall = failsThisCall() || touchesBadSector(offset, count);
    switch (enter(false, offset, count))
    {
        case Hit::Dead:
            return;
        case Hit::Cut:
            if (cutMode == sim::Cut::Drop)
            {
                return;
            }
            if (cutMode == sim::Cut::Pattern)
            {
                memset(FLASH + offset, PatternByte, count);
                return;
            }
            done = count / 2;
            if ((cutBytes != 0) && (cutBytes < count))
            {
                done = cutBytes;
            }
            break;
        case Hit::Full:
            break;
    }
    // programming only clears bits: a failed program leaves the first byte it would change as it is
    bool failing = sim::failProgram || failCall;
    for (size_t i = 0; i < done; ++i)
    {
        if (FLASH[offset + i] != 0xff)
        {
            ++sim::programOnDirty;
        }
        const uint8_t programmed = FLASH[offset + i] & data[i];
        if (failing && (programmed != FLASH[offset + i]))
        {
            failing = false;
            continue;
        }
        FLASH[offset + i] = programmed;
    }
}
