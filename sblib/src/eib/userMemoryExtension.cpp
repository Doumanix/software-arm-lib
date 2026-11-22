/*
 *  userMemoryExtension.cpp - A further range of non-volatile configuration memory beside the user EEPROM.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/eib/userMemoryExtension.h>
#include <sblib/utils.h>
#include <sblib/timer.h>

UserMemoryExtension::UserMemoryExtension(const uint32_t start, const uint32_t size, UserEepromBackend* backend) :
    Memory(start, size),
    storage(backend)
{
    if (backend->size() != size)
    {
        fatalError();
    }
}

uint8_t& UserMemoryExtension::operator[](uint32_t /*address*/) const
{
    fatalError();
    static uint8_t none = 0;
    return none;
}

uint8_t& UserMemoryExtension::operator[](const uint32_t address)
{
    return const_cast<uint8_t&>(static_cast<const UserMemoryExtension&>(*this).operator[](address));
}

bool UserMemoryExtension::readBlock(uint32_t address, uint8_t* dst, const uint32_t count) const
{
    if (!rangeValid(address, count))
    {
        return false;
    }
    if (count == 0)
    {
        return true;
    }
    normalizeAddress(&address);
    storage->read(address, dst, count);
    return true;
}

bool UserMemoryExtension::writeBlock(uint32_t address, const uint8_t* src, const uint32_t count)
{
    if (!rangeValid(address, count))
    {
        return false;
    }
    if (count == 0)
    {
        return true;
    }
    normalizeAddress(&address);
    if (!storage->failed() && storage->write(address, src, count))
    {
        modified = true; // only a change has to be flushed
        held = held && storage->failed(); // like UserEeprom::modified
        flushTime = millis() + WRITE_DELAY_MS;
    }
    return !storage->failed(); // like UserEeprom::writeBlock
}

bool UserMemoryExtension::flush()
{
    if (!modified)
    {
        return true;
    }
    if (!storage->flush())
    {
        held = true;
        return false; // stays modified, the caller tries again
    }
    modified = false;
    return true;
}

bool UserMemoryExtension::writeDelayElapsed() const
{
    if (!modified || storage->busy())
    {
        return false;
    }
    const uint32_t timeSinceDeadline = millis() - flushTime;
    return (timeSinceDeadline != 0) && (timeSinceDeadline < 0x80000000u);
}
