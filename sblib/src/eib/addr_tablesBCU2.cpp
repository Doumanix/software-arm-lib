/*
 * addr_tablesBCU2.cpp
 *
 *  Created on: 20.11.2021
 *      Author: dridders
 *      Author: Doumanix <doumanix@gmx.de>
 */

#include <sblib/eib/addr_tablesBCU2.h>
#include <sblib/eib/bcu2.h>
#include <sblib/bits.h>

#include <algorithm>
#include <atomic>

int AddrTablesBCU2::indexOfAddr(const int addr)
{
    const uint16_t* cached = groupAddresses;
    if (cached != nullptr)
    {
        for (uint16_t i = 0; i < cached[0]; i++)
        {
            if (cached[1 + i] == addr)
            {
                return i + 1;
            }
        }
        return -1;
    }

    uint8_t num = 0;
    if (!readAddrTable(0, &num, 1))
    {
        return -1;
    }
    if (num >= 2)
    {
        // The last group address ends 2 * num bytes behind the table start, like AddrTablesBCU1::indexOfAddr().
        // A table that runs over the end of the user memory finds nothing, also not in the chunks before the end.
        uint8_t lastByte = 0;
        if (!readAddrTable(2 * num, &lastByte, 1))
        {
            return -1;
        }
    }

    const int addrHigh = addr >> 8;
    const int addrLow = addr & 255;

    // num includes the own physical address, see KNX Spec. 3/5/1 4.16.3.3
    // Entry i starts at offset 1 + 2 * i, entry 0 is the own physical address.
    uint8_t chunk[2 * TABLE_READ_CHUNK];
    for (int first = 1; first < num; first += TABLE_READ_CHUNK)
    {
        const int entries = std::min(TABLE_READ_CHUNK, num - first);
        if (!readAddrTable(1 + 2 * first, chunk, 2 * entries))
        {
            return -1;
        }
        for (int i = 0; i < entries; ++i)
        {
            if (chunk[2 * i] == addrHigh && chunk[2 * i + 1] == addrLow)
                return first + i;
        }
    }

    return -1;
}

uint16_t AddrTablesBCU2::tableAddress(const uint16_t& tablePointer)
{
    const uint8_t* addr = (const uint8_t*) &tablePointer;
    return makeWord(*(addr + 1), *addr);
}

uint8_t* AddrTablesBCU2::addrTable()
{
    return bcu->userMemoryPtr(tableAddress(bcu->userEeprom->addrTabAddr()));
}

uint8_t* AddrTablesBCU2::assocTable()
{
    return bcu->userMemoryPtr(tableAddress(bcu->userEeprom->assocTabAddr()));
}

bool AddrTablesBCU2::readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    if ((groupAddresses != nullptr) && (offset == 0) && (length == 1))
    {
        // the length from the copy, without the user EEPROM: the bus interrupt reads it for every group telegram
        const uint16_t copiedLength = groupAddressLength;
        *buffer = lowByte(copiedLength);
        return (copiedLength >> 15) != 0;
    }
    return bcu->readUserMemory(bcu->userEeprom->addrTabAddress() + offset, buffer, length);
}

bool AddrTablesBCU2::writeAddrTable(const uint32_t offset, const uint8_t* buffer, const uint32_t length)
{
    return bcu->writeUserMemory(bcu->userEeprom->addrTabAddress() + offset, buffer, length);
}

bool AddrTablesBCU2::readAssocTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    return bcu->readUserMemory(bcu->userEeprom->assocTabAddress() + offset, buffer, length);
}

void AddrTablesBCU2::enableGroupAddressCache()
{
    groupAddressCacheEnabled = true;
    refreshGroupAddresses();
}

void AddrTablesBCU2::refreshGroupAddresses()
{
    if (!groupAddressCacheEnabled)
    {
        return;
    }

    // Straight from the user memory, readAddrTable() reads the length from the copy
    uint8_t num = 0;
    const bool lengthRead = bcu->readUserMemory(bcu->userEeprom->addrTabAddress(), &num, 1);
    if (!lengthRead)
    {
        num = 0;
    }
    // The length as it is, also if the addresses can't be read: a table read only in part has no length 0 then.
    // It changes before the addresses: in between, the bus interrupt finds the old addresses with the new length.
    // With length 0 it accepts all group addresses like after the change, otherwise only the old addresses.
    groupAddressLength = static_cast<uint16_t>((lengthRead << 15) | num);
    if (num >= 2)
    {
        // Like indexOfAddr(): a table that runs over the end of the user memory is dropped as a whole,
        // also the chunks before the end
        uint8_t lastByte = 0;
        if (!readAddrTable(2 * num, &lastByte, 1))
        {
            num = 0;
        }
    }
    // num includes the own physical address, entry 0
    uint16_t count = 0;
    if (num > 0)
    {
        count = num - 1;
    }
    auto* fresh = new uint16_t[1 + count];
    fresh[0] = 0;
    uint8_t chunk[2 * TABLE_READ_CHUNK];
    for (int first = 1; first < num; first += TABLE_READ_CHUNK)
    {
        const int entries = std::min(TABLE_READ_CHUNK, num - first);
        if (!readAddrTable(1 + 2 * first, chunk, 2 * entries))
        {
            fresh[0] = 0; // no part of a table that can't be read completely
            break;
        }
        for (int i = 0; i < entries; ++i)
        {
            fresh[1 + fresh[0]++] = static_cast<uint16_t>((chunk[2 * i] << 8) | chunk[2 * i + 1]);
        }
    }

    // The bus interrupt can't interrupt itself: after the pointer is replaced, nobody uses the old copy anymore
    uint16_t* old = groupAddresses;
    std::atomic_signal_fence(std::memory_order_seq_cst); // the copy is complete before the interrupt sees it
    groupAddresses = fresh;
    delete[] old;
}
