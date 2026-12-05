/**
 * Power fail safe storage of the user EEPROM in flash erase units, changed through one RAM page
 *
 * @par
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 */

#include "sblib/eib/eepromPageStore.h"
#include "sblib/internal/iap.h"
#include "sblib/platform.h"
#include <cstring>


namespace
{
    constexpr uint32_t InvalidSeq = 0xFFFFFFFF;
    constexpr uint8_t ZeroByte = 0; // read by logical pages that were never written

    void putUInt16(uint8_t* p, const uint16_t value)
    {
        p[0] = static_cast<uint8_t>(value);
        p[1] = static_cast<uint8_t>(value >> 8);
    }

    void putUInt32(uint8_t* p, const uint32_t value)
    {
        putUInt16(p, static_cast<uint16_t>(value));
        putUInt16(p + 2, static_cast<uint16_t>(value >> 16));
    }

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
    legacySize(0),
    legacyBase(0),
    unitCount(unitCount),
    pageCount(0),
    dirUnit(NoUnit),
    map(),
    bufPage(NoUnit),
    lastUsed(NoUnit),
    dataUnit(NoUnit),
    newDirUnit(NoUnit),
    currentState(State::Idle),
    start(StartKind::None),
    redirty(false),
    retried(false)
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

bool EepromPageStore::begin(const uint32_t legacyCopySize, const uint32_t legacyOffset)
{
    currentState = State::Idle;
    start = StartKind::None;
    seq = 0;
    dirUnit = NoUnit;
    memset(map, NoUnit, sizeof(map));
    bufPage = NoUnit;
    redirty = false;
    retried = false;
    legacySize = legacyCopySize;
    legacyBase = legacyOffset;

    pageCount = 0;
    if (unitSize == FLASH_PAGE_SIZE || unitSize == FLASH_SECTOR_SIZE)
    {
        const uint32_t pages = (size + unitSize - 1) / unitSize;
        if (pages <= MaxLogicalPages)
        {
            pageCount = static_cast<uint8_t>(pages);
        }
    }

    // L data units, the directory and at least two free units: a commit programs a new data unit and a new
    // directory while the current ones stay valid
    bool valid = pageCount > 0 && unitCount != NoUnit && pageCount + 3u <= unitCount && buffer != nullptr &&
                 (reinterpret_cast<uintptr_t>(buffer) % FLASH_RAM_BUFFER_ALIGNMENT) == 0 &&
                 region >= FLASH_BASE_ADDRESS && ((region - FLASH_BASE_ADDRESS) % unitSize) == 0;
    if (valid && legacyCopySize != 0)
    {
        // the legacy copies fill one flash sector inside the region, a copy covers whole units or lies in one unit
        valid = legacyCopySize >= size && (FLASH_SECTOR_SIZE % legacyCopySize) == 0 &&
                ((legacyCopySize % unitSize) == 0 || (unitSize % legacyCopySize) == 0) &&
                (legacyOffset % FLASH_SECTOR_SIZE) == 0 && (legacyOffset % unitSize) == 0 &&
                legacyOffset + FLASH_SECTOR_SIZE <= unitCount * unitSize;
    }
    if (valid && legacyCopySize != 0)
    {
        // Without a directory, units with a legacy marker byte are not used. The first commit needs F, G and
        // one unit for the retry. BCU1 (E = 256, copy 256): every unit holds a marker, so this fails.
        uint32_t usable = 0;
        for (uint8_t unit = 0; unit < unitCount; unit++)
        {
            if (!isMarkerUnit(unit))
            {
                usable++;
            }
        }
        valid = usable >= 3;
    }
    if (!valid)
    {
        currentState = State::Fail;
        return false;
    }

    // the search for a free unit starts behind lastUsed, so the first commit takes unit 0
    lastUsed = static_cast<uint8_t>(unitCount - 1);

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
        lastUsed = best;
        start = StartKind::Directory;
        return true;
    }

    if (legacyCopySize != 0 && migrate(legacyCopySize))
    {
        start = StartKind::Migrated;
        return currentState != State::Fail;
    }

    // no flash access: every logical page reads 0 until its first commit
    start = StartKind::Empty;
    return true;
}

bool EepromPageStore::reload()
{
    return begin(legacySize, legacyBase);
}

