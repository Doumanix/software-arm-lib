/*
 *  userEepromFlash.cpp - Non-volatile memory in the flash with a cache of one page.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/eib/userEepromFlash.h>
#include <sblib/internal/iap.h>
#include <sblib/utils.h>
#include <algorithm>
#include <atomic>
#include <cstring>

UserEepromFlash::UserEepromFlash(const uint32_t size, FlashPageCache& cache) :
    UserEepromBackend(size),
    cache(cache),
    flashStart(iapFlashSize() - FLASH_SECTOR_SIZE),
    marker(true)
{
    reload();
}

UserEepromFlash::UserEepromFlash(const uint32_t size, FlashPageCache& cache, const uint32_t flashOffset) :
    UserEepromBackend(size),
    cache(cache),
    flashStart(flashOffset),
    marker(false)
{
    if (((flashOffset % FLASH_PAGE_SIZE) != 0) || (flashOffset + size > iapFlashSize()))
    {
        fatalError();
    }
    reload();
}

uint8_t* UserEepromFlash::flashAddress(const uint32_t offset) const
{
    return FLASH_BASE_ADDRESS + flashStart + offset;
}

bool UserEepromFlash::isCached(const uint32_t page) const
{
    return (cache.owner == this) && (cache.page == page);
}

void UserEepromFlash::reload()
{
    if (cache.owner == this)
    {
        cache.owner = nullptr;
        cache.dirty = false;
    }
    valid = !marker || (*flashAddress(size() - 1) != 0xff);
}

void UserEepromFlash::read(uint32_t offset, uint8_t* buffer, uint32_t length) const
{
    while (length > 0)
    {
        const uint32_t page = offset / FLASH_PAGE_SIZE;
        const uint32_t pos = offset % FLASH_PAGE_SIZE;
        const uint32_t count = std::min(length, FLASH_PAGE_SIZE - pos);
        if (isCached(page))
        {
            memcpy(buffer, cache.data + pos, count);
        }
        else if (valid)
        {
            memcpy(buffer, flashAddress(offset), count);
        }
        else
        {
            memset(buffer, 0, count);
        }
        offset += count;
        buffer += count;
        length -= count;
    }
}

bool UserEepromFlash::write(uint32_t offset, const uint8_t* buffer, uint32_t length)
{
    bool changed = false;
    while (length > 0)
    {
        const uint32_t page = offset / FLASH_PAGE_SIZE;
        const uint32_t pos = offset % FLASH_PAGE_SIZE;
        const uint32_t count = std::min(length, FLASH_PAGE_SIZE - pos);
        if (!isCached(page))
        {
            if (cache.dirty)
            {
                if (flashGuard)
                {
                    flashGuard->pauseForFlash();
                }
                const bool written = cache.owner->writeBack(); // maybe the page of another backend
                if (flashGuard)
                {
                    flashGuard->resumeAfterFlash();
                }
                if (!written)
                {
                    fatalError(); // the cache is needed for the new page, the error can't be reported
                }
            }
            load(page);
        }
        if (memcmp(cache.data + pos, buffer, count) != 0)
        {
            memcpy(cache.data + pos, buffer, count);
            cache.dirty = true;
            changed = true;
        }
        offset += count;
        buffer += count;
        length -= count;
    }
    return changed;
}

bool UserEepromFlash::flush()
{
    if ((cache.owner != this) || !cache.dirty)
    {
        return true;
    }
    return writeBack();
}

void UserEepromFlash::load(const uint32_t page)
{
    cache.owner = nullptr; // the bus interrupt may read meanwhile, from the flash then
    std::atomic_signal_fence(std::memory_order_seq_cst); // the compiler must not move the store behind the copy
    if (valid)
    {
        memcpy(cache.data, flashAddress(page * FLASH_PAGE_SIZE), FLASH_PAGE_SIZE);
    }
    else
    {
        memset(cache.data, 0, FLASH_PAGE_SIZE);
    }
    cache.page = page;
    cache.dirty = false;
    std::atomic_signal_fence(std::memory_order_seq_cst); // the page is complete before the interrupt sees it
    cache.owner = this;
}

bool UserEepromFlash::writeBack()
{
    if (!valid)
    {
        return format();
    }

    if (iapErasePage(iapPageOfAddress(flashAddress(cache.page * FLASH_PAGE_SIZE))) != IAP_SUCCESS)
    {
        return false; // erasing failed, the page stays dirty
    }
    if (!program(cache.page, cache.data))
    {
        return false; // programming failed, the page stays dirty
    }
    cache.dirty = false;
    return true;
}

// Not inlined into writeBack(), so only formatting reserves the page of zeros on the stack
__attribute__((noinline)) bool UserEepromFlash::format()
{
    if (iapEraseSector(iapSectorOfAddress(flashAddress(0))) != IAP_SUCCESS)
    {
        return false; // erasing failed, the cache is unchanged
    }

    // In the order of the pages: the last page with the valid marker follows all others
    alignas(FLASH_RAM_BUFFER_ALIGNMENT) uint8_t zeros[FLASH_PAGE_SIZE] = {};
    const uint32_t pages = (size() + FLASH_PAGE_SIZE - 1) / FLASH_PAGE_SIZE;
    for (uint32_t page = 0; page < pages; page++)
    {
        uint8_t* source = zeros;
        if (isCached(page))
        {
            source = cache.data;
        }
        if (!program(page, source))
        {
            return false; // the flash isn't valid yet, the cache is unchanged for the next try
        }
    }

    cache.dirty = false;
    valid = true;
    return true;
}

bool UserEepromFlash::program(const uint32_t page, uint8_t* source)
{
    const uint32_t lastOffset = size() - 1;
    if (marker && (page == lastOffset / FLASH_PAGE_SIZE))
    {
        source[lastOffset % FLASH_PAGE_SIZE] = 0; // mark the user EEPROM as valid, like the mirror does
    }
    if (iapProgram(flashAddress(page * FLASH_PAGE_SIZE), source, FLASH_PAGE_SIZE) != IAP_SUCCESS)
    {
        return false;
    }
    pageWriteCount++;
    return true;
}
