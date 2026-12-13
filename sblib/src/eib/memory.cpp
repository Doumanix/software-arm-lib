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
 * @file   memory.cpp
 * @author Darthyson <darth@maptrack.de>
 * @bug No known bugs.
 ******************************************************************************/

/*
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License version 3 as
 published by the Free Software Foundation.
 ---------------------------------------------------------------------------*/

#include <sblib/eib/memory.h>

Memory::Memory(const uint32_t start, const uint32_t size):
    startAddress(start),
    endAddress(start + size - 1),
    sizeTotal(size) {}

uint32_t Memory::startAddr() const
{
    return (startAddress);
}

uint32_t Memory::endAddr() const
{
    return (endAddress);
}

uint32_t Memory::size() const
{
    return (sizeTotal);
}

bool Memory::rangeValid(const uint32_t address, const uint32_t count) const
{
    if (count == 0)
    {
        return (true);
    }
    // An address in front of the start wraps the offset around to 2^32 - startAddress or more, that is sizeTotal or
    // more as the memory ends below 2^32
    const uint32_t offset = address - startAddress;
    return ((offset < sizeTotal) && (count <= (sizeTotal - offset)));
}

bool Memory::blockAccessible(const uint32_t address, const uint32_t count) const
{
    return rangeValid(address, count);
}

uint8_t Memory::getUInt8(const uint32_t address) const
{
    return read<uint8_t>(address, ByteOrder::bigEndian);
}

uint16_t Memory::getUInt16(const uint32_t address) const
{
    return read<uint16_t>(address, ByteOrder::bigEndian);
}

uint32_t Memory::getUInt32(const uint32_t address) const
{
    return read<uint32_t>(address, ByteOrder::bigEndian);
}

bool Memory::read(const uint32_t address, uint8_t* dst, const uint32_t count) const
{
    return readBlock(address, dst, count);
}

bool Memory::setUInt8(const uint32_t address, const uint8_t value)
{
    return write<uint8_t>(address, value, ByteOrder::bigEndian);
}

bool Memory::setUInt16(const uint32_t address, const uint16_t value)
{
    return write<uint16_t>(address, value, ByteOrder::bigEndian);
}

bool Memory::setUInt32(const uint32_t address, const uint32_t value)
{
    return write<uint32_t>(address, value, ByteOrder::bigEndian);
}

bool Memory::write(const uint32_t address, const uint8_t* src, const uint32_t count)
{
    return writeBlock(address, src, count);
}

bool Memory::fill(const uint32_t address, const uint32_t count, const uint8_t value)
{
    if (!blockAccessible(address, count))
    {
        return false;
    }
    uint8_t buffer[fillChunkSize];
    for (uint32_t i = 0; i < fillChunkSize; i++)
    {
        buffer[i] = value;
    }
    uint32_t done = 0;
    while (done < count)
    {
        uint32_t chunk = count - done;
        if (chunk > fillChunkSize)
        {
            chunk = fillChunkSize;
        }
        if (!writeBlock(address + done, buffer, chunk))
        {
            return false;
        }
        done += chunk;
    }
    return true;
}

bool Memory::inRange(const uint32_t address) const
{
    return ((address >= startAddr()) && (address <= endAddr()));
}

bool Memory::inRange(const uint32_t start, const uint32_t end) const
{
    return ((start <= end) &&
            (start >= startAddr()) &&
            (end <= endAddr()));
}


/** @}*/