bool EepromPageStore::migrate(const uint32_t legacyCopySize)
{
    // The valid legacy copy is the last one whose last byte is not 0xFF, like UserEeprom::findValidPage()
    uint32_t copy = FLASH_SECTOR_SIZE / legacyCopySize;
    while (copy > 0 && region[legacyBase + (copy - 1) * legacyCopySize + size - 1] == 0xFF)
    {
        copy--;
    }
    if (copy == 0)
    {
        return false;
    }
    copy--;

    if (legacyCopySize < unitSize)
    {
        // The copies lie inside one unit (BCU2 at E = 4096), so the content moves into a data unit of its own.
        // Until D(1) is programmed, the next start finds the same copy again and a half programmed data unit
        // is erased before it is used.
        memcpy(buffer, region + legacyBase + copy * legacyCopySize, size);
        memset(buffer + size, 0xFF, unitSize - size);
        uint8_t dataTarget = NoUnit;
        uint8_t failed = NoUnit;
        for (uint8_t attempt = 0; attempt < 2 && dataTarget == NoUnit; attempt++)
        {
            bool ok;
            const uint8_t target = migrationTarget(failed, ok);
            if (target == NoUnit)
            {
                break;
            }
            if (ok && programUnit(target, buffer))
            {
                dataTarget = target;
            }
            failed = target;
        }
        if (dataTarget == NoUnit)
        {
            currentState = State::Fail;
            bufPage = 0; // the legacy content stays readable from the RAM page
            return true;
        }
        map[0] = dataTarget;
    }
    else
    {
        // D(1) maps the logical pages to the units of that copy, the data stay where they are
        const uint32_t firstUnit = (legacyBase + copy * legacyCopySize) / unitSize;
        for (uint8_t page = 0; page < pageCount; page++)
        {
            map[page] = static_cast<uint8_t>(firstUnit + page);
        }
        memset(buffer, 0xFF, unitSize); // keeps every legacy marker byte behind the directory erased
    }

    // D(1) goes to an erased unit that the copy does not map (MASK0701: 0-11 of 0-15), else a unit of an
    // outdated copy is erased first. Units with a legacy marker byte are never used: a cut there
    // could make another copy look valid. Until D(1) is programmed, the next start finds the same copy again.
    uint8_t tried = NoUnit;
    for (uint8_t attempt = 0; attempt < 2; attempt++)
    {
        bool ok;
        const uint8_t target = migrationTarget(tried, ok);
        if (target == NoUnit)
        {
            break;
        }
        if (ok && programDirectory(target, 1, NoUnit, NoUnit))
        {
            dirUnit = target;
            seq = 1;
            lastUsed = target;
            return true;
        }
        tried = target;
    }
    currentState = State::Fail; // the map stays, the legacy content can still be read
    return true;
}

uint8_t EepromPageStore::migrationTarget(const uint8_t tried, bool& ok)
{
    ok = true;
    for (uint8_t unit = 0; unit < unitCount; unit++)
    {
        if (unit != tried && !isMapped(unit) && !isMarkerUnit(unit) && isBlank(unit))
        {
            return unit;
        }
    }

    for (uint8_t unit = 0; unit < unitCount; unit++)
    {
        if (unit != tried && !isMapped(unit) && !isMarkerUnit(unit))
        {
            ok = eraseUnit(unit);
            return unit;
        }
    }
    return NoUnit;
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

bool EepromPageStore::write(const uint32_t offset, const uint8_t* src, const uint32_t count, bool* changed)
{
    return change(offset, src, 0, count, changed);
}

bool EepromPageStore::fill(const uint32_t offset, const uint8_t value, const uint32_t count, bool* changed)
{
    return change(offset, nullptr, value, count, changed);
}

bool EepromPageStore::change(const uint32_t offset, const uint8_t* src, const uint8_t value, const uint32_t count,
                             bool* changed)
{
    if (changed != nullptr)
    {
        *changed = false;
    }
    if (currentState == State::Fail || count > size || offset > size - count)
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

        if (!loadPage(page))
        {
            return false;
        }
        // only a change of the RAM page needs a commit
        uint8_t* target = buffer + inPage;
        bool chunkChanged = false;
        if (src == nullptr)
        {
            for (uint32_t i = 0; i < chunk; i++)
            {
                if (target[i] != value)
                {
                    target[i] = value;
                    chunkChanged = true;
                }
            }
        }
        else if (memcmp(target, src + done, chunk) != 0)
        {
            memcpy(target, src + done, chunk);
            chunkChanged = true;
        }

        if (chunkChanged)
        {
            if (changed != nullptr)
            {
                *changed = true;
            }
            if (currentState == State::Idle)
            {
                currentState = State::Dirty;
            }
            else if (isBusy())
            {
                redirty = true; // the running commit may have taken the old content, commit again
            }
        }
        pos += chunk;
        done += chunk;
    }
    return true;
}

