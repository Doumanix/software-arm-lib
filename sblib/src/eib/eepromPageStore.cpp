/**
 * Power fail safe storage of the user EEPROM in flash erase units, changed through one RAM page
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/eib/eepromPageStore.h"
#include "sblib/platform.h"
#include <cstring>


namespace
{
    constexpr uint32_t InvalidSeq = 0xFFFFFFFF;
    constexpr uint8_t ZeroByte = 0; // read by logical pages that were never written

    uint16_t getUInt16(const uint8_t* p)
    {
        return static_cast<uint16_t>(p[0] | (p[1] << 8));
    }

    uint32_t getUInt32(const uint8_t* p)
    {
        return getUInt16(p) | (static_cast<uint32_t>(getUInt16(p + 2)) << 16);
    }
} // namespace


EepromPageStore::EepromPageStore(uint8_t* regionStart, const uint8_t unitCount, const uint32_t unitSize,
                                 const uint32_t logicalSize, uint8_t* pageBuffer) :
    region(regionStart),
    buffer(pageBuffer),
    unitSize(unitSize),
    size(logicalSize),
    seq(0),
    unitCount(unitCount),
    pageCount(0),
    dirUnit(NoUnit),
    map(),
    bufPage(NoUnit),
    currentState(State::Idle),
    start(StartKind::None)
{
}

uint16_t EepromPageStore::crc16(const uint8_t* data, const uint32_t length)
{
    uint16_t crc = 0x1D0F;

    for (uint32_t i = 0; i < length; i++)
    {
        crc ^= static_cast<uint16_t>(data[i] << 8);
        for (uint8_t bit = 0; bit < 8; bit++)
        {
            if ((crc & 0x8000) != 0)
            {
                crc = static_cast<uint16_t>((crc << 1) ^ 0x1021);
            }
            else
            {
                crc = static_cast<uint16_t>(crc << 1);
            }
        }
    }
    return crc;
}

bool EepromPageStore::begin(const uint32_t legacyCopySize)
{
    currentState = State::Idle;
    start = StartKind::None;
    seq = 0;
    dirUnit = NoUnit;
    memset(map, NoUnit, sizeof(map));
    bufPage = NoUnit;

    pageCount = 0;
    if (unitSize == FLASH_PAGE_SIZE || unitSize == FLASH_SECTOR_SIZE)
    {
        const uint32_t pages = (size + unitSize - 1) / unitSize;
        if (pages <= MaxLogicalPages)
        {
            pageCount = static_cast<uint8_t>(pages);
        }
    }

    // L data units, the directory and at least two free units (architecture P0-4, section 4)
    bool valid = pageCount > 0 && unitCount != NoUnit && pageCount + 3u <= unitCount && buffer != nullptr &&
                 (reinterpret_cast<uintptr_t>(buffer) % FLASH_RAM_BUFFER_ALIGNMENT) == 0 &&
                 region >= FLASH_BASE_ADDRESS && ((region - FLASH_BASE_ADDRESS) % unitSize) == 0;
    if (valid && legacyCopySize != 0)
    {
        // the legacy copies fill one flash sector at the start of the region, a copy covers whole units
        valid = legacyCopySize >= size && (legacyCopySize % unitSize) == 0 &&
                (FLASH_SECTOR_SIZE % legacyCopySize) == 0 && unitCount * unitSize >= FLASH_SECTOR_SIZE;
    }
    if (!valid)
    {
        currentState = State::Fail;
        return false;
    }

    uint8_t best = NoUnit;
    uint32_t bestSeq = 0;
    for (uint8_t unit = 0; unit < unitCount; unit++)
    {
        uint32_t unitSeq;
        if (parseDirectory(unit, unitSeq) && (best == NoUnit || unitSeq > bestSeq))
        {
            best = unit;
            bestSeq = unitSeq;
        }
    }

    if (best != NoUnit)
    {
        dirUnit = best;
        seq = bestSeq;
        memcpy(map, unitAddress(best) + DirHeaderSize, pageCount);
        start = StartKind::Directory;
        return true;
    }

    // no flash access: every logical page reads 0
    start = StartKind::Empty;
    return true;
}

bool EepromPageStore::read(const uint32_t offset, uint8_t* dst, const uint32_t count) const
{
    if (count > size || offset > size - count)
    {
        return false;
    }

    uint32_t pos = offset;
    uint32_t done = 0;
    while (done < count)
    {
        const uint8_t page = static_cast<uint8_t>(pos / unitSize);
        const uint32_t inPage = pos % unitSize;
        uint32_t chunk = unitSize - inPage;
        if (chunk > count - done)
        {
            chunk = count - done;
        }

        if (page == bufPage)
        {
            memcpy(dst + done, buffer + inPage, chunk);
        }
        else if (pageAddress(page) == nullptr)
        {
            memset(dst + done, 0, chunk);
        }
        else
        {
            memcpy(dst + done, pageAddress(page) + inPage, chunk);
        }
        pos += chunk;
        done += chunk;
    }
    return true;
}

uint8_t EepromPageStore::readByte(const uint32_t offset) const
{
    const uint8_t* p = bytePointer(offset);
    if (p == nullptr)
    {
        return 0;
    }
    return *p;
}

const uint8_t* EepromPageStore::bytePointer(const uint32_t offset) const
{
    if (offset >= size)
    {
        return nullptr;
    }

    const uint8_t page = static_cast<uint8_t>(offset / unitSize);
    const uint32_t inPage = offset % unitSize;
    if (page == bufPage)
    {
        return buffer + inPage;
    }
    const uint8_t* address = pageAddress(page);
    if (address == nullptr)
    {
        return &ZeroByte;
    }
    return address + inPage;
}

uint8_t EepromPageStore::unitOfPage(const uint8_t page) const
{
    if (page >= pageCount)
    {
        return NoUnit;
    }
    return map[page];
}

uint8_t* EepromPageStore::unitAddress(const uint8_t unit) const
{
    return region + unit * unitSize;
}

const uint8_t* EepromPageStore::pageAddress(const uint8_t page) const
{
    if (map[page] == NoUnit)
    {
        return nullptr;
    }
    return unitAddress(map[page]);
}

bool EepromPageStore::parseDirectory(const uint8_t unit, uint32_t& unitSeq) const
{
    const uint8_t* p = unitAddress(unit);
    const uint32_t crcOffset = DirHeaderSize + pageCount;

    if (getUInt32(p) != Magic || p[4] != Version || p[5] != pageCount ||
        getUInt16(p + crcOffset) != crc16(p, crcOffset))
    {
        return false;
    }
    unitSeq = getUInt32(p + 8);
    if (unitSeq == InvalidSeq)
    {
        return false;
    }

    // map entries: distinct, inside the region and not the directory itself
    const uint8_t* entries = p + DirHeaderSize;
    for (uint8_t page = 0; page < pageCount; page++)
    {
        if (entries[page] == NoUnit)
        {
            continue;
        }
        if (entries[page] >= unitCount || entries[page] == unit)
        {
            return false;
        }
        for (uint8_t other = 0; other < page; other++)
        {
            if (entries[other] == entries[page])
            {
                return false;
            }
        }
    }
    return true;
}
