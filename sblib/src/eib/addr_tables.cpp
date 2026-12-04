/*
 *  addr_tables.cpp - BCU communication address tables.
 *
 *  Copyright (c) 2014 Stefan Taferner <stefan.taferner@gmx.at>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3 as
 *  published by the Free Software Foundation.
 */

#include <sblib/eib/addr_tables.h>
#include <sblib/bits.h>

#include <algorithm>

int AddrTables::indexOfAddr(const int addr)
{
    uint8_t lengthField[2] = {};
    if (!readAddrTable(0, lengthField, lengthOctets))
    {
        return -1;
    }
    int length = lengthField[0];
    if (lengthOctets == 2)
    {
        length = makeWord(lengthField[0], lengthField[1]);
    }

    // Index of the last group address, the first one has index 1
    const int lastIndex = length - ownAddressEntries;
    if (lastIndex < 1)
    {
        return -1;
    }
    // The entries follow the length field with 2 octets each. A table that runs over the end of the user memory
    // finds nothing, also not in the chunks before the end.
    uint8_t lastByte = 0;
    if (!readAddrTable(lengthOctets + 2 * length - 1, &lastByte, 1))
    {
        return -1;
    }

    const int addrHigh = addr >> 8;
    const int addrLow = addr & 255;

    // Group address i starts at offset lengthOctets + 2 * (ownAddressEntries + i - 1)
    uint8_t chunk[2 * TableReadChunk];
    for (int first = 1; first <= lastIndex; first += TableReadChunk)
    {
        const int entries = std::min(TableReadChunk, lastIndex - first + 1);
        if (!readAddrTable(lengthOctets + 2 * (ownAddressEntries + first - 1), chunk, 2 * entries))
        {
            return -1;
        }
        for (int i = 0; i < entries; ++i)
        {
            if (chunk[2 * i] == addrHigh && chunk[2 * i + 1] == addrLow)
            {
                return first + i;
            }
        }
    }

    return -1;
}

uint16_t AddrTables::addrCount()
{
    uint8_t count = 0;
    if (!readAddrTable(0, &count, 1))
    {
        return 0; // before, a missing table dereferenced a null pointer
    }
    return count;
}