bool EepromPageStore::loadPage(const uint8_t page)
{
    if (page == bufPage)
    {
        return true;
    }
    if (currentState != State::Idle && !flush())
    {
        return false;
    }

    const uint8_t* address = pageAddress(page);
    if (address == nullptr)
    {
        memset(buffer, 0, unitSize);
    }
    else
    {
        memcpy(buffer, address, unitSize);
    }
    bufPage = page;
    return true;
}

bool EepromPageStore::startCommit()
{
    if (currentState == State::Fail)
    {
        return false;
    }
    if (currentState != State::Dirty)
    {
        return true;
    }

    redirty = false;
    retried = false;
    dataUnit = nextFreeUnit(lastUsed, NoUnit);
    if (dataUnit == NoUnit)
    {
        currentState = State::Fail;
        return false;
    }
    currentState = State::EraseData;
    return true;
}

void EepromPageStore::loop()
{
    switch (currentState)
    {
        case State::EraseData:
            stepEraseData();
            break;
        case State::ProgData:
            stepProgData();
            break;
        case State::EraseDir:
            stepEraseDir();
            break;
        case State::ProgDir:
            stepProgDir();
            break;
        default:
            break;
    }
}

bool EepromPageStore::flush()
{
    while (currentState != State::Idle)
    {
        if (currentState == State::Fail)
        {
            return false;
        }
        if (currentState == State::Dirty)
        {
            startCommit();
        }
        loop();
    }
    return true;
}

uint8_t EepromPageStore::unitOfPage(const uint8_t page) const
{
    if (page >= pageCount)
    {
        return NoUnit;
    }
    return map[page];
}

void EepromPageStore::stepEraseData()
{
    if (eraseUnit(dataUnit))
    {
        currentState = State::ProgData;
    }
    else
    {
        retryData();
    }
}

void EepromPageStore::stepProgData()
{
    if (programUnit(dataUnit, buffer))
    {
        retried = false;
        newDirUnit = nextFreeUnit(dataUnit, dataUnit);
        if (newDirUnit == NoUnit)
        {
            currentState = State::Fail;
        }
        else
        {
            currentState = State::EraseDir;
        }
    }
    else
    {
        retryData();
    }
}

void EepromPageStore::stepEraseDir()
{
    if (eraseUnit(newDirUnit))
    {
        currentState = State::ProgDir;
    }
    else
    {
        retryDir();
    }
}

void EepromPageStore::stepProgDir()
{
    const uint32_t newSeq = seq + 1;
    if (newSeq == InvalidSeq)
    {
        currentState = State::Fail;
        return;
    }
    if (!programDirectory(newDirUnit, newSeq, bufPage, dataUnit))
    {
        retryDir();
        return;
    }

    // D(s+1) is valid now: the old unit of the page and the old directory are free from here on
    seq = newSeq;
    dirUnit = newDirUnit;
    map[bufPage] = dataUnit;
    lastUsed = newDirUnit;
    currentState = State::Idle;
    if (redirty)
    {
        currentState = State::Dirty;
    }
    redirty = false;
}

void EepromPageStore::retryData()
{
    // F is free with respect to D(s), so a cut or a failed step leaves the old content valid
    if (retried)
    {
        currentState = State::Fail;
        return;
    }
    retried = true;
    dataUnit = nextFreeUnit(dataUnit, dataUnit);
    if (dataUnit == NoUnit)
    {
        currentState = State::Fail;
    }
    else
    {
        currentState = State::EraseData;
    }
}

