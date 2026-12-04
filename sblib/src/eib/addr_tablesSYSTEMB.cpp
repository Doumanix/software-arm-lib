/*
 * addr_tablesSYSTEMB.cpp
 *
 *  Created on: 20.11.2021
 *      Author: dridders
 */

#include <sblib/eib/addr_tablesSYSTEMB.h>
#include <sblib/eib/systemb.h>
#include <sblib/bits.h>

int AddrTablesSYSTEMB::indexOfAddr(const int addr)
{
    return AddrTables::indexOfAddr(addr);
}

uint16_t AddrTablesSYSTEMB::addrCount()
{
    uint8_t count[2];
    if (!readAddrTable(0, count, sizeof(count)))
    {
        return 0;
    }
    return makeWord(count[0], count[1]); // big endian, without the individual address
}

bool AddrTablesSYSTEMB::readAssocTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    return readTable(bcu->userEeprom->assocTabAddr(), 4, offset, buffer, length);
}

bool AddrTablesSYSTEMB::readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    return readTable(bcu->userEeprom->addrTabAddr(), 2, offset, buffer, length);
}

bool AddrTablesSYSTEMB::readTable(const uint16_t tableStart, const uint32_t entrySize, const uint32_t offset,
                                  uint8_t* buffer, const uint32_t length)
{
    uint8_t count[2];
    if (!bcu->readUserMemory(tableStart, count, 2))
    {
        return false;
    }

    const uint32_t tableSize = 2 + entrySize * makeWord(count[0], count[1]);
    if ((offset > tableSize) || (length > tableSize - offset))
    {
        return false;
    }
    return bcu->readUserMemory(tableStart + offset, buffer, length);
}
