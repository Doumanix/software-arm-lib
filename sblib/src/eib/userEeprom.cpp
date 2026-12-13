/*
 * userEeprom.cpp
 *
 *  Created on: 19.11.2021
 *      Author: dridders
 */

#include "sblib/eib/userEeprom.h"
#include "sblib/internal/iap.h"
#include "sblib/interrupt.h"
#include "sblib/timer.h"
#include "sblib/bits.h"
#include "sblib/utils.h"
#include <cstring>

uint32_t UserEeprom::flashSize() const
{
    return userEepromFlashSize;
}

uint32_t UserEeprom::numEepromPages() const
{
    return FLASH_SECTOR_SIZE / flashSize();
}

uint8_t* UserEeprom::lastEepromPage() const
{
    return flashSectorAddress() + flashSize() * (numEepromPages() - 1);
}

uint8_t* UserEeprom::flashSectorAddress() const
{
    return (FLASH_BASE_ADDRESS + iapFlashSize() - FLASH_SECTOR_SIZE);
}

uint8_t* UserEeprom::findValidPage() const
{
    const uint8_t* firstPage = FLASH_BASE_ADDRESS + iapFlashSize() - FLASH_SECTOR_SIZE;
    uint8_t* page = lastEepromPage();

    while (page >= firstPage)
    {
        if (page[size() - 1] == PageInUseMark)
        {
            return page;
        }

        page -= userEepromFlashSize;
    }

    return nullptr; // no valid page found
}

bool UserEeprom::pageErased(const uint8_t* page) const
{
    for (uint32_t i = 0; i < size(); i++)
    {
        if (page[i] != 0xff)
        {
            return false;
        }
    }
    return true;
}

bool UserEeprom::writeUserEeprom()
{
    if (!isModified())
    {
        return true;
    }

    bool written;
    if (storage != nullptr)
    {
        written = storage->flush();
    }
    else
    {
        written = writeMirror();
    }
    if (!written)
    {
        return false; // stays modified, BcuDefault::loop() tries again
    }
    modified(false);
    loadedLeft = false;
    return true;
}

bool UserEeprom::writeMirror()
{
    noInterrupts();

    // A failed program can leave a part of a copy behind the valid page, such a page is skipped
    uint8_t* page = findValidPage();
    if (page != nullptr)
    {
        do
        {
            page += userEepromFlashSize;
        }
        while ((page <= lastEepromPage()) && !pageErased(page));
    }
    if ((page == nullptr) || (page > lastEepromPage()))
    {
        page = flashSectorAddress();
    }

    if (page == flashSectorAddress())
    {
        // Erase the sector
        const int sectorId = iapSectorOfAddress(page);
        const IAP_Status rc = iapEraseSector(sectorId);
        if (rc != IAP_SUCCESS)
        {
            interrupts();
            return false; // erasing failed
        }
    }

    userEepromData[size() - 1] = PageInUseMark;

    for (uint32_t i = 0; i < size(); i += 1024)
    {
        int chunk = size() - i;
        if (chunk > 1024)
        {
            chunk = 1024;
        }
        IAP_Status rc = iapProgram(page + i, userEepromData + i, chunk);
        if (rc != IAP_SUCCESS)
        {
            interrupts();
            return false; // flashing failed
        }
    }

    interrupts();
    return true;
}

UserEeprom::UserEeprom(const uint32_t start, const uint32_t size, const uint32_t flashSize) :
    Memory(start, size),
    userEepromData(new uint8_t[size]()),
    userEepromFlashSize(flashSize),
    storage(nullptr)
{
    uint8_t* page = findValidPage();

    if (page)
    {
        memcpy(userEepromData, page, size);
    }
    else
    {
        memset(userEepromData, 0, size); ///\todo should filling with zeros indicate a readError? if yes, then it should be somewhere reported
    }

    modified(false);
}

UserEeprom::UserEeprom(const uint32_t start, const uint32_t size, UserEepromBackend* backend) :
    Memory(start, size),
    userEepromData(nullptr),
    userEepromFlashSize(0),
    storage(backend)
{
    if ((backend == nullptr) || (backend->size() != size))
    {
        fatalError();
    }
    modified(false);
}

bool UserEeprom::readBlock(uint32_t address, uint8_t* dst, const uint32_t count) const
{
    if (!rangeValid(address, count))
    {
        return false;
    }
    normalizeAddress(&address);
    if (storage != nullptr)
    {
        storage->read(address, dst, count);
    }
    else
    {
        memcpy(dst, userEepromData + address, count);
    }
    return true;
}

bool UserEeprom::writeBlock(uint32_t address, const uint8_t* src, const uint32_t count)
{
    if (!rangeValid(address, count))
    {
        return false;
    }
    normalizeAddress(&address);
    bool changed;
    if (storage != nullptr)
    {
        changed = !storage->failed() && storage->write(address, src, count);
    }
    else
    {
        changed = (memcmp(userEepromData + address, src, count) != 0);
        if (changed)
        {
            memcpy(userEepromData + address, src, count);
        }
    }
    if (changed)
    {
        modified(true);
    }
    // A failed backend writes nothing (also if it failed in this write): the caller, e.g. a Memory_Write, learns it
    return (storage == nullptr) || !storage->failed();
}

uint8_t& UserEeprom::directAccess_8(const uint32_t index) const
{
    if (!inRange(startAddr() + index) || (userEepromData == nullptr))
    {
        fatalError();
    }
    return this->userEepromData[index];
}

uint16_t& UserEeprom::directAccess_16(const uint32_t index) const
{
    return reinterpret_cast<uint16_t&>(directAccess_8(index));
}

uint8_t UserEeprom::field8(const uint32_t offset) const
{
    if (storage == nullptr)
    {
        return directAccess_8(offset);
    }
    if (!inRange(startAddr() + offset))
    {
        fatalError();
    }
    uint8_t value;
    storage->read(offset, &value, 1);
    return value;
}
uint16_t UserEeprom::field16(const uint32_t offset) const
{
    return makeWord(field8(offset + 1), field8(offset));
}

uint8_t& UserEeprom::operator[](uint32_t address) const
{
    if (userEepromData == nullptr)
    {
        fatalError();
    }
    normalizeAddress(&address);
    return userEepromData[address];
}

uint8_t& UserEeprom::operator[](const uint32_t address)
{
    /// 1. cast is static_cast<const UserEeprom&> to call operator[](..) const
    /// 2. cast is const_cast<uint8_t&>(..) to remove the const from the return of the operator[](...) const
    return const_cast<uint8_t&>(static_cast<const UserEeprom&>(*this).operator[](address));
}

void UserEeprom::modified(const bool newModified)
{
    userEepromModified = newModified;
    if ((storage == nullptr) || !storage->failed())
    {
        flushIsHeld = false; // a change gets a new attempt, see BcuDefault::flushUserMemoryFromLoop
    }
    if (userEepromModified)
    {
        writeUserEepromTime = millis() + 50;
    }
    else
    {
        writeUserEepromTime = 0;
    }
}

bool UserEeprom::writeDelayElapsed() const
{
    if ((storage != nullptr) && storage->busy())
    {
        return false;
    }
    const uint32_t timeSinceDeadline = millis() - writeUserEepromTime;
    return userEepromModified && timeSinceDeadline != 0 && timeSinceDeadline < 0x80000000u;
}

bool UserEeprom::isModified() const
{
    return userEepromModified;
}
