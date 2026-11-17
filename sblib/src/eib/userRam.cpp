/******************************************************************************
 * @addtogroup SBLIB_MAIN_GROUP Main Group Description
 * @defgroup SBLIB_SUB_GROUP_1 Sub Group 1 Description
 * @ingroup SBLIB_MAIN_GROUP
 * @brief   
 * @details 
 *
 *
 * @{
 *
 * @file   userRam.cpp
 * @author Darthyson <darth@maptrack.de>
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/
#include <cstdint>
#include <sblib/eib/userRam.h>
#include <sblib/bits.h>
#include <cstring>

UserRam::UserRam(const uint32_t start, const uint32_t size, const uint32_t shadowSize) :
    Memory(start, size + shadowSize),
    userRamData(new uint8_t[size + shadowSize]()),
    _status(0),
    _runState(0),
    shadowSize(shadowSize)
{
    data = userRamData;
    readHook = [](const Memory* memory, const uint32_t address, uint8_t* dst, const uint32_t count)
    {
        return static_cast<const UserRam*>(memory)->readBlock(address, dst, count);
    };
    writeHook = [](Memory* memory, const uint32_t address, const uint8_t* src, const uint32_t count)
    {
        return static_cast<UserRam*>(memory)->writeBlock(address, src, count);
    };
    endAddress -= shadowSize;
    sizeTotal -= shadowSize;
}

uint8_t& UserRam::status()
{
    return (_status);
}

uint8_t& UserRam::runState()
{
    return (_runState);
}

bool UserRam::isStatusAddress(const uint32_t address) const
{
    ///\todo check the real location of status for a BIM112, is it also 0x60 like for a bcu1 and 2?
    //return ((address - startAddress) == statusOffset());
    return (address == statusOffset());
}

void UserRam::cpyToUserRam(uint32_t address, const unsigned char* buffer, uint32_t count)
{
    ///\todo check the real location of status for a BIM112, is it also 0x60 like for a bcu1 and 2?
    if ((address == statusOffset()) && (count == 1))
    {
        _status = *buffer;
        return;
    }

    normalizeAddress(&address);
    if ((address > statusOffset()) || ((address + count) < statusOffset()))
    {
        memcpy(userRamData + address, buffer, count);
    }
    else
    {
        while (count--)
        {
            if (address == statusOffset())
                _status = *buffer;
            else
                userRamData[address] = *buffer;
            buffer++;
            address++;
        }
    }
}

void UserRam::cpyFromUserRam(uint32_t address, unsigned char* buffer, uint32_t count) const
{
    ///\todo check the real location of status for a BIM112, is it also 0x60 like for a bcu1 and 2?
    if ((address == statusOffset()) && (count == 1))
    {
        *buffer = _status;
        return;
    }

    normalizeAddress(&address);
    if ((address > statusOffset()) || ((address + count) < statusOffset()))
    {
        memcpy(buffer, userRamData + address, count);
    }
    else
    {
        while (count--)
        {
            if (address == statusOffset())
                *buffer = _status;
            else
                *buffer = userRamData[address];
            buffer++;
            address++;
        }
    }
}

bool UserRam::blockAccessible(const uint32_t address, const uint32_t count) const
{
    return (rangeValid(address, count) || ((count == 1) && isStatusAddress(address)));
}

bool UserRam::readBlock(const uint32_t address, uint8_t* dst, const uint32_t count) const
{
    if (count == 0)
    {
        return true;
    }
    if (!blockAccessible(address, count))
    {
        return false;
    }
    cpyFromUserRam(address, dst, count);
    return true;
}

bool UserRam::writeBlock(const uint32_t address, const uint8_t* src, const uint32_t count)
{
    if (count == 0)
    {
        return true;
    }
    if (!blockAccessible(address, count))
    {
        return false;
    }
    cpyToUserRam(address, src, count);
    return true;
}

void UserRam::setUserRamStart(const uint32_t& newRamStart)
{
    startAddress = newRamStart;
    endAddress = startAddress + sizeTotal - 1;
}

uint8_t& UserRam::operator[](uint32_t address) const
{
    normalizeAddress(&address);
    return userRamData[address];
}

uint8_t& UserRam::operator[](const uint32_t address)
{
    /// 1. cast is static_cast<const UserRam&> to call operator[](..) const
    /// 2. cast is const_cast<uint8_t&>(..) to remove the const from the return of the operator[](...) const
    return const_cast<uint8_t&>(static_cast<const UserRam&>(*this).operator[](address));
}



/** @}*/
