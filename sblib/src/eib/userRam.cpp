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
    shadowSize(shadowSize)
{
    endAddress -= shadowSize;
    sizeTotal -= shadowSize;
}

uint8_t& UserRam::status()
{
    return (_status);
}

uint8_t& UserRam::runState()
{
    return (userRamData[sizeTotal + RunStateShadowIndex]);
}

uint8_t& UserRam::deviceControl() const
{
    return (userRamData[sizeTotal + DeviceControlShadowIndex]);
}

uint8_t& UserRam::peiType() const
{
    return (userRamData[sizeTotal + PeiTypeShadowIndex]);
}

bool UserRam::isStatusAddress(const uint32_t address) const
{
    // The status is at the absolute address 0060h for every mask, also in front of the user RAM of a MASK0701/0705
    // (KNX 3/5/1 4.26.3.2 p.304: "location of curr_prog_mode shall be the memory address 0060h",
    // KNX 9/4/1 3.1.10.2.1.2 p.12 and 5.1.2.12.3 p.44). System B uses PID_PROGMODE instead (KNX 6 Profiles 4.4.1.1).
    return (address == statusOffset());
}

void UserRam::cpyToUserRam(uint32_t address, const unsigned char* buffer, uint32_t count)
{
    if ((address > statusOffset()) || ((address + count) <= statusOffset()))
    {
        normalizeAddress(&address);
        memcpy(userRamData + address, buffer, count);
        return;
    }

    while (count--)
    {
        if (isStatusAddress(address))
        {
            _status = *buffer;
        }
        else
        {
            userRamData[address - startAddress] = *buffer;
        }
        buffer++;
        address++;
    }
}

void UserRam::cpyFromUserRam(uint32_t address, unsigned char* buffer, uint32_t count) const
{
    if ((address > statusOffset()) || ((address + count) <= statusOffset()))
    {
        normalizeAddress(&address);
        memcpy(buffer, userRamData + address, count);
        return;
    }

    while (count--)
    {
        if (isStatusAddress(address))
        {
            *buffer = _status;
        }
        else
        {
            *buffer = userRamData[address - startAddress];
        }
        buffer++;
        address++;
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
