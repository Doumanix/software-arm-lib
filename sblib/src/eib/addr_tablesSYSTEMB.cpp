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
    if (searchUserEepromOnly)
    {
        // Only a table completely in the user EEPROM, then the search below doesn't reach the extension
        uint16_t length = 0;
        uint8_t lastByte = 0;
        if (!tableLength(length) ||
            !bcu->userEeprom->read(bcu->userEeprom->addrTabAddr() + 1 + 2 * length, &lastByte, 1))
        {
            return -1;
        }
    }
    return AddrTables::indexOfAddr(addr);
}

bool AddrTablesSYSTEMB::tableLength(uint16_t& length)
{
    if (!searchUserEepromOnly)
    {
        return AddrTables::tableLength(length);
    }
    uint8_t count[2];
    if (!bcu->userEeprom->read(bcu->userEeprom->addrTabAddr(), count, 2))
    {
        return false;
    }
    length = makeWord(count[0], count[1]); // big endian
    return true;
}

void AddrTablesSYSTEMB::extensionUnreadableInInterrupt()
{
    searchUserEepromOnly = true;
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
    if (tableStart == 0)
    {
        return false; // no table
    }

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
