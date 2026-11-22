/*
 *  userEepromStore.cpp - User EEPROM in the power fail safe EepromPageStore.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include "sblib/eib/userEepromStore.h"
#include "sblib/utils.h"

UserEepromStore::UserEepromStore(const uint32_t size, const uint32_t legacyCopySize) :
    UserEepromStore(size, legacyCopySize, eepromStoreRegion())
{}

UserEepromStore::UserEepromStore(const uint32_t size, const uint32_t legacyCopySize, const EepromStoreRegion& region) :
    UserEepromBackend(size, false), // the store is not interrupt safe
    store(region.start, region.unitCount, region.unitSize, size, page),
    legacySize(legacyCopySize),
    legacyOffset(region.legacyOffset)
{
    if (region.unitSize != PageSize)
    {
        fatalError(); // the RAM page has to be one unit of the region
    }
}

void UserEepromStore::begin()
{
    // false leaves the store in State::Fail, flush() reports it
    backendFailed = !store.begin(legacySize, legacyOffset);
}

void UserEepromStore::read(const uint32_t offset, uint8_t* buffer, const uint32_t length) const
{
    static_cast<void>(store.read(offset, buffer, length)); // the range is checked by the caller
}

bool UserEepromStore::write(uint32_t offset, const uint8_t* buffer, uint32_t length)
{
    if (store.isFailed())
    {
        return false; // nothing is written, so nothing changed: a write mustn't start new flushes (failed())
    }

    // Page by page: a change of the page commits the RAM page here, with the bus paused, never inside the store
    bool changed = false;
    while (length > 0)
    {
        const uint32_t pos = offset % PageSize;
        uint32_t count = PageSize - pos;
        if (count > length)
        {
            count = length;
        }
        if ((offset / PageSize != store.bufferedPage()) && store.isDirty())
        {
            commitBeforeChange();
        }
        bool pageChanged = false;
        static_cast<void>(store.write(offset, buffer, count, &pageChanged)); // fails only in State::Fail
        if (pageChanged)
        {
            changed = true;
        }
        offset += count;
        buffer += count;
        length -= count;
    }
    return changed;
}

void UserEepromStore::commitBeforeChange()
{
    if (flashGuard)
    {
        flashGuard->pauseForFlash();
    }
    const bool committed = store.flush();
    if (flashGuard)
    {
        flashGuard->resumeAfterFlash();
    }
    if (!committed)
    {
        fatalError(); // the RAM page is needed for the new page, the error can't be reported
    }
}

bool UserEepromStore::flush()
{
    const bool flushed = store.flush();
    backendFailed = store.isFailed();
    return flushed;
}

void UserEepromStore::reload()
{
    backendFailed = !store.reload(); // false leaves the store in State::Fail, flush() reports it
}

bool UserEepromStore::busy() const
{
    return store.isBusy();
}

void UserEepromStore::loop()
{
    if (!store.isBusy())
    {
        return; // flush() commits synchronously, a commit only runs if someone started one step by step
    }
    if (flashGuard)
    {
        flashGuard->pauseForFlash();
    }
    store.loop();
    if (flashGuard)
    {
        flashGuard->resumeAfterFlash();
    }
    backendFailed = store.isFailed();
}