void EepromPageStore::retryDir()
{
    if (retried)
    {
        currentState = State::Fail;
        return;
    }
    retried = true;
    newDirUnit = nextFreeUnit(newDirUnit, dataUnit);
    if (newDirUnit == NoUnit)
    {
        currentState = State::Fail;
    }
    else
    {
        currentState = State::EraseDir;
    }
}

uint8_t* EepromPageStore::unitAddress(const uint8_t unit) const
{
    return region + unit * unitSize;
}

bool EepromPageStore::isMapped(const uint8_t unit) const
{
    for (uint8_t page = 0; page < pageCount; page++)
    {
        if (map[page] == unit)
        {
            return true;
        }
    }
    return false;
}

bool EepromPageStore::isBlank(const uint8_t unit) const
{
    const uint8_t* p = unitAddress(unit);
    for (uint32_t i = 0; i < unitSize; i++)
    {
        if (p[i] != 0xFF)
        {
            return false;
        }
    }
    return true;
}

bool EepromPageStore::isMarkerUnit(const uint8_t unit) const
{
    if (legacySize == 0)
    {
        return false;
    }
    // the marker of copy k is its last byte, at k * legacySize + size - 1 (UserEeprom::findValidPage())
    for (uint32_t copy = 0; copy < FLASH_SECTOR_SIZE / legacySize; copy++)
    {
        if ((legacyBase + copy * legacySize + size - 1) / unitSize == unit)
        {
            return true;
        }
    }
    return false;
}

uint8_t EepromPageStore::nextFreeUnit(const uint8_t after, const uint8_t exclude) const
{
    // Free is every unit that is neither the current directory nor mapped by it (ring order behind after).
    // Before the first directory, the next start would read a unit with a legacy marker byte as legacy copy.
    for (uint32_t i = 1; i < unitCount; i++)
    {
        const uint8_t unit = static_cast<uint8_t>((after + i) % unitCount);
        if (unit != dirUnit && unit != exclude && !isMapped(unit) && !(seq == 0 && isMarkerUnit(unit)))
        {
            return unit;
        }
    }
    return NoUnit;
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

uint32_t EepromPageStore::buildDirectory(uint8_t* image, const uint32_t newSeq, const uint8_t page,
                                         const uint8_t unit) const
{
    putUInt32(image, Magic);
    image[4] = Version;
    image[5] = pageCount;
    putUInt16(image + 6, 0xFFFF);
    putUInt32(image + 8, newSeq);
    memcpy(image + DirHeaderSize, map, pageCount);
    if (page < pageCount)
    {
        image[DirHeaderSize + page] = unit;
    }
    const uint32_t crcOffset = DirHeaderSize + pageCount;
    putUInt16(image + crcOffset, crc16(image, crcOffset));
    return crcOffset + 2;
}

bool EepromPageStore::eraseUnit(const uint8_t unit)
{
    uint8_t* address = unitAddress(unit);
    IAP_Status status;

    if (unitSize == FLASH_PAGE_SIZE)
    {
        status = iapErasePage(iapPageOfAddress(address));
    }
    else
    {
        status = iapEraseSector(iapSectorOfAddress(address));
    }
    // a unit that is not blank afterwards must not be programmed
    return status == IAP_SUCCESS && isBlank(unit);
}

bool EepromPageStore::programUnit(const uint8_t unit, const uint8_t* source)
{
    uint8_t* address = unitAddress(unit);
    return iapProgram(address, source, unitSize) == IAP_SUCCESS && memcmp(address, source, unitSize) == 0;
}

bool EepromPageStore::programDirectory(const uint8_t unit, const uint32_t newSeq, const uint8_t page,
                                       const uint8_t pageUnit)
{
    // The directory is programmed from the RAM page: its start is replaced by the directory for this one
    // step and restored afterwards, so no second RAM page is needed. The rest of the unit keeps a copy of the
    // page content without any meaning.
    uint8_t image[MaxDirSize];
    uint8_t saved[MaxDirSize];
    const uint32_t length = buildDirectory(image, newSeq, page, pageUnit);

    memcpy(saved, buffer, length);
    memcpy(buffer, image, length);
    const bool ok = programUnit(unit, buffer);
    memcpy(buffer, saved, length);
    return ok;
}
