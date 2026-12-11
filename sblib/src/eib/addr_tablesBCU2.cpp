/*
 * addr_tablesBCU2.cpp
 *
 *  Created on: 20.11.2021
 *      Author: dridders
 */

#include <sblib/eib/addr_tablesBCU2.h>
#include <sblib/eib/bcu2.h>
#include <sblib/bits.h>

#include <algorithm>
#include <atomic>
#include <new>

namespace
{
    /** Limits the reads of the address table to the user EEPROM and the user RAM for its lifetime, if @p limit */
    class UserMemoryReads
    {
    public:
        UserMemoryReads(bool& readsUserMemoryOnly, const bool limit) :
            flag(readsUserMemoryOnly),
            before(readsUserMemoryOnly)
        {
            if (limit)
            {
                flag = true;
            }
        }
        ~UserMemoryReads() { flag = before; } // also right if the bus interrupt comes in between
        UserMemoryReads(const UserMemoryReads&) = delete;
        UserMemoryReads& operator=(const UserMemoryReads&) = delete;

    private:
        bool& flag;
        const bool before;
    };
} // namespace

const AddrTablesBCU2::GroupAddressCopy AddrTablesBCU2::NoTable = {0, 0, false, nullptr};

AddrTablesBCU2::~AddrTablesBCU2()
{
    release(groupAddresses);
}

int AddrTablesBCU2::indexOfAddr(const int addr)
{
    const GroupAddressCopy* copy = groupAddresses;
    if (copy == nullptr)
    {
        const UserMemoryReads limit(readsUserMemoryOnly, memMapperUnreadable);
        return AddrTables::indexOfAddr(addr);
    }
    for (uint16_t i = 0; i < copy->count; i++)
    {
        if (copy->addresses[i] == addr)
        {
            return i + 1;
        }
    }
    return -1;
}

bool AddrTablesBCU2::tableLength(uint16_t& length)
{
    const GroupAddressCopy* copy = groupAddresses;
    if (copy == nullptr)
    {
        const UserMemoryReads limit(readsUserMemoryOnly, memMapperUnreadable);
        return AddrTables::tableLength(length);
    }
    if (!copy->tableRead)
    {
        return false;
    }
    length = copy->tableLength;
    return true;
}

bool AddrTablesBCU2::readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    const uint32_t address = bcu->userEeprom->addrTabAddr() + offset;
    if (readsUserMemoryOnly)
    {
        return bcu->BcuDefault::readUserMemory(address, buffer, length);
    }
    return bcu->readUserMemory(address, buffer, length);
}

bool AddrTablesBCU2::writeAddrTable(const uint32_t offset, const uint8_t* buffer, const uint32_t length)
{
    return bcu->writeUserMemory(bcu->userEeprom->addrTabAddr() + offset, buffer, length);
}

bool AddrTablesBCU2::readAssocTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    return bcu->readUserMemory(bcu->userEeprom->assocTabAddr() + offset, buffer, length);
}

void AddrTablesBCU2::enableGroupAddressCache()
{
    groupAddressCacheEnabled = true;
    refreshGroupAddresses();
}

void AddrTablesBCU2::extensionUnreadableInInterrupt()
{
    enableGroupAddressCache();
}

void AddrTablesBCU2::memMapperUnreadableInInterrupt()
{
    memMapperUnreadable = true;
    refreshGroupAddresses();
}

void AddrTablesBCU2::refreshGroupAddresses()
{
    if (!groupAddressCacheEnabled && !memMapperUnreadable)
    {
        return;
    }

    // Only a MemMapper: a table in the user EEPROM or the user RAM is searched there, without a copy
    const GroupAddressCopy* fresh = nullptr;
    if (groupAddressCacheEnabled || !tableInUserMemory())
    {
        fresh = readGroupAddresses();
    }
    // The bus interrupt can't interrupt itself: after the pointer is replaced, nobody uses the old copy anymore
    const GroupAddressCopy* old = groupAddresses;
    std::atomic_signal_fence(std::memory_order_seq_cst); // the copy is complete before the interrupt sees it
    groupAddresses = fresh;
    release(old);
}

const AddrTablesBCU2::GroupAddressCopy* AddrTablesBCU2::readGroupAddresses()
{
    auto* copy = new (std::nothrow) GroupAddressCopy {0, 0, false, nullptr};
    if (copy == nullptr)
    {
        return &NoTable;
    }

    // The length as it is, also if the addresses can't be read: a table read only in part has no length 0 then.
    // In the layout of the table (AddrTables::AddrTables(uint8_t, uint8_t)), read from the memory, not from a copy.
    uint16_t length = 0;
    copy->tableRead = AddrTables::tableLength(length);
    if (!copy->tableRead)
    {
        return copy;
    }
    copy->tableLength = length;
    const int lastIndex = lastGroupAddressIndex(length);
    if (lastIndex < 1)
    {
        return copy;
    }

    copy->addresses = new (std::nothrow) uint16_t[lastIndex];
    if (copy->addresses == nullptr)
    {
        delete copy;
        return &NoTable;
    }
    // No part of a table that can't be read completely
    uint8_t chunk[2 * TableReadChunk];
    for (int first = 1; first <= lastIndex; first += TableReadChunk)
    {
        const int entries = std::min(TableReadChunk, lastIndex - first + 1);
        if (!readAddrTable(groupAddressOffset(first), chunk, 2 * entries))
        {
            copy->count = 0;
            break;
        }
        for (int i = 0; i < entries; ++i)
        {
            copy->addresses[copy->count++] = makeWord(chunk[2 * i], chunk[2 * i + 1]);
        }
    }
    return copy;
}

bool AddrTablesBCU2::tableInUserMemory()
{
    const UserMemoryReads limit(readsUserMemoryOnly, true);
    uint16_t length = 0;
    if (!AddrTables::tableLength(length))
    {
        return false;
    }
    // The last byte of the table is in front of the group address behind the last one
    uint8_t lastByte = 0;
    return readAddrTable(groupAddressOffset(lastGroupAddressIndex(length) + 1) - 1, &lastByte, 1);
}

void AddrTablesBCU2::release(const GroupAddressCopy* copy)
{
    if ((copy == nullptr) || (copy == &NoTable))
    {
        return;
    }
    delete[] copy->addresses;
    delete copy;
}
