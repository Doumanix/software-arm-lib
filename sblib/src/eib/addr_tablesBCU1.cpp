/*
 * addr_tablesBCU1.cpp
 *
 *  Created on: 20.11.2021
 *      Author: dridders
 *      Author: Doumanix <doumanix@gmx.de>
 */

#include <sblib/eib/addr_tablesBCU1.h>

int AddrTablesBCU1::indexOfAddr(const int addr)
{
    uint8_t* tab = addrTable();
    int num = 0;

    if (tab)
        num = *tab;
    // BCU1 addresses start at 0x17; the final EEPROM byte is the checksum.
    if (tab && num > (static_cast<int>(userEeprom->size()) - 0x17 - 1) / 2)
    {
        return -1;
    }
    tab += 3;

    const int addrHigh = addr >> 8;
    const int addrLow = addr & 255;

    for (int i = 1; i < num; ++i, tab += 2)
    {
        if (tab[0] == addrHigh && tab[1] == addrLow)
            return i;
    }

    return -1;
}

uint8_t* AddrTablesBCU1::addrTable()
{
    // The table starts with its size, one byte before the entries. Temporary until addrTable() returns no pointer.
    return userEeprom->addrTab() - 1;
}

uint8_t* AddrTablesBCU1::assocTable()
{
    return userEeprom->userEepromData + userEeprom->assocTabPtr();
}

bool AddrTablesBCU1::readAddrTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    // The table starts with its size at the fixed place in front of the own address, see addrTable()
    const uint32_t tableOffset = addrTable() - userEeprom->userEepromData;
    return userEeprom->read(userEeprom->startAddr() + tableOffset + offset, buffer, length);
}

uint16_t AddrTablesBCU1::addrCount()
{
    // The size field lies at a fixed place of the user EEPROM, it is the first byte of the table
    return userEeprom->addrTabSize();
}

bool AddrTablesBCU1::readAssocTable(const uint32_t offset, uint8_t* buffer, const uint32_t length)
{
    return userEeprom->read(userEeprom->startAddr() + userEeprom->assocTabPtr() + offset, buffer, length);
}
