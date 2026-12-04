/*
 * addr_tablesBCU1.cpp
 *
 *  Created on: 20.11.2021
 *      Author: dridders
 */

#include <sblib/eib/addr_tablesBCU1.h>
#include <sblib/eib/userEepromBCU1.h>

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
    constexpr uint32_t TableSize = UserEepromBCU1::addrTableSize();
    if ((offset > TableSize) || (length > TableSize - offset))
    {
        return false;
    }
    return userEeprom->read(userEeprom->startAddr() + UserEepromBCU1::addrTableOffset() + offset, buffer, length);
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
