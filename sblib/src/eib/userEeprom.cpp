/*
 * userEeprom.cpp
 *
 *  Created on: 19.11.2021
 *      Author: dridders
 *      Author: Doumanix <doumanix@gmx.de>
 */

#include <sblib/eib/userEeprom.h>
#include <sblib/eib/userEepromMirror.h>
#include <sblib/timer.h>
#include <sblib/bits.h>
#include <sblib/utils.h>


void UserEeprom::readUserEeprom()
{
    storage->reload();
    modified(false);
}

bool UserEeprom::writeUserEeprom()
{
    if (!isModified())
    {
        return true;
    }

    if (!storage->flush())
    {
        return false; // stays modified, BcuDefault::loop() tries again
    }
    modified(false);
    return true;
}

UserEeprom::UserEeprom(const uint32_t start, const uint32_t size, const uint32_t flashSize) :
    UserEeprom(start, size, new UserEepromMirror(size, flashSize))
{
}

UserEeprom::UserEeprom(const uint32_t start, const uint32_t size, UserEepromBackend* backend) :
    Memory(start, size),
    userEepromData(backend->mirror()),
    storage(backend)
{
    modified(false);
}

bool UserEeprom::readBlock(uint32_t address, uint8_t* dst, const uint32_t count) const
{
    if (!rangeValid(address, count))
    {
        return false;
    }
    normalizeAddress(&address);
    storage->read(address, dst, count);
    return true;
}

bool UserEeprom::writeBlock(uint32_t address, const uint8_t* src, const uint32_t count)
{
    if (!rangeValid(address, count))
    {
        return false;
    }
    normalizeAddress(&address);
    if (storage->write(address, src, count))
    {
        modified(true);
    }
    return true;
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
    const uint32_t timeSinceDeadline = millis() - writeUserEepromTime;
    return userEepromModified && timeSinceDeadline != 0 && timeSinceDeadline < 0x80000000u && !storage->busy();
}

bool UserEeprom::isModified() const
{
    return userEepromModified;
}
